// ORION App Tester - Measures what a running app needs, and slows it to a PS5's speed.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "hardware/pc.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tester
{

// What the app is given.
struct Hardware
{
    const Ps5Model *console = nullptr; // eight cores, as fast as its; null: all this PC has
    Pc pc;

    const char *id() const
    {
        return console != nullptr ? console->id : "pc";
    }
    // This PC next to that console: 2 is twice as fast. Of the graphics 0 is "not known".
    double core_speed() const
    {
        return console != nullptr ? pc.core_speed() * kConsoles[0].gigahertz / console->gigahertz
                                  : 1.0;
    }
    double graphics_speed() const
    {
        return console != nullptr ? pc.gpu_speed / console->graphics : pc.gpu_speed;
    }
};

struct Measured
{
    // Pictures, from the first one on.
    double seconds = 0.0;
    double frames = 0.0;
    double slowest = 0.0; // frames per second in the slowest second; 0: not known
    // The app's processor time, as a part of the time it was allowed to run.
    double busiest = 0.0;     // its busiest thread: 1 keeps a core busy all the time
    double cores = 0.0;       // all of them together
    double graphics = -1.0;   // how busy the graphics card was with it, up to 1; -1: not known
    std::uint64_t memory = 0; // the most at any time, without the graphics card's
    std::uint64_t graphics_memory = 0;
    double ran = 1.0; // the part of the time the app was not held

    double speed() const
    {
        return seconds > 0.0 ? frames / seconds : 0.0;
    }
    bool any() const
    {
        return seconds > 0.0;
    }
};

// One app after the other, each from its start to its end.
class Meter
{
  public:
    explicit Meter(const Hardware &hardware);
    ~Meter();
    Meter(const Meter &) = delete;
    Meter &operator=(const Meter &) = delete;

    void begin(unsigned long process); // it has just started
    void drawing();                    // from here on it counts
    void end();                        // before anybody waits for its end or ends it
    // Everything but the pictures, of all runs so far.
    Measured result() const;

  private:
    class Watch;
    Hardware hardware_;
    std::unique_ptr<Watch> watch_;
    // Sums over the runs that have ended, in seconds.
    struct Sums
    {
        double time = 0.0;
        double held = 0.0;
        double busiest = 0.0;
        double all = 0.0;
        double graphics = 0.0;
        double graphics_time = 0.0;
        std::uint64_t memory = 0;
        std::uint64_t graphics_memory = 0;
    };
    Sums sums_;
};

// How long to hold an app that has just run for so many seconds, on a PC whose cores are that
// much faster than a PS5's.
double hold_for(double ran, double core_speed);

// The time the graphics card has worked for a process, in seconds, from the texts Linux has of
// its open files (/proc/<id>/fdinfo). Negative when none is of a graphics card.
double graphics_seconds(const std::vector<std::string> &descriptions);

struct Judgement
{
    enum class Kind : unsigned char
    {
        good,
        close,
        bad,
        unknown,
    };
    Kind kind = Kind::unknown;
    std::string text;               // in a sentence
    std::vector<std::string> notes; // what to know about it
};

// What the figures say about the app on a real PS5.
Judgement judge(const Measured &measured, const Hardware &hardware);
const char *name_of(Judgement::Kind kind);

} // namespace tester
