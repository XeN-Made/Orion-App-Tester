// ORION App Tester - The results of a run: a page to read, and a file for other programs.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "check/check.hpp"
#include "check/firmware.hpp"
#include "check/safety.hpp"
#include "script/runner.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tester
{

struct RunResult
{
    Package app;
    std::string when; // "2026-12-25 18:04"
    std::int64_t took = 0;
    std::string pc;     // system, processor and graphics, as AnyPS5 saw them
    std::string engine; // the AnyPS5 it ran with
    Hardware hardware;  // what of the PC the app got
    std::vector<Finding> findings;
    Safety safety;            // what it could do to a console; says nothing about passing
    Firmware firmware;        // which one it was made for
    bool only_safety = false; // it was read and not run
    std::vector<TestResult> tests;
    std::size_t planned = 0; // with fewer results than this, the run was stopped half way
    int at_once = 1;         // how many tests ran at the same time

    bool finished() const;
    bool passed() const; // every test, and no problem found in the package
};

// index.html, results.json and results.txt.
bool write_report(const RunResult &run, const fs::path &folder, std::string *error);

// What the PS5 profile did on this PC.
std::string profile_text(const Hardware &hardware);

// The same in a few lines, for a terminal.
std::string report_text(const RunResult &run);
// One test of it: "  passed  Its name (12.4 s)", and why below that when it failed.
std::string result_text(const TestResult &test);

} // namespace tester
