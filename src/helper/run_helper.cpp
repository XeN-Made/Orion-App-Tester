// ORION App Tester - "ps5test run-helper": the process a helper program runs in.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "helper/run_helper.hpp"

#include "base/text.hpp"
#include "helper/image.hpp"
#include "helper/world.hpp"

#include <atomic>
#include <cstdio>
#include <thread>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <csignal>
#include <sys/mman.h>
#include <ucontext.h>
#endif

namespace tester::helper
{
namespace
{

Image *g_image = nullptr;

// A fault in the helper or in a function it called: says where, and ends it.
[[noreturn]] void crashed(const char *what, std::uintptr_t code, std::uintptr_t stack,
                          std::uintptr_t stack_end)
{
    static std::atomic<bool> already{false};
    if (already.exchange(true))
        while (true) // another thread is telling
            std::this_thread::sleep_for(std::chrono::seconds(1));
    std::string where = g_image->name_at(code);
    if (where.empty())
    {
        // Inside a console function: who called it is the first place in the helper's code
        // on the stack.
        for (std::uintptr_t at = (stack + 7) & ~std::uintptr_t{7};
             at + 8 <= stack_end && at < stack + 65536; at += 8)
        {
            const auto value = *reinterpret_cast<const std::uintptr_t *>(at);
            if (!g_image->holds_code(value))
                continue;
            const std::string called = g_image->called_before(value);
            where = (called.empty() ? std::string("a console function") : called + "()") +
                    ", called from " + g_image->name_at(value);
            break;
        }
    }
    world().note(Kind::crash, world().name + " crashed: " + what + " in " +
                                  (where.empty() ? std::string("an unknown place") : where));
    std::fflush(stdout);
    _exit(139);
}

#ifdef _WIN32

LONG CALLBACK on_fault(EXCEPTION_POINTERS *fault)
{
    std::string what;
    const EXCEPTION_RECORD &record = *fault->ExceptionRecord;
    switch (record.ExceptionCode)
    {
    case EXCEPTION_ACCESS_VIOLATION:
    {
        const char *how = record.ExceptionInformation[0] == 0   ? "reads"
                          : record.ExceptionInformation[0] == 1 ? "writes to"
                                                                : "jumps to";
        what = format("it %s address 0x%llx", how,
                      static_cast<unsigned long long>(record.ExceptionInformation[1]));
        break;
    }
    case EXCEPTION_STACK_OVERFLOW:
        what = "its stack is full";
        break;
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
        what = "it runs an instruction that does not exist";
        break;
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
        what = "it divides by zero";
        break;
    case EXCEPTION_BREAKPOINT:
        what = "it stopped itself";
        break;
    default:
        return EXCEPTION_CONTINUE_SEARCH;
    }
    ULONG_PTR low = 0;
    ULONG_PTR high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    crashed(what.c_str(), fault->ContextRecord->Rip, fault->ContextRecord->Rsp, high);
}

} // namespace

void watch_for_faults()
{
    static void *const watching = AddVectoredExceptionHandler(1, on_fault);
    static_cast<void>(watching);
    ULONG spare = 65536; // for the handler itself when the stack is full
    SetThreadStackGuarantee(&spare);
}

namespace
{

#else

void on_fault(int signal, siginfo_t *info, void *context)
{
    const auto &registers = static_cast<const ucontext_t *>(context)->uc_mcontext.gregs;
    const char *kind = signal == SIGSEGV || signal == SIGBUS ? "it uses address 0x%llx"
                       : signal == SIGFPE                    ? "it divides by zero"
                       : signal == SIGILL ? "it runs an instruction that does not exist"
                                          : "it stopped itself";
    char what[96];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-nonliteral"
#pragma clang diagnostic ignored "-Wformat-extra-args"
    std::snprintf(what, sizeof(what), kind, reinterpret_cast<unsigned long long>(info->si_addr));
#pragma clang diagnostic pop
    pthread_attr_t attributes;
    void *low = nullptr;
    std::size_t size = 0;
    pthread_getattr_np(pthread_self(), &attributes);
    pthread_attr_getstack(&attributes, &low, &size);
    crashed(what, static_cast<std::uintptr_t>(registers[REG_RIP]),
            static_cast<std::uintptr_t>(registers[REG_RSP]),
            reinterpret_cast<std::uintptr_t>(low) + size);
}

} // namespace

void watch_for_faults()
{
    stack_t stack = {};
    stack.ss_size = 256 * 1024;
    stack.ss_sp =
        mmap(nullptr, stack.ss_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    sigaltstack(&stack, nullptr);
    struct sigaction action = {};
    action.sa_sigaction = on_fault;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (const int signal : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP})
        sigaction(signal, &action, nullptr);
}

namespace
{

#endif

void run_main(void *)
{
    std::string name = world().name;
    char *arguments[] = {name.data(), nullptr};
    char *environment[] = {nullptr};
    if (!knows_firmware(g_image->start_up))
    {
        const std::uint32_t firmware = world().firmware;
        world().note(Kind::crash,
                     world().name +
                         format(" does not start on firmware %x.%02x: the start-up code that the "
                                "payload SDK put into it does not know this firmware. A console's "
                                "loader takes it all the same, and it ends before its main(). "
                                "Build it with an SDK that knows the firmware",
                                firmware >> 24, (firmware >> 16) & 0xFF));
        finish(126);
    }
    for (const Plain function : g_image->first)
        function();
    const int code = g_image->main(1, arguments, environment);
    for (const Plain function : g_image->last)
        function();
    finish(code);
}

} // namespace

int run_helper(const std::vector<std::string> &arguments)
{
    std::string elf_path;
    std::string token;
    std::int64_t port = 0;
    std::int64_t firmware = 0;
    std::int64_t address = kThisPc;
    for (std::size_t i = 0; i < arguments.size(); ++i)
    {
        const std::string &name = arguments[i];
        const std::string value = i + 1 < arguments.size() ? arguments[i + 1] : std::string();
        if (name == "--root")
            world().root = path_of(value);
        else if (name == "--port")
            parse_number(value, &port);
        else if (name == "--token")
            token = value;
        else if (name == "--name")
            world().name = value;
        else if (name == "--app")
            world().app = value;
        else if (name == "--firmware")
            parse_number(value, &firmware);
        else if (name == "--address")
            parse_number(value, &address);
        else if (name == "--open-network")
        {
            world().open_network = true;
            continue;
        }
        else
        {
            elf_path = name;
            continue;
        }
        ++i;
    }
    world().firmware = static_cast<std::uint32_t>(firmware);
    world().address = static_cast<std::uint32_t>(address);
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY); // what a helper prints is passed on as it is
#endif
    std::string error;
    if (elf_path.empty() || port == 0 || world().root.empty())
    {
        std::fprintf(stderr, "run-helper is started by the tester itself\n");
        return 2;
    }
    if (!world().connect(static_cast<int>(port), token, &error))
    {
        std::fprintf(stderr, "cannot reach the tester: %s\n", error.c_str());
        return 2;
    }
    static elf::File file;
    static Image image;
    std::string bytes;
    if (!read_file(path_of(elf_path), &bytes, &error) || !file.parse(std::move(bytes), &error) ||
        !image.load(file, all_functions(), &error))
    {
        world().note(Kind::crash, world().name + " could not be started: " + error);
        return 126;
    }
    g_image = &image;
    if (!run_on_thread(run_main, nullptr, kMainStack))
        return 126;
    while (true) // finish() ends the process
        std::this_thread::sleep_for(std::chrono::hours(1));
}

} // namespace tester::helper
