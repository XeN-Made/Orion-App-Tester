// ORION App Tester - Where one instruction of x86-64 code ends and the next begins.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>

namespace tester::elf
{

struct Instruction
{
    std::size_t length = 0; // in bytes; 0: no instruction that is known here
    std::size_t opcode = 0; // where in it the opcode begins, after the prefixes
};

// The instruction at this place, of which so many bytes are there. What it does is not told, only
// how long it is: enough to know whether two bytes in the middle of a program are an instruction
// or part of a number in one.
Instruction read_instruction(const std::uint8_t *code, std::size_t size);

} // namespace tester::elf
