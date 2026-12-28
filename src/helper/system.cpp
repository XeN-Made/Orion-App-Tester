// PS5 App Tester - The console's own services for helper programs, and the process they run in.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/text.hpp"
#include "helper/format.hpp"
#include "helper/host.hpp"
#include "helper/start_up.hpp"
#include "helper/world.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace tester::helper
{
namespace
{

using namespace bsd;

constexpr std::int32_t kUser = 0x10000000; // the first user of a console

// ---- Titles, messages, users ----

struct Notification
{
    char head[45];
    char message[3075];
};

CONSOLE int c_notify(int, const Notification *request, std::uint64_t size, int)
{
    if (size < sizeof(Notification::head) + 1)
        return kEinval;
    const std::uint64_t most =
        std::min<std::uint64_t>(size, sizeof(Notification)) - sizeof(Notification::head);
    const void *end = std::memchr(request->message, 0, most);
    const auto length = end != nullptr ? static_cast<const char *>(end) - request->message
                                       : static_cast<std::ptrdiff_t>(most);
    world().ask({"notify", std::string(request->message, static_cast<std::size_t>(length))});
    return 0;
}

CONSOLE int c_app_in_front()
{
    return static_cast<int>(world().ask_number({"front"}));
}

CONSOLE int c_launch(const char *title, char *const *arguments, const void *)
{
    std::vector<std::string> question = {"launch", title != nullptr ? title : ""};
    for (; arguments != nullptr && *arguments != nullptr; ++arguments)
        question.emplace_back(*arguments);
    return static_cast<int>(world().ask_number(question));
}

CONSOLE int c_user(std::int32_t *user)
{
    *user = kUser;
    return 0;
}

CONSOLE int c_user_name(std::int32_t, char *out, std::uint64_t size)
{
    std::snprintf(out, size, "%s", "Tester");
    return 0;
}

CONSOLE int fine()
{
    return 0;
}

struct Package // what the installer is told about a package
{
    const char *address;
    const char *spare[3];
    const char *name;
    const char *icon;
};

CONSOLE int c_install(const Package *package, void *, void *)
{
    return static_cast<int>(
        world().ask_number({"install", package->address != nullptr ? package->address : "",
                            package->name != nullptr ? package->name : ""}));
}

CONSOLE int c_uninstall(const char *title)
{
    return static_cast<int>(world().ask_number({"uninstall", title}));
}

// ---- The process ----

std::mutex g_ending_mutex;
std::vector<CONSOLE void (*)()> g_at_end;

CONSOLE int c_getpid()
{
#ifdef _WIN32
    return static_cast<int>(GetCurrentProcessId() & 0x7FFFFFFF);
#else
    return static_cast<int>(::getpid());
#endif
}

CONSOLE int c_getppid()
{
    return 1;
}

[[noreturn]] CONSOLE void c_exit(int code)
{
    finish(code);
}

[[noreturn]] CONSOLE void c_abort()
{
    world().note(Kind::crash, world().name + " called abort()");
    finish(134);
}

CONSOLE int c_atexit(CONSOLE void (*function)())
{
    const std::lock_guard lock(g_ending_mutex);
    g_at_end.push_back(function);
    return 0;
}

CONSOLE const char *c_getenv(const char *)
{
    return nullptr;
}

CONSOLE int c_setenv(const char *, const char *, int)
{
    return 0;
}

CONSOLE void *c_signal(int, void *)
{
    return nullptr; // it was the usual one
}

CONSOLE int c_kill(int process, int signal)
{
    if (process == c_getpid() && signal != 0)
        finish(128 + signal);
    if (process == c_getpid())
        return 0;
    world().note(Kind::warning,
                 world().name + format(" sends signal %d to process %d, which does nothing here",
                                       signal, process));
    return fail(3); // no such process
}

CONSOLE std::int64_t c_sysconf(int name)
{
    switch (name)
    {
    case 47: // the size of a page
        return 0x4000;
    case 57: // processors
    case 58:
        return 16;
    case 5: // open files
        return 1024;
    default:
        return fail(kEinval);
    }
}

CONSOLE int c_getpagesize()
{
    return 0x4000;
}

int give(const void *value, std::uint64_t size, void *out, std::uint64_t *room)
{
    if (room == nullptr)
        return out == nullptr ? 0 : fail(kEfault);
    if (out != nullptr)
    {
        std::memcpy(out, value, std::min(size, *room));
        if (*room < size)
            return fail(kEnomem);
    }
    *room = size;
    return 0;
}

CONSOLE int c_sysctlbyname(const char *name, void *out, std::uint64_t *room, const void *,
                           std::uint64_t)
{
    const std::uint32_t firmware = world().firmware;
    const std::string wanted = name;
    const auto text = [&](const std::string &value)
    { return give(value.c_str(), value.size() + 1, out, room); };
    const auto number = [&](std::uint32_t value) { return give(&value, sizeof(value), out, room); };
    if (wanted == "kern.version")
        return text(
            format("FreeBSD 11.0-RELEASE #0 r0/releases/%02x.%02x: built for the PS5 App Tester\n",
                   firmware >> 24, (firmware >> 16) & 0xFF));
    if (wanted == "kern.sdk_version")
        return number(firmware);
    if (wanted == "kern.ostype")
        return text("FreeBSD");
    if (wanted == "kern.osrelease")
        return text("11.0-RELEASE");
    if (wanted == "hw.ncpu")
        return number(16);
    if (wanted == "hw.pagesize")
        return number(0x4000);
    world().note(Kind::warning, world().name + " asks the system for \"" + wanted +
                                    "\", which the tester does not know");
    return fail(kEnoent);
}

// ---- Memory from the system ----

std::mutex g_maps_mutex;
std::map<void *, std::uint64_t> g_maps;

CONSOLE void *c_mmap(void *, std::uint64_t size, int, int flags, int number, std::int64_t offset)
{
    constexpr int kShared = 1;
    constexpr int kAnonymous = 0x1000;
    void *const failed = reinterpret_cast<void *>(~std::uintptr_t{0});
    const std::shared_ptr<Open> open = (flags & kAnonymous) != 0 ? nullptr : descriptor(number);
    if (size == 0 || ((flags & kAnonymous) == 0 && (open == nullptr || open->is != Open::Is::file)))
    {
        fail(size == 0 ? kEinval : kEbadf);
        return failed;
    }
    if (open != nullptr && (flags & kShared) != 0 && (open->flags & kAccessMask) != kReadOnly)
    {
        world().note(Kind::warning, world().name + " maps a file it also writes to, which the "
                                                   "tester cannot do: it is told that this failed");
        fail(kEinval);
        return failed;
    }
    void *memory = allocate(size, 0x4000);
    if (memory == nullptr)
    {
        fail(kEnomem);
        return failed;
    }
    std::memset(memory, 0, size);
    if (open != nullptr)
    {
        std::int64_t got = 0;
        host_read(open->handle, memory, size, offset, &got);
    }
    const std::lock_guard lock(g_maps_mutex);
    g_maps[memory] = size;
    return memory;
}

CONSOLE int c_munmap(void *memory, std::uint64_t)
{
    {
        const std::lock_guard lock(g_maps_mutex);
        if (g_maps.erase(memory) == 0)
            return fail(kEinval);
    }
    release(memory);
    return 0;
}

// ---- System calls made without the C library ----

using Direct = CONSOLE std::int64_t (*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
                                        std::uint64_t, std::uint64_t);

// A system call fills six registers whatever it is, and the function behind it reads as many as
// it has parameters. That its type is another one is on purpose, so the check for it is off.
__attribute__((no_sanitize("function"))) CONSOLE std::int64_t
c_syscall(std::int64_t number, std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t d,
          std::uint64_t e, std::uint64_t f)
{
    void *known = all_functions().find(format("system call %lld", static_cast<long long>(number)));
    if (known != nullptr)
        return reinterpret_cast<Direct>(known)(a, b, c, d, e, f);
    if (start_up_asks_kernel())
        return -1;
    world().note(Kind::warning,
                 world().name + format(" makes system call %lld directly, which the tester does "
                                       "not know: it is told that there is no such call",
                                       static_cast<long long>(number)));
    return kEnosys;
}

CONSOLE std::int64_t raw_getpid()
{
    return c_getpid();
}

// What a module says of itself. The SDK looks for the firmware in what one of the system's own
// modules was made for, which is all that is there.
CONSOLE std::int64_t raw_module_member(int, int, const void **out)
{
    static std::array<std::uint16_t, 32> parameters{};
    parameters[0x16 / 2] = static_cast<std::uint16_t>(world().firmware >> 16);
    *out = parameters.data();
    return 0;
}

// ---- What the payload SDK puts into every helper to reach the kernel ----

std::atomic<std::uint64_t> g_authid{0x4800000000010003ULL};

CONSOLE std::uint32_t k_firmware()
{
    return world().firmware;
}

CONSOLE std::uint64_t k_get_authid(int)
{
    return g_authid;
}

CONSOLE int k_set_authid(int, std::uint64_t authid)
{
    g_authid = authid;
    return 0;
}

CONSOLE std::int64_t k_some_address()
{
    return static_cast<std::int64_t>(
        0xFFFF800000001000ULL); // "there is one": it is only ever handed back
}

CONSOLE int k_get_caps(int, std::uint8_t *caps)
{
    std::memset(caps, 0xFF, 16);
    return 0;
}

CONSOLE int k_get_attributes(int, std::uint8_t *attributes)
{
    std::memset(attributes, 0, 32);
    return 0;
}

struct PayloadArguments
{
    void *dlsym;
    int *pipe, *pair;
    std::int64_t pipe_address, data_address;
    int *out;
};

CONSOLE PayloadArguments *p_arguments()
{
    static int nowhere = 0;
    static int pipes[4] = {-1, -1, -1, -1};
    static PayloadArguments arguments{nullptr, pipes, pipes + 2, 0, 0, &nowhere};
    return &arguments;
}

CONSOLE void k_log_line(const char *text)
{
    std::printf("%s\n", text);
    std::fflush(stdout);
}

CONSOLE int k_log(const std::uint64_t *named, Arguments *rest)
{
    const std::string text =
        print(reinterpret_cast<const char *>(static_cast<std::uintptr_t>(named[0])), *rest);
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
    return static_cast<int>(text.size());
}

} // namespace

[[noreturn]] void finish(int code)
{
    static std::atomic<bool> ending{false};
    if (ending.exchange(true))
        while (true) // another thread is at it; what is left of the process ends with that
            std::this_thread::sleep_for(std::chrono::seconds(1));
    std::vector<CONSOLE void (*)()> last;
    {
        const std::lock_guard lock(g_ending_mutex);
        last.swap(g_at_end);
    }
    for (auto each = last.rbegin(); each != last.rend(); ++each)
        (*each)();
    std::fflush(stdout);
    _exit(code & 0xFF); // no destructors: the helper's other threads are still running
}

void add_system(Table *table)
{
    table->add("sceKernelSendNotificationRequest", c_notify);
    table->add("sceSystemServiceGetAppIdOfRunningBigApp", c_app_in_front);
    table->add("sceSystemServiceLaunchApp", c_launch);
    table->add("sceUserServiceInitialize", fine);
    table->add("sceUserServiceInitialize2", fine);
    table->add("sceUserServiceTerminate", fine);
    table->add("sceUserServiceGetForegroundUser", c_user);
    table->add("sceUserServiceGetInitialUser", c_user);
    table->add("sceUserServiceGetUserName", c_user_name);
    table->add("sceAppInstUtilInitialize", fine);
    table->add("sceAppInstUtilTerminate", fine);
    table->add("sceAppInstUtilInstallByPackage", c_install);
    table->add("sceAppInstUtilAppUnInstall", c_uninstall);

    table->add("getpid", c_getpid);
    table->add("_getpid", c_getpid);
    table->add("getppid", c_getppid);
    table->add("getuid", fine); // the loader's helpers run as root
    table->add("geteuid", fine);
    table->add("getgid", fine);
    table->add("getegid", fine);
    table->add("setuid", fine);
    table->add("setgid", fine);
    table->add("exit", c_exit);
    table->add("_exit", c_exit);
    table->add("_Exit", c_exit);
    table->add("quick_exit", c_exit);
    table->add("abort", c_abort);
    table->add("atexit", c_atexit);
    table->add("getenv", c_getenv);
    table->add("setenv", c_setenv);
    table->add("signal", c_signal);
    table->add("sigaction", fine);
    table->add("sigprocmask", fine);
    table->add("pthread_sigmask", fine);
    table->add("kill", c_kill);
    table->add("sysconf", c_sysconf);
    table->add("getpagesize", c_getpagesize);
    table->add("sysctlbyname", c_sysctlbyname);
    table->add("mmap", c_mmap);
    table->add("munmap", c_munmap);
    table->add("mprotect", fine);
    table->add("madvise", fine);
    table->add("setpriority", fine);

    table->add("system call 1", c_exit);
    table->add("system call 20", raw_getpid);
    table->add("system call 24", fine);
    table->add("system call 25", fine);
    table->add("system call 649", raw_module_member);

    // These replace functions inside the helper itself.
    table->add("inside syscall", c_syscall);
    table->add("inside __syscall", c_syscall);
    table->add("inside __crt_syscall", c_syscall);
    table->add("inside kernel_get_fw_version", k_firmware);
    table->add("inside kernel_get_ucred_authid", k_get_authid);
    table->add("inside kernel_set_ucred_authid", k_set_authid);
    table->add("inside kernel_get_ucred_caps", k_get_caps);
    table->add("inside kernel_get_ucred_attrs", k_get_attributes);
    table->add("inside kernel_get_root_vnode", k_some_address);
    table->add("inside kernel_get_proc", k_some_address);
    table->add("inside kernel_get_proc_ucred", k_some_address);
    table->add("inside kernel_get_proc_filedesc", k_some_address);
    table->add("inside kernel_get_proc_rootdir", k_some_address);
    table->add("inside kernel_get_proc_jaildir", k_some_address);
    table->add("inside kernel_get_ucred_prison", k_some_address);
    for (const char *name : {"uid", "ruid", "svuid", "rgid", "svgid"})
        table->add(format("inside kernel_get_ucred_%s", name), fine);
    for (const char *name :
         {"ucred_uid", "ucred_ruid", "ucred_svuid", "ucred_rgid", "ucred_svgid", "ucred_caps",
          "ucred_attrs", "ucred_prison", "proc_rootdir", "proc_jaildir", "vmem_protection"})
        table->add(format("inside kernel_set_%s", name), fine);
    table->add("inside payload_get_args", p_arguments);
    table->add("inside payload_exit", c_exit);
    table->add("inside klog_puts", k_log_line);
    table->add("inside klog_perror", k_log_line);
    table->add("inside klog_printf", variadic<int, 1, k_log>);
}

} // namespace tester::helper
