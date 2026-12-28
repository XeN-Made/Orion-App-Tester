// ORION App Tester - What can be told about an app without running it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// AnyPS5 is kinder than a console: it runs programs a console refuses, and its versions of
// some functions work where the console's do not. The rules here were each found on a real
// console, most of them while ORION Media Center was made.

#pragma once

#include "anyps5/app_files.hpp"

#include <string>
#include <vector>

namespace tester
{

enum class Weight : unsigned char
{
    problem, // it will not work on a console
    warning, // it may not
    note,
};

struct Finding
{
    Weight weight = Weight::note;
    std::string title;
    std::string detail;
};

const char *name_of(Weight weight);

// imports is AnyPS5's list of the functions the program asks for (app.registry.json), or a
// path that does not exist.
std::vector<Finding> check_package(const Package &package, const fs::path &imports);

} // namespace tester
