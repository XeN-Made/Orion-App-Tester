// ORION App Tester - printf and scanf as a helper program calls them.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The PC's own cannot be used: a console program hands its arguments over in
// another way than a Windows one, and its "long" is twice as long.

#pragma once

#include "helper/bsd.hpp"

#include <cstdint>
#include <string>

namespace tester::helper
{

// A va_list as the console lays it out. A helper's own va_list can be read as one.
struct Arguments
{
    std::uint32_t general_offset; // the next saved general register...
    std::uint32_t float_offset;   // ...and the next saved float register, both into saved
    const std::uint8_t *stack;    // arguments past the registers
    const std::uint8_t *saved;    // 6 general registers, then 8 float registers of 16 bytes

    std::uint64_t integer();
    double real();
    double long_real(); // the 80-bit "long double"
};

std::string print(const char *format, Arguments &arguments);
// Returns how many values were read, or -1 at the end of the text, as sscanf does.
int scan(const char *text, const char *format, Arguments &arguments);

// A function with "..." at its end arrives here: the registers that may hold arguments are
// saved, and Target gets them with the arguments on the stack. Named is how many
// general registers the named parameters took.
template <typename Result, int Named>
using VariadicTarget = CONSOLE Result (*)(const std::uint64_t *named, Arguments *rest);

template <typename Result, int Named, VariadicTarget<Result, Named> Target>
CONSOLE Result variadic_enter(const std::uint8_t *saved, const std::uint8_t *stack)
{
    Arguments rest{static_cast<std::uint32_t>(Named) * 8, 48, stack, saved};
    return Target(reinterpret_cast<const std::uint64_t *>(saved), &rest);
}

template <typename Result, int Named, VariadicTarget<Result, Named> Target>
__attribute__((naked)) CONSOLE void variadic()
{
    __asm__ volatile("pushq %%rbp\n\t"
                     "movq %%rsp, %%rbp\n\t"
                     "subq $0xD0, %%rsp\n\t"
                     "movq %%rdi, 0x00(%%rsp)\n\t"
                     "movq %%rsi, 0x08(%%rsp)\n\t"
                     "movq %%rdx, 0x10(%%rsp)\n\t"
                     "movq %%rcx, 0x18(%%rsp)\n\t"
                     "movq %%r8, 0x20(%%rsp)\n\t"
                     "movq %%r9, 0x28(%%rsp)\n\t"
                     "testb %%al, %%al\n\t"
                     "je 1f\n\t"
                     "movaps %%xmm0, 0x30(%%rsp)\n\t"
                     "movaps %%xmm1, 0x40(%%rsp)\n\t"
                     "movaps %%xmm2, 0x50(%%rsp)\n\t"
                     "movaps %%xmm3, 0x60(%%rsp)\n\t"
                     "movaps %%xmm4, 0x70(%%rsp)\n\t"
                     "movaps %%xmm5, 0x80(%%rsp)\n\t"
                     "movaps %%xmm6, 0x90(%%rsp)\n\t"
                     "movaps %%xmm7, 0xA0(%%rsp)\n\t"
                     "1:\n\t"
                     "movq %%rsp, %%rdi\n\t"
                     "leaq 0x10(%%rbp), %%rsi\n\t"
                     "callq %P0\n\t"
                     "leave\n\t"
                     "retq"
                     :
                     : "i"(variadic_enter<Result, Named, Target>));
}

} // namespace tester::helper
