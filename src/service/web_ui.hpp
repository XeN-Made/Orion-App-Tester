// ORION App Tester - The tester in a browser: a small web server with one page.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Whoever can use the page can run programs on this PC. So every address begins with a key
// that is new each time and that only the person who started the server sees. Other pages in
// the same browser do not know it, and cannot reach anything here.

#pragma once

#include "service/desk.hpp"

#include <functional>
#include <string>

namespace tester
{

struct WebUiOptions
{
    int port = 0;         // 0: the usual one, or a free one when that is taken
    bool network = false; // other computers can use it too
    // Called once it listens, with the address to open.
    std::function<void(const std::string &address)> ready;
};

// Serves until the page asks it to end. False when it could not begin.
bool serve_web_ui(Desk &desk, const WebUiOptions &options, std::string *error);

// Opens an address in the PC's browser.
void open_browser(const std::string &address);

} // namespace tester
