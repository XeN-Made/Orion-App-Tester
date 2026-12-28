// ORION App Tester - Unpacking ZIP files.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "base/files.hpp"

#include <cstdint>
#include <fstream>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace tester
{

struct ZipEntry
{
    std::string name; // with "/" between folders, whatever the file has; a folder ends in one
    std::uint16_t method = 0;
    std::uint32_t crc = 0;
    std::uint64_t packed = 0;
    std::uint64_t size = 0;
    std::uint64_t header = 0; // where its own header is in the file
    bool secret = false;      // it needs a password
};

// A ZIP file on the drive or in memory. It is read piece by piece, so its size does not matter,
// and nothing in it is believed: whoever made it may be a stranger.
class Zip
{
  public:
    using Take = std::function<bool(const char *bytes, std::size_t size)>;

    bool open(const fs::path &file, std::string *error);
    bool open_bytes(std::string_view bytes, std::string *error); // they must stay where they are

    const std::vector<ZipEntry> &entries() const
    {
        return entries_;
    }
    // Hands over what is in an entry, in pieces. False when it is damaged or take says so.
    bool read(const ZipEntry &entry, const Take &take, std::string *error);
    // The same as one text, for small ones.
    bool read(const ZipEntry &entry, std::size_t most, std::string *out, std::string *error);

  private:
    bool list(std::string *error);
    bool bytes_at(std::uint64_t at, char *out, std::size_t size);

    std::ifstream file_;
    std::string_view memory_;
    std::uint64_t size_ = 0;
    std::vector<ZipEntry> entries_;
};

// Unpacks what is below a folder in the ZIP ("" for all of it, else "folder/"). A name that would
// land outside stops it before anything is written. progress goes from 0 to 1.
bool unpack_zip(Zip &zip, const std::string &below, const fs::path &folder,
                const std::function<void(double)> &progress, Copied *unpacked, std::string *error);
bool unpack_zip(std::string_view zip, const fs::path &folder, Copied *unpacked, std::string *error);

} // namespace tester
