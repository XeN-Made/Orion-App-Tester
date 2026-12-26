// PS5 App Tester - The app under test: its package, its PC version, its console folder.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "anyps5/app_files.hpp"

#include "base/json.hpp"
#include "base/process.hpp"
#include "base/sha256.hpp"
#include "base/text.hpp"
#include "elf/elf.hpp"

#include <algorithm>
#include <vector>

namespace tester
{
namespace
{

// Raised when the way a program is converted changes, so that old ones are made again.
constexpr const char *kRecipe = "1";
constexpr const char *kKey = "converted-from.txt";
constexpr const char *kConsoleMark = "ps5test-console.txt";
constexpr const char *kModuleFolders[] = {"sce_module", "sce_modules", "prx"};
constexpr const char *kDriveSlots[] = {"/mnt/usb0", "/mnt/usb1", "/mnt/usb2", "/mnt/usb3",
                                       "/mnt/usb4", "/mnt/usb5", "/mnt/usb6", "/mnt/usb7",
                                       "/mnt/ext0", "/mnt/ext1"};

std::vector<fs::path> modules_in(const fs::path &folder)
{
    std::vector<fs::path> found;
    std::error_code code;
    for (const char *name : kModuleFolders)
        for (const fs::directory_entry &entry : fs::directory_iterator(folder / name, code))
            if (entry.is_regular_file(code))
                found.push_back(entry.path());
    std::sort(found.begin(), found.end());
    return found;
}

// AnyPS5's converter takes plain ELF files; a package holds signed ones.
bool plain_program(const std::string &file, std::string *elf, std::string *error)
{
    if (elf::is_elf(file))
    {
        *elf = file;
        return true;
    }
    return elf::unwrap_self(file, elf, error);
}

bool make_program(const Home &home, const AppFolders &folders, const std::string &program,
                  std::string *error)
{
    const fs::path input = folders.root / "input";
    if (!remove_tree(input, error) || !remove_tree(folders.converted, error))
        return false;
    std::string elf;
    if (!plain_program(program, &elf, error))
    {
        *error = "eboot.bin: " + *error;
        return false;
    }
    if (!write_file(input / "eboot.elf", elf, error))
        return false;
    bool folder_there = false;
    for (const fs::path &module : modules_in(folders.package))
    {
        const std::string kind = text_of(module.parent_path().filename());
        std::error_code code;
        fs::create_directories(input / kind, code);
        folder_there = true;
        std::string bytes;
        if (!read_file(module, &bytes, error))
            return false;
        // A console library that AnyPS5 has a version of its own of is not converted: the
        // app gets AnyPS5's, as it gets the system's on a console.
        if (fs::exists(home.libraries() / module.filename(), code))
            continue;
        std::string plain;
        if (!plain_program(bytes, &plain, error))
        {
            *error = kind + "/" + text_of(module.filename()) + ": " + *error;
            return false;
        }
        if (!write_file(input / kind / module.filename(), plain, error))
            return false;
    }
    std::error_code code;
    fs::create_directories(folders.converted, code);
    ProcessOptions options;
    options.program = home.converter();
    options.folder = folders.converted;
#ifdef _WIN32
    options.arguments = {"--windows", "--registry"};
#else
    options.arguments = {"--registry"};
#endif
    if (!folder_there)
        options.arguments.insert(options.arguments.end(), {"--module-dir", "."});
    options.arguments.push_back(text_of(input / "eboot.elf"));
    options.arguments.push_back(text_of(folders.converted / folders.program().filename()));
    std::string printed;
    int exit_code = 0;
    if (!run_program(options, 10 * 60 * 1000, &printed, &exit_code, error))
        return false;
    write_file(folders.root / "converter.log", printed);
    if (exit_code != 0)
    {
        const std::vector<std::string> lines = lines_of(printed);
        *error = "AnyPS5 cannot convert this program";
        for (std::size_t i = lines.size() > 4 ? lines.size() - 4 : 0; i < lines.size(); ++i)
            *error += "\n  " + lines[i];
        return false;
    }
    return remove_tree(input, error);
}

} // namespace

std::string title_name(const std::string &param_json)
{
    json::Value param;
    if (!json::parse(param_json, &param))
        return {};
    const json::Value &names = param["localizedParameters"];
    const std::string language = names["defaultLanguage"].string_or("en-US");
    for (const std::string &key : {std::string("en-US"), language})
        if (const std::string name = names[key]["titleName"].string_or(""); !name.empty())
            return name;
    return {};
}

bool read_package(const fs::path &folder, Package *package, std::string *error)
{
    std::error_code code;
    if (!fs::is_directory(folder, code))
    {
        *error = "there is no folder at " + text_of(folder);
        return false;
    }
    if (!fs::exists(folder / "eboot.bin", code))
    {
        *error = text_of(folder) +
                 " has no eboot.bin: give the folder that goes to /data/homebrew on a console";
        return false;
    }
    std::string text;
    if (!read_file(folder / "sce_sys" / "param.json", &text, error))
        return false;
    json::Value param;
    std::string why;
    if (!json::parse(text, &param, &why))
    {
        *error = "sce_sys/param.json is not valid: " + why;
        return false;
    }
    package->folder = fs::absolute(folder, code).lexically_normal();
    package->title_id = param["titleId"].string_or("");
    package->version = param["contentVersion"].string_or("");
    package->name = title_name(text);
    const bool plain = package->title_id.size() == 9 &&
                       std::all_of(package->title_id.begin(), package->title_id.end(), [](char c)
                                   { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); });
    if (!plain)
    {
        *error = "sce_sys/param.json has no usable titleId (four letters and five digits)";
        return false;
    }
    if (package->name.empty())
        package->name = package->title_id;
    return true;
}

fs::path AppFolders::program() const
{
#ifdef _WIN32
    return console / "app.exe";
#else
    return console / "app";
#endif
}

fs::path AppFolders::imports() const
{
    return converted / "app.registry.json";
}

bool prepare_app(const Home &home, const Package &package, const AppFolders &folders, bool convert,
                 const Say &say, std::string *error)
{
    if (lies_in(home.root, package.folder))
    {
        *error = "the tester's own folder cannot be in the app's folder, " +
                 text_of(package.folder) + "; give another one with --home";
        return false;
    }
    Copied copied;
    if (!sync_tree(package.folder, folders.package, &copied, error))
        return false;
    if (copied.files != 0)
        say(format("Copied %llu changed file%s of %s (%s)",
                   static_cast<unsigned long long>(copied.files), copied.files == 1 ? "" : "s",
                   package.name.c_str(), show_size(copied.bytes).c_str()));
    if (!convert)
        return true;
    std::string program;
    if (!read_file(folders.package / "eboot.bin", &program, error))
        return false;
    std::string converter;
    if (!read_file(home.converter(), &converter, error))
        return false;
    std::string key =
        std::string(kRecipe) + " " + sha256_hex(converter) + " " + sha256_hex(program);
    for (const fs::path &module : modules_in(folders.package))
    {
        std::string bytes;
        if (!read_file(module, &bytes, error))
            return false;
        key += " " + text_of(module.filename()) + "=" + sha256_hex(bytes);
    }
    std::string made_from;
    std::error_code code;
    if (read_file(folders.converted / kKey, &made_from) && made_from == key &&
        fs::exists(folders.converted / folders.program().filename(), code))
        return true;
    say("Making the PC version of " + package.name + " with AnyPS5");
    return make_program(home, folders, program, error) &&
           write_file(folders.converted / kKey, key, error);
}

bool is_drive_slot(std::string_view path)
{
    return std::find(std::begin(kDriveSlots), std::end(kDriveSlots), path) != std::end(kDriveSlots);
}

bool fresh_console(const Home &home, const Package &package, const AppFolders &folders,
                   const fs::path &program, std::string *error)
{
    const fs::path &console = folders.console;
    std::error_code code;
    // Everything in this folder is about to be removed. It must be one we made.
    if (fs::exists(console, code) && !fs::is_empty(console, code) &&
        !fs::exists(console / kConsoleMark, code))
    {
        *error =
            text_of(console) + " is not a test console of this program; nothing in it was changed";
        return false;
    }
    if (!write_file(console / kConsoleMark,
                    "A test console of PS5 App Tester. Everything in this folder is removed before "
                    "each test.\n",
                    error))
        return false;
    const fs::path app = folders.program().filename();
    std::vector<fs::path> old;
    for (const fs::directory_entry &entry : fs::directory_iterator(console, code))
    {
        const fs::path name = entry.path().filename();
        if (name != kConsoleMark && name != app && name != "libs" && name != "app0")
            old.push_back(entry.path());
    }
    for (const fs::path &path : old)
        if (!remove_tree(path, error))
            return false;

    // The app's own files, as they were installed.
    std::vector<fs::path> sources = {folders.package};
    if (program.empty() && fs::is_directory(folders.converted / "app0", code))
        sources.push_back(folders.converted / "app0"); // modules of its own, converted
    if (!sync_trees(sources, console / "app0", nullptr, error))
        return false;
    // The PC version itself stays the same file from test to test: Windows' firewall asks
    // about a program once, by its path.
    const fs::path original = program.empty() ? folders.converted / app : program;
    std::string now;
    std::string wanted;
    if (!read_file(original, &wanted, error))
        return false;
    if (!read_file(console / app, &now) || now != wanted)
    {
        if (!remove_tree(console / app, error) || !write_file(console / app, wanted, error))
            return false;
#ifndef _WIN32
        fs::permissions(console / app, fs::perms::owner_all, fs::perm_options::add, code);
#endif
    }
    if (program.empty() && (!remove_tree(console / "libs", error) ||
                            !link_folder(home.libraries(), console / "libs", error)))
        return false;

    // What a console has before anything is done on it. The app is installed where the
    // home screen's tile points, and that folder is its /app0.
    for (const char *folder : {"data/homebrew", "user/app", "user/appmeta", "user/home"})
        fs::create_directories(console / folder, code);
    for (const std::string_view slot : kDriveSlots)
        fs::create_directories(console / path_of(slot.substr(1)), code);
    if (!link_folder(console / "app0", console / "data" / "homebrew" / package.title_id, error))
        return false;
    fs::create_directories(console / "user" / "app" / package.title_id, code);
    for (const char *file : {"param.json", "icon0.png"})
        if (fs::exists(folders.package / "sce_sys" / file, code) &&
            !copy_tree(folders.package / "sce_sys" / file,
                       console / "user" / "appmeta" / package.title_id / file, nullptr, error))
            return false;
    return true;
}

} // namespace tester
