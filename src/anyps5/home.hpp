// ORION App Tester - The tester's own folder, and AnyPS5 inside it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// AnyPS5 (GPL-2.0-only) turns a PS5 program into one for this PC. It is not part
// of this program: its release files are fetched from its own project, checked
// against the sums below, and started as programs of their own.

#pragma once

#include "base/files.hpp"

#include <cstdint>
#include <functional>
#include <string>

namespace tester
{

struct ReleaseFile
{
    const char *name;
    const char *sha256;
    std::uint64_t size;
};

struct Release
{
    const char *version;
    const char *address; // the files' folder on the web
    ReleaseFile converter;
    ReleaseFile libraries;
};

// The AnyPS5 release this version of the tester was made for, for this system.
const Release &anyps5_release();

struct Home
{
    fs::path root;
    fs::path own_engine; // an AnyPS5 build to use in place of the release, or empty

    fs::path engine() const;         // AnyPS5's files
    std::string engine_name() const; // its version, or what the build's folder is called
    fs::path converter() const;      // its converter program
    fs::path libraries() const;      // the console's libraries, as PC ones
    fs::path app(const std::string &title_id) const;
};

// Where the tester keeps its files unless told otherwise.
fs::path usual_home();

// Held while a command works there: two at once would empty each other's test console. The
// file it uses is also how we know the folder as ours again: in one that has something else in
// it, take() does nothing but say so.
class HomeLock
{
  public:
    HomeLock() = default;
    ~HomeLock();
    HomeLock(const HomeLock &) = delete;
    HomeLock &operator=(const HomeLock &) = delete;
    bool take(const Home &home, std::string *error);

  private:
    std::intptr_t file_ = -1;
};

// Makes the tester's folder if it is not there yet. False where take() would not work either.
bool make_home(const Home &home, std::string *error);

using Say = std::function<void(const std::string &)>;

// Whether AnyPS5 is in place; error says what to do when it is not.
bool engine_ready(const Home &home, std::string *error);
// Installs AnyPS5 from a folder that holds its two release files. Always in the tester's own
// folder: a build of somebody's own is never touched.
bool install_engine(const Home &home, const fs::path &from, const Say &say, std::string *error);
// Fetches the two files with the system's curl, then installs them.
bool download_engine(const Home &home, const std::string &address, const Say &say,
                     std::string *error);

} // namespace tester
