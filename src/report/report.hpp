// PS5 App Tester - The results of a run: a page to read, and a file for other programs.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "check/check.hpp"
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
    std::vector<Finding> findings;
    std::vector<TestResult> tests;
    std::size_t planned = 0; // with fewer results than this, the run was stopped half way

    bool finished() const;
    bool passed() const; // every test, and no problem found in the package
};

// index.html, results.json and results.txt.
bool write_report(const RunResult &run, const fs::path &folder, std::string *error);

// The same in a few lines, for a terminal.
std::string report_text(const RunResult &run);

} // namespace tester
