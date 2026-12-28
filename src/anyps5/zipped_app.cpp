// ORION App Tester - Apps as most people get them: in a ZIP file.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "anyps5/zipped_app.hpp"

#include "base/json.hpp"
#include "base/progress.hpp"
#include "base/text.hpp"
#include "base/zip.hpp"

#include <algorithm>
#include <set>

namespace tester
{
namespace
{

fs::path unpacked_apps(const Home &home)
{
    return home.root / "unpacked";
}

// Opens the ZIP and finds the app in it, which may be some folders down.
bool find_app(const fs::path &file, Zip *zip, std::string *below, std::string *title_id,
              std::string *error)
{
    const auto fail = [&](const std::string &why)
    {
        *error = text_of(file.filename()) + ": " + why;
        return false;
    };
    std::string why;
    if (!zip->open(file, &why))
        return fail(why);
    std::set<std::string> names;
    for (const ZipEntry &entry : zip->entries())
        names.insert(entry.name);
    constexpr std::string_view kProgram = "eboot.bin";
    constexpr const char *kParam = "sce_sys/param.json";
    std::vector<std::string> found;
    for (const std::string &name : names)
        if (name.ends_with(kProgram))
            if (const std::string folder = name.substr(0, name.size() - kProgram.size());
                (folder.empty() || folder.ends_with('/')) && names.contains(folder + kParam))
                found.push_back(folder);
    if (found.empty())
        return fail("there is no PS5 app in it, that is, a folder with eboot.bin and "
                    "sce_sys/param.json");
    if (found.size() > 1)
        return fail("there is more than one app in it; unpack it and add the folder of one");
    *below = found.front();
    for (const ZipEntry &entry : zip->entries())
        if (entry.secret && entry.name.starts_with(*below))
            return fail("it has a password; unpack it yourself and add the folder");
    const auto param =
        std::find_if(zip->entries().begin(), zip->entries().end(),
                     [&](const ZipEntry &entry) { return entry.name == *below + kParam; });
    std::string text;
    json::Value value;
    if (!zip->read(*param, 1u << 20, &text, &why) || !json::parse(text, &value, &why))
        return fail(why);
    *title_id = value["titleId"].string_or("");
    // It becomes a folder's name, so nothing else will do.
    if (title_id->size() != 9 ||
        !std::all_of(title_id->begin(), title_id->end(),
                     [](char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }))
        return fail("its param.json has no usable titleId");
    return true;
}

// Beside the folder: which file it came from, so that it is not unpacked again each time.
fs::path note_of(const fs::path &folder)
{
    return folder.parent_path() / path_of(text_of(folder.filename()) + ".txt");
}

std::string note_for(const fs::path &file)
{
    std::error_code code;
    const auto size = static_cast<unsigned long long>(fs::file_size(file, code));
    const auto when =
        static_cast<long long>(fs::last_write_time(file, code).time_since_epoch().count());
    return text_of(fs::absolute(file, code)) + format("\n%llu\n%lld\n", size, when);
}

} // namespace

bool is_zip(const fs::path &file)
{
    return lower(text_of(file.extension())) == ".zip";
}

bool forget_unpacked(const Home &home, const fs::path &folder, std::string *error)
{
    if (folder.lexically_normal().parent_path() != unpacked_apps(home).lexically_normal())
        return true;
    return remove_tree(note_of(folder), error) && remove_tree(folder, error);
}

bool place_for_zip(const Home &home, const fs::path &file, fs::path *folder, std::string *error)
{
    Zip zip;
    std::string below;
    std::string title_id;
    if (!find_app(file, &zip, &below, &title_id, error))
        return false;
    *folder = unpacked_apps(home) / title_id;
    return true;
}

bool unpack_app(const Home &home, const fs::path &file, const Say &say, fs::path *folder,
                std::string *error)
{
    Zip zip;
    std::string below;
    std::string title_id;
    if (!find_app(file, &zip, &below, &title_id, error))
        return false;
    *folder = unpacked_apps(home) / title_id;
    const std::string note = note_for(file);
    std::string before;
    Package package;
    if (std::string ignored; read_file(note_of(*folder), &before) && before == note &&
                             read_package(*folder, &package, &ignored))
        return true;
    HomeLock lock; // nobody may be running what is replaced here
    if (!lock.take(home, error))
        return false;
    std::uint64_t size = 0;
    for (const ZipEntry &entry : zip.entries())
        if (entry.name.starts_with(below))
            size += std::min(entry.size, ~std::uint64_t{0} - size);
    std::error_code code;
    if (const fs::space_info space = fs::space(home.root, code); !code && size > space.available)
    {
        *error = "it needs " + show_size(size) + " and the drive has " +
                 show_size(space.available) + " free";
        return false;
    }
    // Beside it first: a ZIP that turns out to be damaged takes nothing away.
    const fs::path fresh = unpacked_apps(home) / (title_id + ".new");
    Progress progress("Unpacking " + text_of(file.filename()), say);
    if (!remove_tree(fresh, error) ||
        !unpack_zip(
            zip, below, fresh, [&](double part) { progress.at(part); }, nullptr, error) ||
        !read_package(fresh, &package, error))
    {
        std::string ignored;
        remove_tree(fresh, &ignored);
        return false;
    }
    if (!remove_tree(note_of(*folder), error) || !remove_tree(*folder, error))
        return false;
    fs::rename(fresh, *folder, code);
    if (code)
    {
        *error = "cannot make " + text_of(*folder) + ": " + code.message();
        return false;
    }
    if (!write_file(note_of(*folder), note, error))
        return false;
    say(package.name + " is unpacked (" + show_size(size) + ")");
    return true;
}

} // namespace tester
