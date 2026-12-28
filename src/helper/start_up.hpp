// ORION App Tester - Whether a helper's start-up code knows the console's firmware.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The payload SDK links code into every helper that runs before main(), and that looks the
// firmware up in a table. A helper made with an SDK older than the firmware ends there. The ELF
// loader has taken it all the same, so on a new firmware an app's helpers do nothing, and nobody
// is told. That is why this part of the start-up code runs here too.

#pragma once

#include "helper/bsd.hpp"

namespace tester::helper
{

// The SDK's __kernel_init(), which is given what the loader gives a helper.
using StartUp = CONSOLE int (*)(const void *arguments);

// Whether it finds the firmware. It says so itself, or it goes on to the console's kernel, which
// is not here: then that it asks for the kernel is the answer. A helper without such code (null)
// knows every firmware.
bool knows_firmware(StartUp start_up);

// Called by everything that leads to the kernel. True while the start-up code is at it: what it
// asks for is then refused, and is nothing for the report.
bool start_up_asks_kernel();

} // namespace tester::helper
