// ORION App Tester - What the tester remembers: its settings, and the apps it knows.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "anyps5/home.hpp"
#include "base/json.hpp"
#include "hardware/meter.hpp"

#include <string>
#include <vector>

namespace tester
{

struct KnownApp
{
    fs::path folder;
    fs::path tests; // a file or a folder; empty: the tester's own folder for this app
};

// Kept as settings.json in the tester's folder. The command line goes before them.
struct Settings
{
    std::string hardware = "pc"; // or the ID of a console
    int at_once = 1;
    fs::path engine;             // an AnyPS5 build of one's own, or empty
    double core_speed = 0.0;     // one core of this PC next to a PS5's; 0: find out
    double graphics_speed = 0.0; // the same for the graphics card
    int keep_reports = 30;       // of the web page's and the agents' runs
    std::vector<KnownApp> apps;

    std::string text() const; // as JSON
    // Takes what is there and leaves the rest. False when a value cannot be.
    bool take(const json::Value &values, std::string *error);
};

constexpr int kMostAtOnce = 16;

// A file that is not there is fine.
bool load_settings(const Home &home, Settings *settings, std::string *error);
bool save_settings(const Home &home, const Settings &settings, std::string *error);

// This PC, with what the settings say about it.
Hardware hardware_for(const Settings &settings, const std::string &hardware);

} // namespace tester
