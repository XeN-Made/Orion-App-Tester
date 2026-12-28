// ORION App Tester - The app under test while it runs: buttons, pictures, speed.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "anyps5/app_session.hpp"

#include "base/json.hpp"
#include "base/picture.hpp"
#include "base/text.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <thread>

namespace tester
{
namespace
{

struct Button
{
    const char *name;
    unsigned mask;
};

constexpr Button kButtons[] = {
    {"cross", 0x4000},
    {"circle", 0x2000},
    {"square", 0x8000},
    {"triangle", 0x1000},
    {"up", 0x10},
    {"down", 0x40},
    {"left", 0x80},
    {"right", 0x20},
    {"l1", 0x400},
    {"r1", 0x800},
    {"l2", 0x100},
    {"r2", 0x200},
    {"l3", 0x2},
    {"r3", 0x4},
    {"options", 0x8},
    {"touchpad", 0x100000},
    {"touch-left", 0x200000},
    {"touch-right", 0x400000},
};

constexpr const char *kEngineReport = "anyps5-report.json";

constexpr unsigned kTouchpad = 0x100000;
constexpr unsigned kTouchSides = 0x600000; // the app reads these as the touchpad and a finger on it

constexpr std::int64_t kFirstLookMs =
    10000; // from the first picture until the app reads the controller
constexpr std::int64_t kNextLookMs = 5000;

void sleep_ms(std::int64_t milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

// Whether the app has read at least what was held; a controller on the PC may add to it.
bool covers(const Hold &read, const Hold &held)
{
    unsigned buttons = held.buttons & ~kTouchSides;
    if ((held.buttons & kTouchSides) != 0)
        buttons |= kTouchpad;
    if ((read.buttons & buttons) != buttons)
        return false;
    for (std::size_t i = 0; i < held.sticks.size(); ++i)
        if (held.sticks[i] != kCentred && read.sticks[i] != held.sticks[i])
            return false;
    return true;
}

} // namespace

unsigned button_mask(std::string_view name)
{
    const std::string wanted = lower(name);
    for (const Button &button : kButtons)
        if (wanted == button.name)
            return button.mask;
    return 0;
}

std::string button_names()
{
    std::string names;
    for (const Button &button : kButtons)
        names += (names.empty() ? "" : ", ") + std::string(button.name);
    return names;
}

AppSession::AppSession(const AppFolders &folders, Timeline &timeline, fs::path logs,
                       Options options)
    : folders_(folders), timeline_(timeline), logs_(std::move(logs)), options_(std::move(options)),
      meter_(options_.hardware)
{
    std::error_code code;
    fs::create_directories(logs_, code);
}

fs::path AppSession::log(int run) const
{
    return logs_ / format("app-%d.log", run);
}

bool AppSession::start(std::string *error)
{
    const std::lock_guard lock(mutex_);
    if (running())
    {
        *error = "the app is already running";
        return false;
    }
    if (!remove_tree(folders_.run, error))
        return false;
    if (!remove_tree(folders_.console / kEngineReport, error))
        return false; // an earlier run's would pass for this one's
    std::error_code code;
    fs::create_directories(folders_.run / "pictures", code);
    fs::create_directories(folders_.run / "frames", code);
    fs::create_directories(folders_.shaders, code);
    frames_read_ = 0;
    first_frame_ = -1;
    shown_.clear();
    // Presses that are in the file when the app first looks are not for it.
    if (!send({}, 1, error))
        return false;

    ProcessOptions options;
    options.program = folders_.program();
    options.folder = folders_.console;
    options.output = log(starts_ + 1);
    options.environment = {
        {"APS5_PAD_INPUT_FILE", text_of(folders_.run / "buttons.txt")},
        {"ANYPS5_SCREENSHOTS", text_of(folders_.run / "pictures")},
        {"APS5_SCREENSHOT_TRIGGER", text_of(folders_.run / "take-picture")},
        {"APS5_VIDEOOUT_TELEMETRY_DIR", text_of(folders_.run / "frames")},
        {"ANYPS5_SHADER_CACHE_DIR", text_of(folders_.shaders)},
        {"APS5_LOG_STATS", "0"},
#ifdef _WIN32
        // Windows has a second-hand Vulkan driver on top of Direct3D, which is not complete.
        {"VK_LOADER_DRIVERS_DISABLE", "*dzn*"},
#endif
    };
    if (!options_.by_hand)
    {
        options.environment.emplace_back("APS5_PAD_RECORD",
                                         text_of(folders_.run / "controller.txt"));
        // Only the test is at the controls: no keyboard, and for SDL no controller but one
        // that does not exist.
        options.environment.emplace_back("APS5_NO_PAD_INPUT", "1");
        options.environment.emplace_back("SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT",
                                         "0x0000/0x0000");
        options.environment.emplace_back("ANYPS5_VOLUME", "0");
    }
    options.environment.insert(options.environment.end(), options_.environment.begin(),
                               options_.environment.end());
    if (options_.hardware.console != nullptr)
        options.processors = only_cores(kConsoleCores);
    if (!process_.start(options, error))
        return false;
    meter_.begin(process_.id());
    ++starts_;
    started_at_ = timeline_.now();
    closed_by_us_ = false;
    end_noted_ = false;
    bad_ = false;
    timeline_.add(Kind::app, starts_ == 1 ? "The app starts"
                                          : format("The app starts again (start %d)", starts_));
    return true;
}

bool AppSession::running()
{
    const std::lock_guard lock(mutex_);
    const bool now = process_.running();
    if (!now)
        note_end();
    else if (first_frame_ < 0)
        read_frames(); // a helper may have started it, and no step asks for its first picture
    return now;
}

void AppSession::note_end()
{
    if (end_noted_ || !process_.started())
        return;
    end_noted_ = true;
    read_frames();
    meter_.end();
    add_pictures(&pictures_);
    // AnyPS5's own account of the run, which it writes when the app ends by itself.
    std::error_code none;
    if (fs::exists(folders_.console / kEngineReport, none))
        copy_tree(folders_.console / kEngineReport, logs_ / format("app-%d-anyps5.json", starts_),
                  nullptr, nullptr);
    const int code = process_.exit_code();
    if (closed_by_us_)
        timeline_.add(Kind::app, "The app was closed");
    else if (code == 0)
        timeline_.add(Kind::app, "The app closed itself");
    else
    {
        bad_ = true;
        timeline_.add(Kind::crash, format("The app ended with an error (code 0x%x)",
                                          static_cast<unsigned>(code)));
    }
}

int AppSession::starts() const
{
    const std::lock_guard lock(mutex_);
    return starts_;
}

int AppSession::exit_code() const
{
    const std::lock_guard lock(mutex_);
    return process_.exit_code();
}

bool AppSession::ended_badly()
{
    const std::lock_guard lock(mutex_);
    return !running() && bad_;
}

void AppSession::close()
{
    const std::lock_guard lock(mutex_);
    if (!running())
        return;
    closed_by_us_ = true;
    meter_.end(); // while there is something to look at
    process_.kill();
    note_end();
}

std::string AppSession::last_output(std::size_t lines) const
{
    const std::lock_guard lock(mutex_);
    std::string text;
    read_file(log(starts_), &text);
    const std::vector<std::string> all = lines_of(text);
    std::string out;
    for (std::size_t i = all.size() > lines ? all.size() - lines : 0; i < all.size(); ++i)
        out += all[i] + "\n";
    return out;
}

std::string AppSession::all_output() const
{
    const std::lock_guard lock(mutex_);
    std::string out;
    for (int run = 1; run <= starts_; ++run)
    {
        std::string text;
        read_file(log(run), &text);
        out += text;
    }
    return out;
}

void AppSession::read_frames()
{
    std::string text;
    // Before the first start, what is there comes from an earlier test.
    if (starts_ == 0 || !read_file(folders_.run / "frames" / "videoout.jsonl", &text) ||
        text.size() <= frames_read_)
        return;
    std::string_view fresh = std::string_view(text).substr(frames_read_);
    while (true)
    {
        const std::size_t end = fresh.find('\n');
        if (end == std::string_view::npos)
            return; // the rest of this line is still to come
        json::Value line;
        if (json::parse(fresh.substr(0, end), &line) && line["ev"].string_or("") == "present")
        {
            if (first_frame_ < 0)
            {
                first_frame_ = timeline_.now() - started_at_;
                timeline_.add(Kind::app, "The first picture is on the screen after " +
                                             show_duration(first_frame_));
                meter_.drawing();
            }
            shown_.push_back({static_cast<std::int64_t>(line["t_ns"].number_or(0)),
                              static_cast<std::int64_t>(line["n"].number_or(0))});
        }
        frames_read_ += end + 1;
        fresh.remove_prefix(end + 1);
    }
}

bool AppSession::drawing()
{
    const std::lock_guard lock(mutex_);
    read_frames();
    return first_frame_ >= 0;
}

std::int64_t AppSession::first_frame_after()
{
    const std::lock_guard lock(mutex_);
    read_frames();
    return first_frame_;
}

double AppSession::speed(std::int64_t milliseconds)
{
    const std::lock_guard lock(mutex_);
    read_frames();
    if (shown_.size() < 3)
        return -1.0;
    const Shown &last = shown_.back();
    const auto first = std::find_if(shown_.begin(), shown_.end(), [&](const Shown &shown)
                                    { return last.time - shown.time <= milliseconds * 1000000; });
    const double seconds = static_cast<double>(last.time - first->time) / 1e9;
    return seconds > 0.0 ? static_cast<double>(last.frame - first->frame) / seconds : -1.0;
}

void AppSession::add_pictures(Measured *sum) const
{
    constexpr std::int64_t kSecond = 1000000000;
    if (shown_.size() < 2)
        return;
    const auto seconds = [](const Shown &from, const Shown &to)
    { return static_cast<double>(to.time - from.time) / static_cast<double>(kSecond); };
    const auto pictures = [](const Shown &from, const Shown &to)
    { return static_cast<double>(to.frame - from.frame); };
    sum->seconds += seconds(shown_.front(), shown_.back());
    sum->frames += pictures(shown_.front(), shown_.back());
    // While an app still loads its first screen it may well be slow; that is not what is meant.
    for (std::size_t first = 0, last = 0; first < shown_.size(); ++first)
    {
        if (shown_[first].time - shown_.front().time < 2 * kSecond)
            continue;
        while (last < shown_.size() && shown_[last].time - shown_[first].time < kSecond)
            ++last;
        if (last == shown_.size())
            break;
        const double speed =
            pictures(shown_[first], shown_[last]) / seconds(shown_[first], shown_[last]);
        if (sum->slowest <= 0.0 || speed < sum->slowest)
            sum->slowest = speed;
    }
}

Measured AppSession::measured()
{
    const std::lock_guard lock(mutex_);
    running(); // notes an end
    Measured out = meter_.result();
    out.seconds = pictures_.seconds;
    out.frames = pictures_.frames;
    out.slowest = pictures_.slowest;
    if (!end_noted_)
    {
        read_frames();
        add_pictures(&out);
    }
    // The average has the first and last parts of a second in it, which no whole second has.
    out.slowest = std::min(out.slowest, out.speed());
    return out;
}

bool AppSession::send(const Hold &hold, std::int64_t milliseconds, std::string *error)
{
    std::string line =
        format("%lld %u %lld", ++command_, hold.buttons, static_cast<long long>(milliseconds));
    if (hold.sticks != Hold().sticks)
        for (const int axis : hold.sticks)
            line += " " + std::to_string(axis);
    return write_file(folders_.run / "buttons.txt", line + "\n", error);
}

// What the app has read from the controller so far: a line for every change.
std::vector<Hold> AppSession::readings() const
{
    std::string text;
    std::vector<Hold> all;
    read_file(folders_.run / "controller.txt", &text);
    text.resize(text.rfind('\n') + 1); // the last line may be half written; npos + 1 is 0
    for (const std::string &line : lines_of(text))
    {
        Hold read;
        long long at = 0;
        if (std::sscanf(line.c_str(), "%lld %x %d %d %d %d", &at, &read.buttons, &read.sticks[0],
                        &read.sticks[1], &read.sticks[2], &read.sticks[3]) == 6)
            all.push_back(read);
    }
    return all;
}

// Looks again and again until it is so, the time is over, or the app has ended.
bool AppSession::wait_until(std::int64_t milliseconds, const std::function<bool()> &so)
{
    const std::int64_t end = timeline_.now() + milliseconds;
    while (true)
    {
        const bool last = !running() || timeline_.now() >= end;
        if (so())
            return true;
        if (last)
            return false;
        sleep_ms(20);
    }
}

bool AppSession::press(const Hold &hold, std::int64_t milliseconds, std::string *error)
{
    // Whatever is in the file before the app looks for the first time is not for it.
    if (!wait_until(kFirstLookMs, [&] { return !readings().empty(); }))
    {
        *error = running() ? "the app does not read the controller" : "the app is not running";
        return false;
    }
    const std::size_t before = readings().size();
    if (!running() || !send(hold, std::clamp<std::int64_t>(milliseconds, 1, 5000), error))
    {
        if (error->empty())
            *error = "the app is not running";
        return false;
    }
    std::size_t at = before;
    const auto seen = [&]
    {
        const std::vector<Hold> all = readings();
        while (at < all.size() && !covers(all[at], hold))
            ++at;
        return at < all.size();
    };
    if (!wait_until(kNextLookMs, seen))
    {
        *error = running() ? "the app has stopped reading the controller: it hangs, or is busy"
                           : "the app ended before it saw the button";
        return false;
    }
    // Until it is let go, so that two presses of one button do not run into one. An app that
    // closes on this press never reads that, and that is fine.
    wait_until(milliseconds + kNextLookMs,
               [&]
               {
                   const std::vector<Hold> all = readings();
                   return std::any_of(all.begin() + static_cast<std::ptrdiff_t>(at), all.end(),
                                      [&](const Hold &read) { return !covers(read, hold); });
               });
    return true;
}

bool AppSession::take_picture(const fs::path &to, std::string *error, std::int64_t within)
{
    const fs::path folder = folders_.run / "pictures";
    if (!running())
    {
        *error = "the app is not running";
        return false;
    }
    if (!write_file(folders_.run / "take-picture", "now\n", error))
        return false;
    for (const std::int64_t end = timeline_.now() + within; timeline_.now() < end;)
    {
        std::error_code code;
        for (const fs::directory_entry &entry : fs::directory_iterator(folder, code))
        {
            // Complete once it can be read: it is written while we look.
            Picture picture;
            std::string unfinished;
            if (lower(text_of(entry.path().extension())) != ".png" ||
                !load_picture(entry.path(), &picture, &unfinished))
                continue;
            if (!copy_tree(entry.path(), to, nullptr, error))
                return false;
            return remove_tree(entry.path(), error);
        }
        if (!running())
        {
            *error = "the app ended before it showed another picture";
            return false;
        }
        sleep_ms(50);
    }
    *error = drawing() ? "the app has stopped showing new pictures"
                       : "the app has not shown anything yet";
    return false;
}

} // namespace tester
