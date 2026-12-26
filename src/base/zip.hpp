// PS5 App Tester - Unpacking a ZIP file.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "base/files.hpp"

#include <string>
#include <string_view>

namespace tester
{

// Unpacks a whole ZIP into a folder. A name that would land outside the folder
// stops it before anything is written.
bool unpack_zip(std::string_view zip, const fs::path &folder, Copied *unpacked, std::string *error);

} // namespace tester
