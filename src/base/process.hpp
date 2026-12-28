// ORION App Tester - Starting other programs, and ending them.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "base/files.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tester
{

struct ProcessOptions
{
    fs::path program;
    std::vector<std::string> arguments;
    fs::path folder; // where it starts; empty: where we are
    std::vector<std::pair<std::string, std::string>> environment; // on top of ours
    fs::path output;              // what it prints is added to this file...
    bool pipe = false;            // ...or read with Process::read
    bool input = false;           // it reads what Process::write gives it; otherwise nothing
    std::uint64_t processors = 0; // the only ones it may use, a bit for each; 0: all
};

// A program we started. Whatever is still running ends with us, also when we
// are ended the hard way: nothing of a test stays behind on the PC.
class Process
{
  public:
    Process() = default;
    ~Process();
    Process(const Process &) = delete;
    Process &operator=(const Process &) = delete;

    bool start(const ProcessOptions &options, std::string *error);
    bool started() const
    {
        return started_;
    }
    bool running();
    // True once it has ended; false when milliseconds have passed (0: just look).
    bool wait(std::int64_t milliseconds);
    int exit_code() const // once ended
    {
        return exit_code_;
    }
    // Asks its windows to close, as the X in the corner does. False without a window.
    bool close_windows();
    void kill();
    unsigned long id() const
    {
        return id_;
    }
    // Bytes it printed, waiting for some; 0 once it has closed its output.
    std::size_t read(char *buffer, std::size_t size);
    // False when it does not read any more.
    bool write(std::string_view text);
    // No more to read for it. Many programs end then.
    void close_input();

  private:
    void release();

    bool started_ = false;
    bool ended_ = false;
    int exit_code_ = 0;
    unsigned long id_ = 0;
#ifdef _WIN32
    void *process_ = nullptr;
    void *output_ = nullptr;
    void *input_ = nullptr;
#else
    int output_ = -1;
    int input_ = -1;
#endif
};

// Runs a program to its end and gives what it printed. False when it could not
// start or did not end in time (it is ended then).
bool run_program(const ProcessOptions &options, std::int64_t milliseconds, std::string *printed,
                 int *exit_code, std::string *error);

// This program's own file, and a program found on the PATH (empty when it is not there).
fs::path own_program();
fs::path find_program(const std::string &name);

} // namespace tester
