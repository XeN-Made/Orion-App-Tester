// ORION App Tester - Several tests at once: which test console takes which test, and when.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "script/script.hpp"

#include <cstddef>
#include <functional>
#include <vector>

namespace tester
{

// Where a test can run while others do.
enum class Place : unsigned char
{
    anywhere,
    first, // only on the first test console, whose address is written in it
    alone, // with nothing beside it
};

// The place for a test that was read for another test console than the first: a 127.0.0.1 in it
// is then one that somebody wrote by hand.
Place place_of(const Test &test);

// Does work(test, console) for every test, on as many test consoles at once as there are; they
// count from 1. Tests begin in their order, but for those that run alone: these come last. When
// work says false, no other test begins. Comes back when all that began have ended.
void spread(const std::vector<Place> &tests, int consoles,
            const std::function<bool(std::size_t test, int console)> &work);

} // namespace tester
