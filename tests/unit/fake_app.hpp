// ORION App Tester - A stand-in for a converted app, for the tester's own tests.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Talks through the same files as a program made by AnyPS5: reads button presses, records what
// it has read, logs its frames, takes pictures. It keeps a number that left and right change,
// which is what its pictures show, and does as the other buttons say:
//
//   cross      sends app0/launch.elf to the ELF loader and closes itself
//   circle     closes itself
//   square     writes data/fake/square.txt, a line for each press
//   triangle   ends with an error
//   options    hangs: neither frames nor buttons from then on
//
// data/fake/loader-port.txt has the loader's port, if it is not the usual one.
// data/fake/mode.txt can have "crash", "blank" (pictures of one colour) or "slow" (10 frames
// per second).

#pragma once

#include <string>
#include <vector>

namespace tester::testing
{

int fake_app();

// A program for the tests of starting programs: "child say <text>", "child sleep",
// "child exit <code>", "child environment <name>", "child folder", and "child parent", which
// starts a "child sleep", prints its process ID and sleeps as well.
int child(const std::vector<std::string> &arguments);

} // namespace tester::testing
