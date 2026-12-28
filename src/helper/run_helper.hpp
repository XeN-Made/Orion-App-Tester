// ORION App Tester - "ps5test run-helper": the process a helper program runs in.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <vector>

namespace tester::helper
{

// Only the tester itself starts this. The exit code is the helper's own.
int run_helper(const std::vector<std::string> &arguments);

} // namespace tester::helper
