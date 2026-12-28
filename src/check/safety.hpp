// ORION App Tester - What an app could do to a console, told without running it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// For apps from people one does not know. Every program in the app's folder is read, whatever its
// file is called, and those inside other programs too. The payload SDK links functions such as
// reboot() into every helper, used or not, so a name in a program means nothing: the calls are
// followed from main() on, and only what they lead to counts.
//
// It finds what is there to be seen. Somebody who means harm can hide it, so "nothing was found"
// is no proof, and the texts say so.

#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace tester
{

enum class Risk : unsigned char
{
    none,
    note,    // worth knowing
    careful, // usual for some helpers, and enough to crash a console when it goes wrong
    danger,  // can leave a console broken
};

struct SafetyFinding
{
    Risk risk = Risk::note;
    std::string title;
    std::string detail;
    std::vector<std::string> where; // the files, as paths in the app's folder
};

struct Safety
{
    bool looked = false;
    std::vector<SafetyFinding> findings; // the worst first
    int programs = 0;                    // how many were read

    Risk risk() const;
    std::string headline() const;
    std::string advice() const;
};

const char *name_of(Risk risk);

Safety check_safety(const std::filesystem::path &folder);

// What such a look cannot find, for whoever reads the result.
const char *safety_limits();

} // namespace tester
