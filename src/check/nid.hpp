// ORION App Tester - The console's names for functions.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>
#include <string_view>

namespace tester
{

// A console program does not ask for "malloc" but for "gQX+4GDQjpM": eleven letters made
// from a hash of the name. It only goes one way, so a name is found by trying it.
std::string nid_of(std::string_view function);

} // namespace tester
