// ORION App Tester - Test files: what a test sets up, does and expects.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// One step a line, in words; docs/TESTS.md is the reference. A file is read whole before
// anything runs, and every mistake in it is told with its line.

#pragma once

#include "anyps5/app_session.hpp"
#include "base/files.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tester
{

enum class Act : unsigned char
{
    copy,
    write,
    size,
    remove,
    drive,
    unplug,
    game,
    send,
    listen,
    serve,
    start,
    wait,
    press, // also "hold" and "stick"
    picture,
    close_game,
    close_app,
    rest,
    expect,
};

enum class Thing : unsigned char // what an "expect" is about
{
    none,
    file,
    helper,
    helper_ends,
    message,
    game,
    app,
    closed,
    log,
    request,
    speed,
};

enum class Match : unsigned char // how a file must be
{
    there,
    contains,
    is,
    fewer_lines,
    smaller,
    larger,
};

struct Step
{
    Act act = Act::wait;
    int line = 0;
    std::string source; // as it was written

    Thing thing = Thing::none;
    Match match = Match::there;
    bool no = false;             // "expect no ..."
    bool once = false;           // "expect request ... once"
    std::string path;            // on the console, "/data/..."; or a web address, "/games?page=1"
    fs::path pc;                 // on this PC
    std::string text;            // contents, a name, a title ID
    std::string with;            // the argument a game is started with
    std::vector<Hold> holds;     // one after the other, each for this time:
    std::int64_t time = 0;       // how long, in milliseconds; until a web answer
    std::int64_t within = 0;     // how long it may take until it is so
    double number = 0.0;         // frames per second, percent, lines, an exit code, a port
    int status = 200;            // of a web answer
    std::uint64_t size = 0;      // of a drive or a file
    std::uint64_t available = 0; // of a drive
};

struct Test
{
    std::string name;
    fs::path file;
    int line = 0;
    std::vector<Step> steps;

    // What the test console is like.
    bool loader = true;
    bool open_network = false;
    std::uint32_t firmware = 0x10010000;
    std::vector<std::pair<std::string, std::string>> variables; // for AnyPS5
    bool alone = false; // no other test may run at the same time
};

// What ${names} stand for. A file can say it too ("define"); these come first.
using Defines = std::map<std::string, std::string>;

// Adds the file's tests. False with every mistake in errors ("file:line: what is wrong").
// used: which of the defines stand in the file, added to what is there.
bool read_tests(const fs::path &file, const Defines &defines, std::vector<Test> *tests,
                std::vector<std::string> *errors, std::set<std::string> *used = nullptr);
// The same from text; file is only for messages and for the paths in it.
bool parse_tests(const std::string &text, const fs::path &file, const Defines &defines,
                 std::vector<Test> *tests, std::vector<std::string> *errors,
                 std::set<std::string> *used = nullptr);

} // namespace tester
