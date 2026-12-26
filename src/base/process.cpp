// PS5 App Tester - Starting other programs, and ending them.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/process.hpp"

#include "base/text.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <map>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <condition_variable>
#include <csignal>
#include <fcntl.h>
#include <functional>
#include <mutex>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

namespace tester
{
namespace
{

#ifdef _WIN32

std::wstring wide(const std::string &utf8)
{
    return path_of(utf8).wstring();
}

// Every program we start is in this job, which ends them when our last handle
// to it goes: that is also when we crash or are ended from the Task Manager.
HANDLE job()
{
    static const HANDLE handle = []
    {
        const HANDLE made = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(made, JobObjectExtendedLimitInformation, &limits, sizeof(limits));
        return made;
    }();
    return handle;
}

// One argument as the receiving program's C library reads it back.
void add_argument(std::wstring *line, const std::wstring &argument)
{
    if (!line->empty())
        *line += L' ';
    if (!argument.empty() && argument.find_first_of(L" \t\"") == std::wstring::npos)
    {
        *line += argument;
        return;
    }
    *line += L'"';
    std::size_t backslashes = 0;
    for (const wchar_t c : argument)
    {
        if (c == L'\\')
            ++backslashes;
        else
        {
            if (c == L'"')
                line->append(backslashes + 1, L'\\');
            backslashes = 0;
        }
        *line += c;
    }
    line->append(backslashes, L'\\');
    *line += L'"';
}

struct NoCase
{
    bool operator()(const std::wstring &a, const std::wstring &b) const
    {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    }
};

std::wstring environment_with(const std::vector<std::pair<std::string, std::string>> &extra)
{
    std::map<std::wstring, std::wstring, NoCase> all;
    wchar_t *const block = GetEnvironmentStringsW();
    for (const wchar_t *entry = block; *entry != L'\0'; entry += std::wcslen(entry) + 1)
    {
        const wchar_t *equals = std::wcschr(entry + 1, L'='); // "=C:=C:\..." starts with one
        if (equals != nullptr)
            all[std::wstring(entry, equals)] = equals + 1;
    }
    FreeEnvironmentStringsW(block);
    for (const auto &[name, value] : extra)
        all[wide(name)] = std::wstring(value.empty() ? L"" : wide(value));
    std::wstring out;
    for (const auto &[name, value] : all)
        out += name + L'=' + value + L'\0';
    return out + L'\0';
}

std::string last_error()
{
    return explain(std::error_code(static_cast<int>(GetLastError()), std::system_category()));
}

struct CloseRequest
{
    DWORD process;
    bool asked;
};

BOOL CALLBACK ask_to_close(HWND window, LPARAM parameter)
{
    auto *request = reinterpret_cast<CloseRequest *>(parameter);
    DWORD owner = 0;
    GetWindowThreadProcessId(window, &owner);
    if (owner == request->process && IsWindowVisible(window) != 0)
    {
        PostMessageW(window, WM_CLOSE, 0, 0);
        request->asked = true;
    }
    return TRUE;
}

#else

// A child is ended with the thread that started it, not with the whole program: that is
// what PR_SET_PDEATHSIG means by "parent". So one thread that lives as long as the program
// starts them all.
class Starter
{
  public:
    static void run(const std::function<void()> &work)
    {
        static Starter *const only = new Starter;
        std::unique_lock lock(only->mutex_);
        only->free_.wait(lock, [] { return only->work_ == nullptr; });
        bool done = false;
        const std::function<void()> all = [&]
        {
            work();
            done = true;
        };
        only->work_ = &all;
        only->changed_.notify_one();
        only->finished_.wait(lock, [&] { return done; });
        only->work_ = nullptr;
        only->free_.notify_one();
    }

  private:
    Starter()
    {
        std::thread(
            [this]
            {
                std::unique_lock lock(mutex_);
                const std::function<void()> *last = nullptr;
                while (true)
                {
                    changed_.wait(lock, [&] { return work_ != nullptr && work_ != last; });
                    last = work_;
                    (*work_)();
                    finished_.notify_all();
                    free_.wait(lock, [&] { return work_ != last; });
                    last = nullptr;
                    free_.notify_one();
                }
            })
            .detach();
    }

    std::mutex mutex_;
    std::condition_variable changed_, finished_, free_;
    const std::function<void()> *work_ = nullptr;
};

#endif

} // namespace

Process::~Process()
{
    kill();
    release();
}

#ifdef _WIN32

void Process::release()
{
    if (process_ != nullptr)
        CloseHandle(process_);
    if (output_ != nullptr)
        CloseHandle(output_);
    process_ = nullptr;
    output_ = nullptr;
}

bool Process::start(const ProcessOptions &options, std::string *error)
{
    kill();
    release();
    started_ = false;
    ended_ = false;
    exit_code_ = 0;

    SECURITY_ATTRIBUTES inherit{};
    inherit.nLength = sizeof(inherit);
    inherit.bInheritHandle = TRUE;
    HANDLE read_end = nullptr;
    HANDLE write_end = nullptr;
    if (options.pipe)
    {
        if (CreatePipe(&read_end, &write_end, &inherit, 1 << 16) == 0)
        {
            *error = "cannot make a pipe: " + last_error();
            return false;
        }
        SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
    }
    else
    {
        const fs::path where = options.output.empty() ? fs::path(L"NUL") : options.output;
        write_end = CreateFileW(where.c_str(), FILE_APPEND_DATA | SYNCHRONIZE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &inherit,
                                OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (write_end == INVALID_HANDLE_VALUE)
        {
            *error = "cannot write " + text_of(where) + ": " + last_error();
            return false;
        }
    }
    const HANDLE nothing = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       &inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    // Only these handles go to the new program: with two started at once, each would
    // otherwise hold the other's pipe open and its output would never end.
    SIZE_T list_size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &list_size);
    std::vector<unsigned char> list(list_size);
    STARTUPINFOEXW startup{};
    startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(list.data());
    InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &list_size);
    HANDLE handles[] = {write_end, nothing};
    UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                              handles, sizeof(handles), nullptr, nullptr);
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = nothing;
    startup.StartupInfo.hStdOutput = write_end;
    startup.StartupInfo.hStdError = write_end;

    std::wstring line;
    add_argument(&line, options.program.wstring());
    for (const std::string &argument : options.arguments)
        add_argument(&line, wide(argument));
    std::wstring environment = environment_with(options.environment);
    PROCESS_INFORMATION made{};
    const BOOL ok = CreateProcessW(options.program.c_str(), line.data(), nullptr, nullptr, TRUE,
                                   CREATE_SUSPENDED | CREATE_NO_WINDOW |
                                       CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                                   environment.data(),
                                   options.folder.empty() ? nullptr : options.folder.c_str(),
                                   &startup.StartupInfo, &made);
    if (ok == 0)
        *error = "cannot start " + text_of(options.program) + ": " + last_error();
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    CloseHandle(write_end);
    CloseHandle(nothing);
    if (ok == 0)
    {
        if (read_end != nullptr)
            CloseHandle(read_end);
        return false;
    }
    AssignProcessToJobObject(job(), made.hProcess);
    ResumeThread(made.hThread);
    CloseHandle(made.hThread);
    process_ = made.hProcess;
    output_ = read_end;
    id_ = made.dwProcessId;
    started_ = true;
    return true;
}

bool Process::wait(std::int64_t milliseconds)
{
    if (!started_ || ended_)
        return true;
    if (WaitForSingleObject(process_, static_cast<DWORD>(milliseconds)) != WAIT_OBJECT_0)
        return false;
    DWORD code = 0;
    GetExitCodeProcess(process_, &code);
    exit_code_ = static_cast<int>(code);
    ended_ = true;
    return true;
}

bool Process::close_windows()
{
    if (!running())
        return false;
    CloseRequest request{static_cast<DWORD>(id_), false};
    EnumWindows(ask_to_close, reinterpret_cast<LPARAM>(&request));
    return request.asked;
}

void Process::kill()
{
    if (!started_ || ended_)
        return;
    TerminateProcess(process_, 137);
    wait(10 * 1000);
}

std::size_t Process::read(char *buffer, std::size_t size)
{
    DWORD got = 0;
    if (output_ == nullptr ||
        ReadFile(output_, buffer, static_cast<DWORD>(std::min<std::size_t>(size, 1 << 20)), &got,
                 nullptr) == 0)
        return 0;
    return got;
}

fs::path own_program()
{
    std::wstring name(32768, L'\0');
    name.resize(GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size())));
    return fs::path(name);
}

fs::path find_program(const std::string &name)
{
    std::wstring found(32768, L'\0');
    const DWORD length = SearchPathW(nullptr, wide(name).c_str(), L".exe",
                                     static_cast<DWORD>(found.size()), found.data(), nullptr);
    found.resize(length < found.size() ? length : 0);
    return fs::path(found);
}

#else

void Process::release()
{
    if (output_ >= 0)
        close(output_);
    output_ = -1;
}

bool Process::start(const ProcessOptions &options, std::string *error)
{
    kill();
    release();
    started_ = false;
    ended_ = false;
    exit_code_ = 0;

    int ends[2] = {-1, -1};
    int out = -1;
    if (options.pipe)
    {
        if (pipe2(ends, O_CLOEXEC) != 0)
        {
            *error = std::string("cannot make a pipe: ") + std::strerror(errno);
            return false;
        }
        out = ends[1];
    }
    else
    {
        const fs::path where = options.output.empty() ? fs::path("/dev/null") : options.output;
        out = open(where.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
        if (out < 0)
        {
            *error = "cannot write " + text_of(where) + ": " + std::strerror(errno);
            return false;
        }
    }
    const int nothing = open("/dev/null", O_RDONLY | O_CLOEXEC);

    // Everything the child needs is made before the fork: after it, only
    // the plainest system calls are allowed in a program with threads.
    std::map<std::string, std::string> all;
    for (char **entry = environ; *entry != nullptr; ++entry)
    {
        const char *equals = std::strchr(*entry, '=');
        if (equals != nullptr)
            all[std::string(*entry, static_cast<std::size_t>(equals - *entry))] = equals + 1;
    }
    for (const auto &[name, value] : options.environment)
        all[name] = value;
    std::vector<std::string> environment;
    for (const auto &[name, value] : all)
        environment.push_back(name + "=" + value);
    std::vector<std::string> arguments = {options.program.string()};
    arguments.insert(arguments.end(), options.arguments.begin(), options.arguments.end());
    std::vector<char *> argv;
    for (std::string &argument : arguments)
        argv.push_back(argument.data());
    argv.push_back(nullptr);
    std::vector<char *> envp;
    for (std::string &entry : environment)
        envp.push_back(entry.data());
    envp.push_back(nullptr);
    int trouble[2] = {-1, -1};
    if (pipe2(trouble, O_CLOEXEC) != 0)
        trouble[0] = trouble[1] = -1;
    const pid_t parent = getpid();
    pid_t child = -1;
    Starter::run(
        [&]
        {
            child = fork();
            if (child != 0)
                return;
            prctl(PR_SET_PDEATHSIG, SIGKILL);
            if (getppid() != parent)
                _exit(127);
            dup2(nothing, 0);
            dup2(out, 1);
            dup2(out, 2);
            if (options.folder.empty() || chdir(options.folder.c_str()) == 0)
                execve(argv[0], argv.data(), envp.data());
            const int code = errno;
            [[maybe_unused]] const ssize_t told = write(trouble[1], &code, sizeof(code));
            _exit(127);
        });
    close(out);
    close(nothing);
    if (trouble[1] >= 0)
        close(trouble[1]);
    int code = child < 0 ? errno : 0;
    if (child > 0 && trouble[0] >= 0 && ::read(trouble[0], &code, sizeof(code)) != sizeof(code))
        code = 0;
    if (trouble[0] >= 0)
        close(trouble[0]);
    if (code != 0)
    {
        if (child > 0)
            waitpid(child, nullptr, 0);
        if (ends[0] >= 0)
            close(ends[0]);
        *error = "cannot start " + text_of(options.program) + ": " + std::strerror(code);
        return false;
    }
    output_ = ends[0];
    id_ = static_cast<unsigned long>(child);
    started_ = true;
    return true;
}

bool Process::wait(std::int64_t milliseconds)
{
    if (!started_ || ended_)
        return true;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    while (true)
    {
        int status = 0;
        const pid_t got = waitpid(static_cast<pid_t>(id_), &status, WNOHANG);
        if (got == static_cast<pid_t>(id_) || (got < 0 && errno == ECHILD))
        {
            exit_code_ = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
            ended_ = true;
            return true;
        }
        if (std::chrono::steady_clock::now() >= until)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

bool Process::close_windows()
{
    if (!running())
        return false;
    ::kill(static_cast<pid_t>(id_), SIGTERM);
    return true;
}

void Process::kill()
{
    if (!started_ || ended_)
        return;
    ::kill(static_cast<pid_t>(id_), SIGKILL);
    wait(10 * 1000);
}

std::size_t Process::read(char *buffer, std::size_t size)
{
    if (output_ < 0)
        return 0;
    ssize_t got = 0;
    while ((got = ::read(output_, buffer, size)) < 0 && errno == EINTR)
        continue;
    return got > 0 ? static_cast<std::size_t>(got) : 0;
}

fs::path own_program()
{
    std::error_code code;
    return fs::read_symlink("/proc/self/exe", code);
}

fs::path find_program(const std::string &name)
{
    const char *path = std::getenv("PATH");
    for (const std::string &folder : split(path != nullptr ? path : "/usr/bin:/bin", ':'))
        if (access((folder + "/" + name).c_str(), X_OK) == 0)
            return fs::path(folder) / name;
    return {};
}

#endif

bool Process::running()
{
    return started_ && !wait(0);
}

bool run_program(const ProcessOptions &options, std::int64_t milliseconds, std::string *printed,
                 int *exit_code, std::string *error)
{
    ProcessOptions piped = options;
    piped.pipe = true;
    Process process;
    if (!process.start(piped, error))
        return false;
    std::string text;
    std::thread reader(
        [&]
        {
            char buffer[1 << 14];
            while (const std::size_t got = process.read(buffer, sizeof(buffer)))
                text.append(buffer, got);
        });
    const bool ended = process.wait(milliseconds);
    if (!ended)
        process.kill();
    reader.join();
    if (printed != nullptr)
        *printed = std::move(text);
    if (exit_code != nullptr)
        *exit_code = process.exit_code();
    if (!ended)
        *error = text_of(options.program.filename()) + " did not finish in " +
                 show_duration(milliseconds);
    return ended;
}

} // namespace tester
