// ORION App Tester - A test console with a stand-in app on it, for the tester's own tests.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "test.hpp"

#include "anyps5/app_files.hpp"
#include "anyps5/app_session.hpp"
#include "base/timeline.hpp"
#include "console/console.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace tester::testing
{

// One of the programs in tests/helpers, built for the console: "launch" is launch.c.
std::string helper_elf(std::string_view name);

// A program in the console's signed container, as homebrew tools make it (fSELF). extra is
// added to the flags of its parts: 0x2 says encrypted, 0x8 compressed.
std::string make_self(const std::string &elf, std::uint64_t extra = 0);

// An app's folder as a developer has it: title ID TEST00001, "Test App", with launch.elf. Its
// eboot.bin is a signed program, though not one that the stand-in app has anything to do with.
Package make_app(const fs::path &folder);

// A file for a ZIP. Its bytes are stored as they are; or in one of deflate's blocks, or as packed,
// which is them deflated by somebody else.
struct Packed
{
    std::string name;
    std::string bytes;
    bool deflated = false;
    std::string packed = {};
    bool secret = false; // says it has a password
};

std::string make_zip(const std::vector<Packed> &files);
// A folder with all that is in it, below a folder of this name in the ZIP.
std::vector<Packed> packed_folder(const fs::path &folder, const std::string &below);

// A port nobody listens on, so that tests can run at the same time.
int free_port();

struct Stage
{
    // change may alter what the console is like before it is made.
    explicit Stage(const std::function<void(ConsoleSettings &)> &change = nullptr);
    ~Stage(); // after a failure it prints what happened
    Stage(const Stage &) = delete;
    Stage &operator=(const Stage &) = delete;

    // Console paths, as in "/data/file.txt".
    std::string read(std::string_view path) const;
    void write(std::string_view path, std::string_view text) const;
    bool there(std::string_view path) const;

    bool send(std::string_view helper); // to the loader
    // Whether the count-th helper sent has ended in time; its exit code is then in exit_code.
    bool helper_ends(std::size_t count = 1);
    bool wait(const std::function<bool()> &so, std::int64_t milliseconds = 15000);
    std::string events(Kind kind) const; // those of a kind, one a line

    bool good = false; // the console runs
    std::string error;
    int exit_code = -1;

    TempFolder temp;
    Home home;
    Package package;
    AppFolders folders;
    Timeline timeline;
    std::unique_ptr<AppSession> app;
    std::unique_ptr<Console> console;

  private:
    int failures_before_ = failures();
};

} // namespace tester::testing
