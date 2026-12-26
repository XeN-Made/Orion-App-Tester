// PS5 App Tester - Runs a test: its own console, its steps, and what came of it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "anyps5/app_files.hpp"
#include "base/timeline.hpp"
#include "script/script.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tester
{

enum class Outcome : unsigned char
{
    passed,
    failed,
    skipped, // a step before it failed
};

struct StepResult
{
    std::string text; // as written in the test
    int line = 0;
    Outcome outcome = Outcome::skipped;
    std::int64_t at = 0;
    std::int64_t took = 0;
    std::string message; // what was wrong, or a remark
};

struct PictureResult
{
    std::string name;
    std::string file; // beside the report
    std::int64_t at = 0;
    bool of_failure = false; // taken by the tester when a step failed
};

struct TestResult
{
    std::string name;
    std::string file;
    int line = 0;
    bool passed = false;
    std::int64_t took = 0;
    std::string why; // it failed
    std::vector<StepResult> steps;
    std::vector<PictureResult> pictures;
    std::vector<Event> events;
    std::vector<std::string> missing; // console functions the app called and AnyPS5 does not have
    std::string last_output;          // the last lines the app printed; only when it failed
    std::string pc;                   // system, processor and graphics, as AnyPS5 saw them
    std::string folder;               // its logs, beside the report
};

struct RunOptions
{
    Home home;
    Package package;
    fs::path program;    // a PC build to use in place of the converted program, or empty
    fs::path report;     // where the results go
    bool accept = false; // pictures become the ones to compare with from now on
    fs::path runner;     // the program that runs helpers; empty: this one
    int loader_port = 0; // 0: the console's own
};

// folder is the test's own inside the report's folder.
TestResult run_test(const Test &test, const RunOptions &options, const std::string &folder,
                    bool show_live);

// Lets a person use the app, with sound and controller, on a console set up by the lines of
// setup before its first "start". Comes back once everything on it has ended.
bool open_app(const Test &setup, const RunOptions &options, const std::string &folder,
              std::string *error);

} // namespace tester
