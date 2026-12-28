// ORION App Tester - Apps as most people get them: in a ZIP file.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "anyps5/app_files.hpp"
#include "anyps5/home.hpp"

#include <string>

namespace tester
{

bool is_zip(const fs::path &file); // by its name

// Where the app in a ZIP file goes: a folder of the tester's own, named after its title ID. Only
// looks into the ZIP, so it says quickly what is wrong with it: a password, or no app inside.
bool place_for_zip(const Home &home, const fs::path &file, fs::path *folder, std::string *error);

// Unpacks it there, in place of what an earlier ZIP of the app left. Does nothing when this very
// file has been unpacked already.
bool unpack_app(const Home &home, const fs::path &file, const Say &say, fs::path *folder,
                std::string *error);

// Removes the folder if it is one of those, and leaves any other alone.
bool forget_unpacked(const Home &home, const fs::path &folder, std::string *error);

} // namespace tester
