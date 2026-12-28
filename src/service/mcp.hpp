// ORION App Tester - The tester for AI agents: a server for the Model Context Protocol (MCP).
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "service/desk.hpp"

#include <functional>
#include <iosfwd>
#include <string>

namespace tester
{

// Reads one message a line from in and writes the answers to out, until in ends.
void serve_agents(Desk &desk, std::istream &in, std::ostream &out);

} // namespace tester
