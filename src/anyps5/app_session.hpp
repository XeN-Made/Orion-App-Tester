// ORION App Tester - The app under test while it runs: buttons, pictures, speed.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Everything goes through files AnyPS5 offers for this: a file of button presses, a record of
// what the app has read from the controller, a file that asks for a picture, and a log with a
// line for every 30 frames shown.

#pragma once

#include "anyps5/app_files.hpp"
#include "base/process.hpp"
#include "base/timeline.hpp"
#include "hardware/meter.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tester
{

constexpr int kCentred = 128;

// What is held on the controller. A stick goes from 0 (left, up) to 255 (right, down).
struct Hold
{
    unsigned buttons = 0;
    std::array<int, 4> sticks = {kCentred, kCentred, kCentred,
                                 kCentred}; // left x and y, right x and y
};

// The bit of a controller button in AnyPS5's press file, or 0 for a name it does not have.
unsigned button_mask(std::string_view name);
// "cross, circle, square, ..." for messages.
std::string button_names();

class AppSession
{
  public:
    struct Options
    {
        std::vector<std::pair<std::string, std::string>> environment;
        // A person is at the controls: sound on, keyboard and controller connected.
        bool by_hand = false;
        Hardware hardware; // what of this PC it gets
    };

    // logs is where each run's output goes.
    AppSession(const AppFolders &folders, Timeline &timeline, fs::path logs, Options options);

    // Starts the app, also again once it has ended.
    bool start(std::string *error);
    bool running();
    int starts() const; // how often it was started
    // The end of the last run: its exit code, and whether that was its own doing.
    int exit_code() const;
    bool ended_badly();
    // Ends it at once, as the console's menu does.
    void close();
    // The last lines of what it printed, for a report.
    std::string last_output(std::size_t lines) const;
    // The output of every run so far.
    std::string all_output() const;

    bool drawing(); // it has shown a frame since it started
    // Milliseconds from its start to the first frame, once there was one.
    std::int64_t first_frame_after();
    // Frames per second over the last milliseconds of the run; negative when it showed too few.
    double speed(std::int64_t milliseconds);
    // What all runs so far needed.
    Measured measured();

    // Holds buttons and sticks for some milliseconds, at most 5000. Comes back once the app
    // has seen them held and let go again: a press cannot get lost, only fail.
    bool press(const Hold &hold, std::int64_t milliseconds, std::string *error);
    // Takes a picture of the next frame, waiting for one at most so many milliseconds.
    bool take_picture(const fs::path &to, std::string *error, std::int64_t within = 15000);

  private:
    struct Shown // a line of AnyPS5's log of frames
    {
        std::int64_t time = 0; // nanoseconds, on a clock of its own
        std::int64_t frame = 0;
    };

    void add_pictures(Measured *sum) const;
    bool wait_until(std::int64_t milliseconds, const std::function<bool()> &so);
    std::vector<Hold> readings() const;
    void read_frames();
    void note_end();
    bool send(const Hold &hold, std::int64_t milliseconds, std::string *error);
    fs::path log(int run) const;

    AppFolders folders_;
    Timeline &timeline_;
    fs::path logs_;
    Options options_;

    // Started and ended by the test and by helpers, which are threads of their own.
    mutable std::recursive_mutex mutex_;
    Process process_;
    int starts_ = 0;
    bool closed_by_us_ = false;
    bool end_noted_ = true;
    bool bad_ = false;
    long long command_ = 0;         // the number of the last button command
    std::uint64_t frames_read_ = 0; // of the log of frames, in bytes
    std::int64_t started_at_ = 0;
    std::int64_t first_frame_ = -1;
    std::vector<Shown> shown_;
    Meter meter_;
    Measured pictures_; // of the runs that have ended
};

} // namespace tester
