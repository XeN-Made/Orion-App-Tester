// ORION App Tester - What happened during a test, in order, with the time of each thing.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace tester
{

enum class Kind : unsigned char
{
    test,    // a step of the test
    app,     // the app under test
    helper,  // a helper program (payload)
    title,   // another title: a stand-in game
    web,     // a request to a web server of the test
    notice,  // a notification on the console's screen
    warning, // works here, but would not on a console, or is likely a mistake
    crash,   // a program ended by a fault of its own; fails the test
};

const char *name_of(Kind kind);

struct Event
{
    std::int64_t at = 0; // milliseconds since the test began
    Kind kind = Kind::test;
    std::string text;
};

// Written to from every thread of the tester.
class Timeline
{
  public:
    void restart();
    std::int64_t now() const; // milliseconds since the test began
    void add(Kind kind, std::string text);
    std::vector<Event> events() const;
    // How many there are, and those from the index first on.
    std::size_t size() const;
    // Also prints each one as it happens.
    void show_live(bool live);

  private:
    mutable std::mutex mutex_;
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
    std::vector<Event> events_;
    bool live_ = false;
};

} // namespace tester
