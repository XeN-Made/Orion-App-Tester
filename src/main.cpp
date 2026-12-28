// ORION App Tester - The ps5test program.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/net.hpp"
#include "command/command.hpp"
#include "helper/run_helper.hpp"

#ifdef _WIN32
#include "base/files.hpp"

#include <windows.h>
#endif

using namespace tester;

#ifdef _WIN32
int wmain(int count, wchar_t **values)
{
    SetConsoleOutputCP(CP_UTF8);
    // A crash ends a program without a window that waits for somebody to close it.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    std::vector<std::string> arguments;
    for (int i = 1; i < count; ++i)
        arguments.push_back(utf8_of(values[i]));
#else
int main(int count, char **values)
{
    const std::vector<std::string> arguments(values + 1, values + count);
#endif
    start_sockets();
    if (!arguments.empty() &&
        arguments[0] == "run-helper") // the tester runs itself for each helper
        return helper::run_helper({arguments.begin() + 1, arguments.end()});
    return run_command(arguments);
}
