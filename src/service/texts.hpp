// ORION App Tester - Files that are part of the program: the web page and the guide to tests.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string_view>

namespace tester
{

std::string_view web_page();   // src/service/page.html
std::string_view test_guide(); // docs/TESTS.md
// A file of third_party/fonts that the page uses; empty for any other name.
std::string_view web_font(std::string_view name);

} // namespace tester
