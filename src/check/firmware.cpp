// ORION App Tester - Which firmware an app was made for, told from its files.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "check/firmware.hpp"

#include "base/files.hpp"
#include "base/json.hpp"
#include "base/text.hpp"
#include "elf/code.hpp"
#include "elf/elf.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

namespace tester
{
namespace
{

// Whether a number can be a firmware: each digit of 09.60 has four bits, and the rest is zero.
bool is_firmware(std::uint32_t number)
{
    if ((number & 0xFFFF) != 0)
        return false;
    for (int shift = 16; shift < 32; shift += 4)
        if (((number >> shift) & 15) > 9)
            return false;
    return number >= 0x01000000 && number < 0x30000000;
}

// The firmwares a helper compares its console's with.
std::vector<std::uint32_t> known_to(const elf::File &file)
{
    // The list is in one place. The same kind of number elsewhere means something else.
    constexpr std::size_t kApart = 1024;
    std::set<std::uint32_t> best;
    for (const elf::Segment &segment : file.segments)
    {
        if (segment.type != elf::kLoad || (segment.flags & elf::kExecute) == 0)
            continue;
        const std::string_view bytes =
            std::string_view(file.bytes).substr(segment.offset, segment.file_size);
        std::set<std::uint32_t> found;
        std::size_t last = 0;
        const auto *const code = reinterpret_cast<const std::uint8_t *>(bytes.data());
        for (std::size_t at = 0; at < bytes.size();)
        {
            const elf::Instruction one = elf::read_instruction(code + at, bytes.size() - at);
            if (one.length == 0)
            {
                ++at;
                continue;
            }
            const std::uint8_t *const op = code + at + one.opcode;
            const std::size_t rest = one.length - one.opcode;
            // cmp eax, number; and cmp with another register or a place in memory
            if ((op[0] == 0x3D && rest == 5) ||
                (op[0] == 0x81 && rest >= 6 && ((op[1] >> 3) & 7) == 7))
            {
                std::uint32_t number = 0;
                std::memcpy(&number, code + at + one.length - 4, sizeof(number));
                if (is_firmware(number))
                {
                    if (at - last > kApart)
                        found.clear();
                    last = at;
                    found.insert(number);
                    if (found.size() > best.size())
                        best = found;
                }
            }
            at += one.length;
        }
    }
    // A few such numbers can mean anything. The SDK's list has dozens.
    constexpr std::size_t kFewest = 12;
    if (best.size() < kFewest)
        return {};
    return {best.begin(), best.end()};
}

// What the app's program says about itself.
std::uint32_t sdk_of(const elf::File &file)
{
    constexpr std::uint32_t kAboutProcess = 0x61000001;
    for (const elf::Segment &segment : file.segments)
        if (segment.type == kAboutProcess && segment.file_size >= 0x18)
        {
            const char *const about = file.bytes.data() + segment.offset;
            std::uint32_t version = 0;
            std::memcpy(&version, about + 0x14, sizeof(version));
            if (std::memcmp(about + 8, "ORBI", 4) == 0 && is_firmware(version & 0xFFFF0000))
                return version & 0xFFFF0000;
        }
    return 0;
}

std::string all_of(const std::vector<std::uint32_t> &firmwares)
{
    std::string out;
    for (const std::uint32_t firmware : firmwares)
        out += (out.empty() ? "" : ", ") + show_firmware(firmware);
    return out;
}

std::string count_of(std::size_t count, const char *one, const char *more)
{
    return count == 1 ? one : format("%zu %s", count, more);
}

} // namespace

std::string show_firmware(std::uint32_t firmware)
{
    return format("%x.%02x", firmware >> 24, (firmware >> 16) & 0xFF);
}

std::uint32_t Firmware::lowest() const
{
    std::uint32_t out = std::max(sdk, required);
    for (const Helper &helper : helpers)
        out = std::max(out, helper.known.front());
    return out;
}

std::uint32_t Firmware::highest() const
{
    std::uint32_t out = 0;
    for (const Helper &helper : helpers)
        out = out == 0 ? helper.known.back() : std::min(out, helper.known.back());
    return out;
}

std::string Firmware::headline() const
{
    const std::uint32_t from = lowest();
    const std::uint32_t to = highest();
    if (from != 0 && to != 0 && from > to)
        return "Its parts were made for different firmwares";
    if (to != 0)
        return "Made for firmware " + show_firmware(from) + " to " + show_firmware(to);
    return from != 0 ? "Made for firmware " + show_firmware(from) + " and newer"
                     : "Its files do not say for which firmware it was made";
}

std::vector<std::string> Firmware::details() const
{
    std::vector<std::string> out;
    if (required != 0)
        out.push_back("Its param.json asks for " + show_firmware(required) + " or newer.");
    if (sdk != 0)
        out.push_back("The app was made with the SDK of " + show_firmware(sdk) +
                      ". A console with an older firmware usually refuses it, unless somebody has "
                      "changed it for that (backported it).");
    // Most apps have all their helpers from one SDK.
    std::map<std::vector<std::uint32_t>, std::vector<std::string>> lists;
    for (const Helper &helper : helpers)
        lists[helper.known].push_back(helper.name);
    for (const auto &[known, names] : lists)
    {
        std::string who;
        for (const std::string &name : names)
            who += (who.empty() ? "" : ", ") + name;
        out.push_back(
            count_of(names.size(), "One helper program starts", "helper programs start") +
            format(" only on the %zu firmwares that the payload SDK knew: ", known.size()) +
            all_of(known) + ". (" + who + ")");
    }
    if (!silent.empty())
    {
        std::string who;
        for (const std::string &name : silent)
            who += (who.empty() ? "" : ", ") + name;
        out.push_back("No list of firmwares was found in " + who + ", so nothing is known about " +
                      (silent.size() == 1 ? "it." : "them."));
    }
    out.push_back("This is what the files say. Whether everything in the app works on a firmware "
                  "only a console with it can show, and the jailbreak on it counts as well.");
    return out;
}

Firmware check_firmware(const fs::path &folder)
{
    Firmware out;
    std::string text;
    json::Value param;
    if (read_file(folder / "sce_sys" / "param.json", &text) && json::parse(text, &param))
    {
        const std::string wanted = param["requiredSystemSoftwareVersion"].string_or("");
        const auto high = static_cast<std::uint32_t>(
            std::strtoull(wanted.c_str(), nullptr, 16) >> 32 & 0xFFFF0000);
        out.required = is_firmware(high) ? high : 0;
    }
    std::string bytes;
    std::string plain;
    std::string error;
    elf::File app;
    if (read_file(folder / "eboot.bin", &bytes) &&
        (elf::is_elf(bytes) || elf::unwrap_self(bytes, &plain, &error)) &&
        app.parse(plain.empty() ? std::move(bytes) : std::move(plain), &error))
        out.sdk = sdk_of(app);
    std::error_code code;
    for (fs::recursive_directory_iterator it(folder, code), end; !code && it != end;
         it.increment(code))
    {
        std::error_code ignored;
        elf::File helper;
        if (it->is_symlink(ignored) || !it->is_regular_file(ignored) ||
            lower(text_of(it->path().extension())) != ".elf" || !read_file(it->path(), &bytes) ||
            !helper.parse(std::move(bytes), &error))
            continue;
        const std::string name =
            replace_all(text_of(it->path().lexically_relative(folder)), "\\", "/");
        if (std::vector<std::uint32_t> known = known_to(helper); known.empty())
            out.silent.push_back(name);
        else
            out.helpers.push_back({name, std::move(known)});
    }
    std::sort(out.silent.begin(), out.silent.end());
    std::sort(out.helpers.begin(), out.helpers.end(),
              [](const Firmware::Helper &a, const Firmware::Helper &b) { return a.name < b.name; });
    out.looked = true;
    return out;
}

} // namespace tester
