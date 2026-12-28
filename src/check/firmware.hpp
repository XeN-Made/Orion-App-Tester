// ORION App Tester - Which firmware an app was made for, told from its files.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The app says which SDK it was made with, and a console refuses one that is newer than its
// firmware. A helper made with the payload SDK has the firmwares it knows in its start-up code, one
// by one, and ends at once on any other. Both are in the files; whether the rest of the app gets
// along with a firmware is not.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace tester
{

struct Firmware
{
    struct Helper
    {
        std::string name;                 // its path in the app's folder
        std::vector<std::uint32_t> known; // 0x09600000 is 9.60; lowest first
    };

    bool looked = false;
    std::uint32_t sdk = 0;      // 0: the files do not say
    std::uint32_t required = 0; // what param.json asks for
    std::vector<Helper> helpers;
    std::vector<std::string> silent; // helpers in which no such list was found

    std::uint32_t lowest() const; // 0: not known, as for highest
    std::uint32_t highest() const;
    std::string headline() const;
    std::vector<std::string> details() const;
};

std::string show_firmware(std::uint32_t firmware); // "9.60"

Firmware check_firmware(const std::filesystem::path &folder);

} // namespace tester
