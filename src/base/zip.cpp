// PS5 App Tester - Unpacking a ZIP file.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/zip.hpp"

#include "base/stb.hpp"
#include "base/text.hpp"

#include <cstdint>
#include <cstring>
#include <vector>

namespace tester
{
namespace
{

struct Entry
{
    std::string name;
    std::uint16_t method = 0;
    std::uint32_t packed = 0;
    std::uint32_t size = 0;
    std::uint64_t data = 0; // where its bytes start
};

template <typename T> T value_at(std::string_view bytes, std::uint64_t offset)
{
    T value{};
    if (offset <= bytes.size() && bytes.size() - offset >= sizeof(T))
        std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return value;
}

bool safe_name(const std::string &name)
{
    if (name.empty() || name.front() == '/' || contains(name, "\\") || contains(name, ":"))
        return false;
    for (const std::string &part : split(name, '/'))
        if (part == "..")
            return false;
    return true;
}

} // namespace

bool unpack_zip(std::string_view zip, const fs::path &folder, Copied *unpacked, std::string *error)
{
    const auto fail = [&](std::string why)
    {
        *error = std::move(why);
        return false;
    };
    // The list of contents is found from the end, after which only a comment may follow.
    const std::size_t end = zip.rfind("PK\x05\x06");
    if (end == std::string_view::npos)
        return fail("this is not a ZIP file, or it is cut short");
    const auto count = value_at<std::uint16_t>(zip, end + 10);
    std::uint64_t at = value_at<std::uint32_t>(zip, end + 16);
    std::vector<Entry> entries;
    for (std::uint16_t i = 0; i < count; ++i)
    {
        if (value_at<std::uint32_t>(zip, at) != 0x02014b50)
            return fail("the ZIP file's list of contents is damaged");
        Entry entry;
        entry.method = value_at<std::uint16_t>(zip, at + 10);
        entry.packed = value_at<std::uint32_t>(zip, at + 20);
        entry.size = value_at<std::uint32_t>(zip, at + 24);
        const auto name_size = value_at<std::uint16_t>(zip, at + 28);
        const std::uint64_t header = value_at<std::uint32_t>(zip, at + 42);
        if (at + 46 + name_size > zip.size())
            return fail("the ZIP file's list of contents is damaged");
        entry.name = std::string(zip.substr(at + 46, name_size));
        if (!safe_name(entry.name))
            return fail("the ZIP file holds a name that leads out of its folder: " + entry.name);
        entry.data = header + 30 + value_at<std::uint16_t>(zip, header + 26) +
                     value_at<std::uint16_t>(zip, header + 28);
        if (entry.data > zip.size() || entry.packed > zip.size() - entry.data)
            return fail("the ZIP file is cut short at " + entry.name);
        at += 46u + name_size + value_at<std::uint16_t>(zip, at + 30) +
              value_at<std::uint16_t>(zip, at + 32);
        entries.push_back(std::move(entry));
    }
    for (const Entry &entry : entries)
    {
        const fs::path target = folder / path_of(entry.name);
        if (entry.name.back() == '/')
        {
            std::error_code code;
            fs::create_directories(target, code);
            continue;
        }
        const std::string_view packed = zip.substr(entry.data, entry.packed);
        std::string bytes;
        if (entry.method == 0)
            bytes = std::string(packed);
        else if (entry.method == 8)
        {
            bytes.resize(entry.size);
            if (entry.size != 0 &&
                stbi_zlib_decode_noheader_buffer(bytes.data(), static_cast<int>(bytes.size()),
                                                 packed.data(), static_cast<int>(packed.size())) !=
                    static_cast<int>(bytes.size()))
                return fail("cannot unpack " + entry.name);
        }
        else
            return fail(entry.name + " is packed in a way this program does not know");
        if (!write_file(target, bytes, error))
            return false;
        if (unpacked != nullptr)
        {
            ++unpacked->files;
            unpacked->bytes += bytes.size();
        }
    }
    return true;
}

} // namespace tester
