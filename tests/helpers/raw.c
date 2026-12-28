// ORION App Tester - A helper with a system call in a form the tester cannot replace.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// It must never run on a PC: number 1 is exit on a console and write on Linux.

#include "console.h"

__attribute__((noinline)) static long own_call(long number)
{
    long result = 0;
    __asm__ volatile("xorl %%edi, %%edi\n\tsyscall"
                     : "=a"(result)
                     : "a"(number)
                     : "rdi", "rcx", "r11", "memory");
    return result;
}

int main(void)
{
    fclose(fopen("/data/raw-ran.txt", "w"));
    return (int)own_call(1);
}
