// ORION App Tester - Measures what a running app needs, and slows it to a PS5's speed.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slowing: the app is held for a part of every few milliseconds, all of its threads at once.
// Windows' own limit for a job is no use for this: it counts all processors together, so an
// app with one busy thread would run as fast as ever.

#include "hardware/meter.hpp"

#include "base/files.hpp"
#include "base/text.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#ifdef _WIN32
#include <windows.h>
// After windows.h, which they need.
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#include <tlhelp32.h>
#else
#include <csignal>
#include <ctime>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace tester
{
namespace
{

using Clock = std::chrono::steady_clock;

constexpr double kPeriod = 0.005; // seconds from one hold to the next
// A core comes back from a hold with cold caches and a lower clock. That costs it about so
// much, measured with programs that only count.
constexpr double kLostByHold = 0.0003;
constexpr int kLookAtClock = 50;      // holds from one look at the clock to the next
constexpr double kClockTime = 0.0003; // seconds
constexpr auto kLookEvery = std::chrono::milliseconds(1000);

double seconds_since(Clock::time_point then)
{
    return std::chrono::duration<double>(Clock::now() - then).count();
}

#ifdef _WIN32

double seconds_of(const FILETIME &time)
{
    return static_cast<double>((std::uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime) /
           1e7;
}

// Windows' performance counters, for the graphics card.
class Counters
{
  public:
    explicit Counters(unsigned long process)
    {
        if (PdhOpenQueryW(nullptr, 0, &query_) != ERROR_SUCCESS)
            return;
        const std::wstring id = L"(pid_" + std::to_wstring(process) + L"_*)";
        PdhAddEnglishCounterW(query_, (L"\\GPU Engine" + id + L"\\Utilization Percentage").c_str(),
                              0, &busy_);
        PdhAddEnglishCounterW(query_, (L"\\GPU Process Memory" + id + L"\\Dedicated Usage").c_str(),
                              0, &memory_);
        PdhCollectQueryData(query_);
    }
    ~Counters()
    {
        if (query_ != nullptr)
            PdhCloseQuery(query_);
    }
    Counters(const Counters &) = delete;
    Counters &operator=(const Counters &) = delete;

    void look()
    {
        if (query_ != nullptr)
            PdhCollectQueryData(query_);
    }

    // The busiest of the card's engines since the last look, from 0 to 1; -1: Windows has none.
    double busy() const
    {
        std::map<std::wstring, double> engines;
        for (const auto &[name, value] : values(busy_))
            engines[name] += value / 100.0;
        double most = engines.empty() ? -1.0 : 0.0;
        for (const auto &[name, value] : engines)
            most = std::max(most, value);
        return std::min(most, 1.0);
    }

    std::uint64_t memory() const
    {
        double sum = 0.0;
        for (const auto &[name, value] : values(memory_))
            sum += value;
        return static_cast<std::uint64_t>(sum);
    }

  private:
    static std::vector<std::pair<std::wstring, double>> values(PDH_HCOUNTER counter)
    {
        std::vector<std::pair<std::wstring, double>> out;
        DWORD size = 0;
        DWORD count = 0;
        if (counter == nullptr ||
            PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &size, &count, nullptr) !=
                static_cast<PDH_STATUS>(PDH_MORE_DATA))
            return out;
        std::vector<unsigned char> bytes(size);
        auto *items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(bytes.data());
        if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &size, &count, items) !=
            ERROR_SUCCESS)
            return out;
        for (DWORD i = 0; i < count; ++i)
            if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA ||
                items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA)
                out.emplace_back(items[i].szName, items[i].FmtValue.doubleValue);
        return out;
    }

    PDH_HQUERY query_ = nullptr;
    PDH_HCOUNTER busy_ = nullptr;
    PDH_HCOUNTER memory_ = nullptr;
};

// A process that is looked at and held. The handle keeps its number from going to another.
class Subject
{
  public:
    explicit Subject(unsigned long process)
        : id_(process),
          handle_(OpenProcess(PROCESS_SUSPEND_RESUME | PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
                              FALSE, process)),
          counters_(process)
    {
        const HMODULE system = GetModuleHandleW(L"ntdll.dll");
        hold_ = reinterpret_cast<Call>(
            reinterpret_cast<void *>(GetProcAddress(system, "NtSuspendProcess")));
        go_on_ = reinterpret_cast<Call>(
            reinterpret_cast<void *>(GetProcAddress(system, "NtResumeProcess")));
        // Windows otherwise wakes a thread up to 15 ms late.
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_ALL_ACCESS);
    }
    ~Subject()
    {
        if (handle_ != nullptr)
            CloseHandle(handle_);
        if (timer_ != nullptr)
            CloseHandle(timer_);
    }
    Subject(const Subject &) = delete;
    Subject &operator=(const Subject &) = delete;

    bool can_hold() const
    {
        return handle_ != nullptr && timer_ != nullptr && hold_ != nullptr && go_on_ != nullptr;
    }
    bool hold() const
    {
        return hold_(handle_) >= 0;
    }
    void go_on() const
    {
        go_on_(handle_);
    }
    void sleep(double seconds) const
    {
        LARGE_INTEGER time;
        time.QuadPart = -static_cast<LONGLONG>(seconds * 1e7);
        if (time.QuadPart < 0 && SetWaitableTimer(timer_, &time, 0, nullptr, nullptr, FALSE) != 0)
            WaitForSingleObject(timer_, INFINITE);
    }
    static void be_punctual()
    {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    }

    std::map<unsigned long, double> threads() const // processor time of each, in seconds
    {
        std::map<unsigned long, double> out;
        const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 entry{};
        entry.dwSize = sizeof(entry);
        if (all == INVALID_HANDLE_VALUE)
            return out;
        for (BOOL more = Thread32First(all, &entry); more != 0; more = Thread32Next(all, &entry))
        {
            if (entry.th32OwnerProcessID != id_)
                continue;
            const HANDLE thread =
                OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID);
            FILETIME made;
            FILETIME ended;
            FILETIME kernel;
            FILETIME user;
            if (thread != nullptr && GetThreadTimes(thread, &made, &ended, &kernel, &user) != 0)
                out[entry.th32ThreadID] = seconds_of(kernel) + seconds_of(user);
            if (thread != nullptr)
                CloseHandle(thread);
        }
        CloseHandle(all);
        return out;
    }

    std::uint64_t memory() const
    {
        PROCESS_MEMORY_COUNTERS counters{};
        return GetProcessMemoryInfo(handle_, &counters, sizeof(counters)) != 0
                   ? counters.PeakWorkingSetSize
                   : 0;
    }

    // How busy the graphics card was since the last call, and the memory it has given.
    double graphics(double, std::uint64_t *memory)
    {
        counters_.look();
        *memory = counters_.memory();
        return counters_.busy();
    }

  private:
    using Call = LONG(NTAPI *)(HANDLE);
    unsigned long id_;
    HANDLE handle_;
    HANDLE timer_ = nullptr;
    Call hold_ = nullptr;
    Call go_on_ = nullptr;
    Counters counters_;
};

#else

class Subject
{
  public:
    // The descriptor means this process, also after its number has gone to another.
    explicit Subject(unsigned long process)
        : folder_("/proc/" + std::to_string(process)),
          process_(static_cast<int>(syscall(SYS_pidfd_open, static_cast<pid_t>(process), 0)))
    {
    }
    ~Subject()
    {
        if (process_ >= 0)
            close(process_);
    }
    Subject(const Subject &) = delete;
    Subject &operator=(const Subject &) = delete;

    bool can_hold() const
    {
        return process_ >= 0;
    }
    bool hold() const
    {
        return syscall(SYS_pidfd_send_signal, process_, SIGSTOP, nullptr, 0) == 0;
    }
    void go_on() const
    {
        syscall(SYS_pidfd_send_signal, process_, SIGCONT, nullptr, 0);
    }
    static void sleep(double seconds)
    {
        if (seconds <= 0.0)
            return;
        timespec time{};
        time.tv_sec = static_cast<time_t>(seconds);
        time.tv_nsec = static_cast<long>((seconds - static_cast<double>(time.tv_sec)) * 1e9);
        nanosleep(&time, nullptr);
    }
    static void be_punctual()
    {
    }

    std::map<unsigned long, double> threads() const
    {
        std::map<unsigned long, double> out;
        std::error_code code;
        for (const fs::directory_entry &thread : fs::directory_iterator(folder_ / "task", code))
        {
            std::string text;
            if (!read_file(thread.path() / "stat", &text))
                continue;
            // The name comes second, in brackets, and may have anything in it.
            const std::vector<std::string> fields =
                split(std::string_view(text).substr(text.rfind(')') + 1), ' ');
            if (fields.size() > 13)
                out[std::strtoul(thread.path().filename().c_str(), nullptr, 10)] =
                    static_cast<double>(std::atoll(fields[12].c_str()) +
                                        std::atoll(fields[13].c_str())) /
                    static_cast<double>(sysconf(_SC_CLK_TCK));
        }
        return out;
    }

    std::uint64_t memory() const
    {
        std::string text;
        read_file(folder_ / "status", &text);
        for (const std::string &line : lines_of(text))
            if (line.starts_with("VmHWM:"))
                return std::strtoull(line.c_str() + 6, nullptr, 10) * 1024;
        return 0;
    }

    double graphics(double since, std::uint64_t *memory)
    {
        *memory = 0;
        std::vector<std::string> texts;
        std::error_code code;
        for (const fs::directory_entry &file : fs::directory_iterator(folder_ / "fdinfo", code))
            if (std::string text; read_file(file.path(), &text))
                texts.push_back(std::move(text));
        const double now = graphics_seconds(texts);
        const double busy = now < 0.0 || worked_ < 0.0 || since <= 0.0
                                ? -1.0
                                : std::clamp((now - worked_) / since, 0.0, 1.0);
        worked_ = now;
        return busy;
    }

  private:
    fs::path folder_;
    int process_;
    double worked_ = -1.0;
};

#endif

} // namespace

double hold_for(double ran, double core_speed)
{
    return core_speed <= 1.0 ? 0.0 : std::max(0.0, (ran - kLostByHold) * core_speed - ran);
}

double graphics_seconds(const std::vector<std::string> &descriptions)
{
    // One card can be open several times; each opening that is a client of its own counts once.
    std::set<std::string> seen;
    std::map<std::string, double> engines;
    for (const std::string &text : descriptions)
    {
        std::string client;
        std::vector<std::pair<std::string, double>> found;
        for (const std::string &line : lines_of(text))
        {
            const std::size_t colon = line.find(':');
            if (colon == std::string::npos)
                continue;
            const std::string name = line.substr(0, colon);
            const std::string value(trim(std::string_view(line).substr(colon + 1)));
            if (name == "drm-client-id" || name == "drm-pdev")
                client += value + " ";
            else if (name.starts_with("drm-engine-") && value.ends_with(" ns"))
                found.emplace_back(name, std::strtod(value.c_str(), nullptr) / 1e9);
        }
        if (!found.empty() && seen.insert(client).second)
            for (const auto &[name, time] : found)
                engines[name] += time;
    }
    double most = -1.0;
    for (const auto &[name, time] : engines)
        most = std::max(most, time);
    return most;
}

class Meter::Watch
{
  public:
    Watch(unsigned long process, double core_speed, double clock)
        : subject_(process), core_speed_(core_speed), clock_(clock)
    {
        looker_ = std::thread([this] { look(); });
        if (core_speed_ > 1.0 && subject_.can_hold())
            holder_ = std::thread([this] { hold(); });
    }
    ~Watch()
    {
        stop();
    }
    Watch(const Watch &) = delete;
    Watch &operator=(const Watch &) = delete;

    void drawing()
    {
        const std::lock_guard lock(mutex_);
        drawing_ = true;
        wake_.notify_all();
    }

    Sums stop()
    {
        {
            const std::lock_guard lock(mutex_);
            stopping_ = true;
            wake_.notify_all();
        }
        if (holder_.joinable())
            holder_.join();
        if (looker_.joinable())
            looker_.join();
        return sums_;
    }

    Sums so_far()
    {
        const std::lock_guard lock(mutex_);
        return sums_;
    }

  private:
    void hold()
    {
        Subject::be_punctual();
        const double at_first = core_speed_;
        double owed = 0.0;
        for (int round = 1; !stopping_; ++round)
        {
            const Clock::time_point began = Clock::now();
            subject_.sleep(kPeriod / core_speed_ + kLostByHold);
            if (!subject_.hold())
                return; // it has ended
            const Clock::time_point stopped = Clock::now();
            // What a late timer gave too much or too little is made up for the next time.
            owed += hold_for(std::chrono::duration<double>(stopped - began).count(), core_speed_);
            if (round % kLookAtClock == 0 && owed > 2 * kClockTime)
            {
                // Nothing of the app runs now, so this takes nothing from it. The clock of a
                // PC goes up and down with its load and its temperature.
                clock_now(kClockTime); // up from its sleep
                const double speed = clock_now(kClockTime) / clock_ * at_first;
                core_speed_ = std::clamp(core_speed_ * 0.7 + speed * 0.3,
                                         std::max(at_first / 2, 1.0), at_first * 1.2);
            }
            subject_.sleep(owed - seconds_since(stopped));
            subject_.go_on();
            const double held = seconds_since(stopped);
            owed = std::clamp(owed - held, -kPeriod, kPeriod);
            held_ = held_ + held;
        }
    }

    void look()
    {
        std::unique_lock lock(mutex_);
        wake_.wait(lock, [this] { return drawing_ || stopping_; });
        std::uint64_t ignored = 0;
        subject_.graphics(0.0, &ignored);
        std::map<unsigned long, double> before = subject_.threads();
        double held_before = held_;
        Clock::time_point then = Clock::now();
        while (!stopping_)
        {
            wake_.wait_for(lock, kLookEvery, [this] { return stopping_.load(); });
            const double time = seconds_since(then);
            const std::map<unsigned long, double> now = subject_.threads();
            if (now.empty())
                return; // it has ended, and took its figures with it
            if (time < 0.2)
                break; // too short to say anything
            double busiest = 0.0;
            double all = 0.0;
            for (const auto &[thread, used] : now)
            {
                const auto old = before.find(thread);
                const double more = used - (old != before.end() ? old->second : 0.0);
                busiest = std::max(busiest, more);
                all += more;
            }
            const double held = held_;
            std::uint64_t memory = 0;
            const double graphics = subject_.graphics(time, &memory);
            sums_.time += time;
            sums_.held += held - held_before;
            sums_.busiest += busiest;
            sums_.all += all;
            if (graphics >= 0.0)
            {
                sums_.graphics += graphics * time;
                sums_.graphics_time += time;
            }
            sums_.memory = std::max(sums_.memory, subject_.memory());
            sums_.graphics_memory = std::max(sums_.graphics_memory, memory);
            before = now;
            held_before = held;
            then = Clock::now();
        }
    }

    Subject subject_;
    double core_speed_;
    double clock_; // with which it has that speed
    std::mutex mutex_;
    std::condition_variable wake_;
    bool drawing_ = false;
    std::atomic<bool> stopping_{false};
    std::atomic<double> held_{0.0};
    Sums sums_;
    std::thread looker_;
    std::thread holder_;
};

Meter::Meter(const Hardware &hardware) : hardware_(hardware)
{
}

Meter::~Meter() = default;

void Meter::begin(unsigned long process)
{
    end();
    watch_ = std::make_unique<Watch>(process, hardware_.core_speed(), hardware_.pc.gigahertz);
}

void Meter::drawing()
{
    if (watch_ != nullptr)
        watch_->drawing();
}

void Meter::end()
{
    if (watch_ == nullptr)
        return;
    const Sums more = watch_->stop();
    watch_.reset();
    sums_.time += more.time;
    sums_.held += more.held;
    sums_.busiest += more.busiest;
    sums_.all += more.all;
    sums_.graphics += more.graphics;
    sums_.graphics_time += more.graphics_time;
    sums_.memory = std::max(sums_.memory, more.memory);
    sums_.graphics_memory = std::max(sums_.graphics_memory, more.graphics_memory);
}

Measured Meter::result() const
{
    Sums all = sums_;
    if (watch_ != nullptr)
    {
        const Sums more = watch_->so_far();
        all.time += more.time;
        all.held += more.held;
        all.busiest += more.busiest;
        all.all += more.all;
        all.graphics += more.graphics;
        all.graphics_time += more.graphics_time;
        all.memory = std::max(all.memory, more.memory);
        all.graphics_memory = std::max(all.graphics_memory, more.graphics_memory);
    }
    Measured out;
    out.memory = all.memory;
    out.graphics_memory = all.graphics_memory;
    if (all.graphics_time > 0.0)
        out.graphics = all.graphics / all.graphics_time;
    if (all.time <= 0.0)
        return out;
    const double ran = std::max(all.time - all.held, all.time * 0.01);
    out.ran = ran / all.time;
    out.busiest = std::min(all.busiest / ran, 1.0);
    out.cores = all.all / ran;
    return out;
}

const char *name_of(Judgement::Kind kind)
{
    return kind == Judgement::Kind::good    ? "good"
           : kind == Judgement::Kind::close ? "close"
           : kind == Judgement::Kind::bad   ? "bad"
                                            : "unknown";
}

Judgement judge(const Measured &measured, const Hardware &hardware)
{
    using Kind = Judgement::Kind;
    Judgement out;
    const Pc &pc = hardware.pc;
    const double speed = measured.speed();
    if (hardware.console == nullptr || measured.seconds < 2.0)
    {
        out.text = hardware.console != nullptr
                       ? "The app was not on the screen for long enough to tell."
                       : "Measured at this PC's own speed. Run with the PS5 profile to "
                         "see what it means for a console.";
        return out;
    }
    const Ps5Model &console = *hardware.console;
    const std::string name = console.name;
    const double graphics_speed = hardware.graphics_speed();

    // What a picture takes on a PS5, from what it took here. The speed itself is no measure: the
    // screen caps it, and AnyPS5 can be waiting for something that a console does not have.
    const bool graphics_known = measured.graphics >= 0.0 && graphics_speed > 0.0 && speed > 0.0;
    const double processor_ms = speed > 0.0 ? measured.busiest / speed * 1000.0 : 1000.0;
    const double graphics_ms =
        graphics_known ? measured.graphics / speed * graphics_speed * 1000.0 : 0.0;
    const double needed = std::max(processor_ms, graphics_ms);
    // Next to the 16.7 ms and 33.3 ms there are, with room for how rough this is.
    if (needed <= 12.0)
        out = {Kind::good, "Likely 60 frames per second on a " + name + ".", {}};
    else if (needed <= 22.0)
        out = {Kind::close, "Near the limit for 60 frames per second on a " + name + ".", {}};
    else if (needed <= 26.0)
        out = {Kind::good, "Likely 30 frames per second on a " + name + ", not 60.", {}};
    else if (needed <= 42.0)
        out = {Kind::close, "Near the limit for 30 frames per second on a " + name + ".", {}};
    else
        out = {Kind::bad, "Likely below 30 frames per second on a " + name + ".", {}};
    out.notes.push_back(
        "For a picture, a " + name +
        format(" would need about %.1f ms of its processor's time", processor_ms) +
        (graphics_known ? format(" and %.1f ms of its graphics'", graphics_ms) : std::string()) +
        ". At 60 frames per second there are 16.7 ms, and this can be off by a third.");
    if (speed < 57.0 && measured.busiest < 0.85 && measured.graphics < 0.9)
        out.notes.push_back(format("It made only %.0f a second here although neither was busy all "
                                   "the time: the app or AnyPS5 waited for something else.",
                                   speed));
    if (measured.slowest > 0.0 && measured.slowest < speed * 0.8)
        out.notes.push_back(
            format("It was not even: the slowest second had %.0f pictures.", measured.slowest));

    const bool weak_core = hardware.core_speed() < 0.95;
    const bool weak_graphics = graphics_speed > 0.0 && graphics_speed < 0.95;
    if ((weak_core || weak_graphics) && out.kind != Kind::good)
        out.notes.push_back(std::string("This PC's ") +
                            (weak_core && weak_graphics ? "processor and graphics are"
                             : weak_core                ? "processor is"
                                                        : "graphics are") +
                            " slower than a " + name +
                            "'s, so a real one may do better than this.");
    if (measured.busiest >= 0.85)
        out.notes.emplace_back("One thread of the app is busy nearly all the time: that is what "
                               "limits it, and more cores do not help.");
    if (measured.graphics >= 0.9)
        out.notes.emplace_back("The graphics card is what limits it here.");
    if (!graphics_known)
        out.notes.push_back("How this PC's graphics compare with a " + name +
                            "'s is not known, so this is about the processor only.");
    if (measured.memory + measured.graphics_memory > console.app_memory)
        out.notes.push_back("It took " + show_size(measured.memory + measured.graphics_memory) +
                            " of memory here, with what AnyPS5 needs. A " + name + " has about " +
                            show_size(console.app_memory) + " for an app.");
    if (!pc.cpu_known)
        out.notes.push_back(
            "This kind of processor is not in the tester's list, so its speed next to a " + name +
            "'s is a guess.");
    return out;
}

} // namespace tester
