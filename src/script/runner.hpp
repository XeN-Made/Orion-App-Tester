// ORION App Tester - Runs a test: its own console, its steps, and what came of it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "anyps5/app_files.hpp"
#include "base/net.hpp"
#include "base/timeline.hpp"
#include "hardware/meter.hpp"
#include "script/script.hpp"

#include <cstdint>
#include <memory>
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
    Measured measured;                // how fast it was, and what it needed for that
    Judgement judgement;              // what that means for a PS5
};

// The address on this PC of one of the test consoles that run at once. They count from 1.
constexpr std::uint32_t address_of(int console)
{
    return kThisPc + static_cast<std::uint32_t>(console - 1);
}

struct RunOptions
{
    Home home;
    Package package;
    fs::path program;    // a PC build to use in place of the converted program, or empty
    fs::path report;     // where the results go
    bool accept = false; // pictures become the ones to compare with from now on
    fs::path runner;     // the program that runs helpers; empty: this one
    int loader_port = 0; // 0: the console's own
    Hardware hardware;   // what of this PC the app gets
    int console = 1;     // the test console to use; no two tests can use one at the same time
};

// folder is the test's own inside the report's folder.
TestResult run_test(const Test &test, const RunOptions &options, const std::string &folder,
                    bool show_live);

// Lets a person use the app, with sound and controller, on a console set up by the lines of
// setup before its first "start". Comes back once everything on it has ended.
bool open_app(const Test &setup, const RunOptions &options, const std::string &folder,
              std::string *error);

// A test that is told one step after the other, by somebody who looks at what came of each.
class LiveTest
{
  public:
    // setup: what the console is like, and steps to begin with, or none.
    LiveTest(Test setup, RunOptions options, std::string folder);
    ~LiveTest();
    LiveTest(const LiveTest &) = delete;
    LiveTest &operator=(const LiveTest &) = delete;

    bool begin(std::string *error); // makes the console
    // A step that fails ends nothing here.
    StepResult take(const Step &step);
    std::vector<Event> new_events(); // since the last call
    std::string last_output(std::size_t lines) const;
    Measured measured();
    bool app_runs();
    // Pictures so far; their files lie beside the report.
    const std::vector<PictureResult> &pictures() const;
    void end();

  private:
    class State;
    std::unique_ptr<State> state_;
};

} // namespace tester
