// ORION App Tester - The app under test: its package, its PC version, its console folder.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "anyps5/home.hpp"

#include <string>
#include <string_view>

namespace tester
{

// What an app's folder says about itself (the folder that goes to
// /data/homebrew/<title ID> on a console).
struct Package
{
    fs::path folder;
    std::string title_id;
    std::string name;
    std::string version;
};

bool read_package(const fs::path &folder, Package *package, std::string *error);
// The name in a param.json, as the console shows it in English.
std::string title_name(const std::string &param_json);

// An app's folders inside the tester's own:
//
//   package/       a copy of what the developer gave
//   converted/     its PC version, as AnyPS5's converter wrote it
//   console/       the test console: the PC version runs here, and /data, /user and
//                  the rest of the console's folders are folders beside it
//   run/           files the tester and the app talk through
//   shader_cache/  kept between tests, so that only the first one compiles shaders
//
// When several tests run at once, the second test console and its files are in console-2/,
// run-2/ and shader_cache-2/, and so on.
struct AppFolders
{
    explicit AppFolders(const fs::path &root, int number = 1)
        : root(root), package(root / "package"), converted(root / "converted"),
          console(root / own("console", number)), run(root / own("run", number)),
          shaders(root / own("shader_cache", number))
    {
    }
    fs::path root, package, converted, console, run, shaders;

    fs::path program() const; // in console/
    fs::path imports() const; // the converter's list of the functions the app asks for

  private:
    static std::string own(const std::string &name, int number)
    {
        return number == 1 ? name : name + "-" + std::to_string(number);
    }
};

// Copies the package here and, if convert is true, makes its PC version. What is already up
// to date is left alone.
bool prepare_app(const Home &home, const Package &package, const AppFolders &folders, bool convert,
                 const Say &say, std::string *error);

// Whether this is one of the folders the console mounts drives at, as /mnt/usb0. They are
// always there, and empty while no drive is in.
bool is_drive_slot(std::string_view path);

// A console as good as new, with only the app installed: everything an earlier
// test left behind goes. program is the PC version to use in place of the
// converted one, or empty.
bool fresh_console(const Home &home, const Package &package, const AppFolders &folders,
                   const fs::path &program, std::string *error);

} // namespace tester
