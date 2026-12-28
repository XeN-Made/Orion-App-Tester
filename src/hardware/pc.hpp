// ORION App Tester - What this PC can do, next to a PS5.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A PC cannot be made into a PS5: the app is a PC program here, and its graphics go through the
// PC's own driver. What can be done is to know how fast this PC is beside one, to slow it down
// where it is faster (meter.hpp), and to say what the rest probably means.

#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace tester
{

// The consoles there are. The first is the one that PCs are measured by; the others say how much
// faster than it they are. The clocks, the graphics and the 16 GB are what Sony published; the
// memory for a game and the Pro's processor clock are what Digital Foundry reported.
struct Ps5Model
{
    const char *id;           // on the command line and in files
    const char *name;         // as in "on a PS5 Pro"
    const char *about;        // which models these are, and what is different
    double gigahertz;         // of its eight Zen 2 cores
    double graphics;          // next to the first PS5's
    std::uint64_t app_memory; // what a game gets
};

inline constexpr std::array<Ps5Model, 3> kConsoles = {{
    {"ps5", "PS5", "The first PS5, with or without a disc drive", 3.5, 1.0, 12'500'000'000},
    {"ps5-slim", "PS5 Slim", "Smaller, and as fast as the first PS5", 3.5, 1.0, 12'500'000'000},
    {"ps5-pro", "PS5 Pro",
     "Graphics about 1.45 times as fast, a slightly faster processor, more memory for games", 3.85,
     1.45, 13'700'000'000},
}};
constexpr int kConsoleCores = 8;

// By its ID; null for one there is not, and for "pc".
const Ps5Model *console_called(std::string_view id);
// "pc", "ps5", "ps5-slim" or "ps5-pro".
bool is_hardware(std::string_view id);
constexpr const char *kHardwareNames = "pc, ps5, ps5-slim or ps5-pro";

struct Pc
{
    std::string system; // "Windows 11", "Linux"
    std::string cpu;
    int cores = 0;
    int threads = 0;
    double gigahertz = 0.0; // as measured with eight threads at work
    double per_clock = 1.0; // work done in a clock, next to the PS5's Zen 2
    bool cpu_known = false; // per_clock is of this kind of processor, not a guess
    std::string gpu;        // the fastest one; empty when the system does not say
    double gpu_speed = 0.0; // next to a PS5's; 0: not known
    bool gpu_set = false;   // somebody has said so
    std::uint64_t memory = 0;

    // One core next to one of the PS5's: 2 is twice as fast.
    double core_speed() const
    {
        return gigahertz * per_clock / kConsoles[0].gigahertz;
    }
};

// Looks at this PC and measures its clock, which takes a tenth of a second.
Pc look_at_pc();
// The clock of the core this runs on, in GHz, measured for so many seconds.
double clock_now(double seconds);

// What a kind of processor does in one clock next to Zen 2; 0 for one that is not in the list.
// vendor as the processor gives it: "AuthenticAMD", "GenuineIntel".
double work_per_clock(std::string_view vendor, int family, int model);
// How fast a graphics card is next to the PS5's, by its name; 0 for one that is not in the list.
double graphics_speed(std::string_view name);

// The logical processors of this PC's first cores (its fastest, where there are two kinds), a
// bit for each. 0 when it has no more cores than that anyway.
std::uint64_t only_cores(int cores);

} // namespace tester
