// ORION App Tester - Runs the tester's own tests.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
//   unit_tests [part of a name] [--part 2/4] [--list]
//
// The same program also plays other parts for the tests: the ps5test command, the process a
// helper runs in, and the app under test (fake_app.cpp).

#include "test.hpp"

#include "base/net.hpp"
#include "base/text.hpp"
#include "command/command.hpp"
#include "fake_app.hpp"
#include "helper/run_helper.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace tester::testing
{
namespace
{

struct Test
{
    std::string name; // "script: a_name"
    void (*function)();
};

std::vector<Test> &tests()
{
    static std::vector<Test> all;
    return all;
}

std::atomic<int> g_failed{0};

} // namespace

Registration::Registration(const char *file, const char *name, void (*function)())
{
    std::string group = text_of(fs::path(file).stem());
    if (group.ends_with("_test"))
        group.resize(group.size() - 5);
    tests().push_back({group + ": " + name, function});
}

bool check(bool good, const char *file, int line, const std::string &what)
{
    if (!good)
    {
        ++g_failed;
        std::printf("    %s:%d: %s\n", text_of(fs::path(file).filename()).c_str(), line,
                    what.c_str());
        std::fflush(stdout);
    }
    return good;
}

int failures()
{
    return g_failed;
}

TempFolder::TempFolder()
{
    std::random_device random;
    path_ = fs::temp_directory_path() / path_of(format("ps5test \xC3\xBC\xC3\xB1 %08x", random()));
    fs::create_directories(path_);
}

TempFolder::~TempFolder()
{
    std::string error;
    if (!remove_tree(path_, &error))
        check(false, __FILE__, __LINE__, "the test's folder could not be removed: " + error);
}

namespace
{

int run_tests(const std::vector<std::string> &arguments)
{
    std::string only;
    std::size_t part = 1;
    std::size_t parts = 1;
    bool list = false;
    for (std::size_t i = 0; i < arguments.size(); ++i)
    {
        if (arguments[i] == "--list")
            list = true;
        else if (arguments[i] == "--part" && i + 1 < arguments.size())
        {
            const std::vector<std::string> numbers = split(arguments[++i], '/');
            part = std::strtoul(numbers.front().c_str(), nullptr, 10);
            parts = std::strtoul(numbers.back().c_str(), nullptr, 10);
        }
        else
            only = arguments[i];
    }
    int ran = 0;
    int bad = 0;
    const auto began = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < tests().size(); ++i)
    {
        const Test &test = tests()[i];
        if (!contains(test.name, only) || i % parts != part - 1)
            continue;
        if (list)
        {
            std::printf("%s\n", test.name.c_str());
            continue;
        }
        const int before = g_failed;
        const auto start = std::chrono::steady_clock::now();
        test.function();
        const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - start)
                              .count();
        const bool good = g_failed == before;
        ++ran;
        bad += good ? 0 : 1;
        if (!good || took >= 2000)
            std::printf("%s %s (%lld ms)\n", good ? "slow  " : "FAILED", test.name.c_str(),
                        static_cast<long long>(took));
        std::fflush(stdout);
    }
    if (list)
        return 0;
    const auto took =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    std::printf("%d of %d tests passed in %.1f s%s\n", ran - bad, ran, took,
                ran == 0 ? ": there is no such test" : "");
    return bad == 0 && ran != 0 ? 0 : 1;
}

} // namespace
} // namespace tester::testing

#ifdef _WIN32
int wmain(int count, wchar_t **values)
{
    SetConsoleOutputCP(CP_UTF8);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    std::vector<std::string> arguments;
    for (int i = 1; i < count; ++i)
        arguments.push_back(tester::utf8_of(values[i]));
#else
int main(int count, char **values)
{
    const std::vector<std::string> arguments(values + 1, values + count);
#endif
    tester::start_sockets();
    if (!arguments.empty() && arguments[0] == "run-helper")
        return tester::helper::run_helper({arguments.begin() + 1, arguments.end()});
    if (!arguments.empty() && arguments[0] == "command")
        return tester::run_command({arguments.begin() + 1, arguments.end()});
    if (std::getenv("APS5_PAD_INPUT_FILE") != nullptr) // started as the app under test
        return tester::testing::fake_app();
    if (!arguments.empty() && arguments[0] == "child") // for the tests of starting programs
        return tester::testing::child(arguments);
    return tester::testing::run_tests(arguments);
}
