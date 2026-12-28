// ORION App Tester - The system's own window for choosing a folder or a file.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

namespace tester
{

// Explorer's on Windows; zenity's or kdialog's on Linux, where one is installed. A web page cannot
// open one that tells it where the folder is, so the tester does, on the PC it runs on.
bool can_pick();

// Waits until somebody has chosen. path stays empty when they changed their mind; false when no
// window could be opened. what is "folder" or "zip"; from is where it begins, or empty.
bool pick(const std::string &what, const std::string &title, const std::string &from,
          std::string *path, std::string *error);

} // namespace tester
