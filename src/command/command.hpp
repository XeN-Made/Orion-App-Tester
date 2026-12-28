// ORION App Tester - The ps5test command: what it is asked to do, and its exit code.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <vector>

namespace tester
{

constexpr int kAllWell = 0;
constexpr int kFailed = 1;      // a test failed, or the package has a problem
constexpr int kCouldNotRun = 2; // nothing can be said about the app

// Runs the command with these arguments (without the program's own name).
int run_command(const std::vector<std::string> &arguments);

} // namespace tester
