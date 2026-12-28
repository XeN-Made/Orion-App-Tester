// ORION App Tester - A helper that would harm a console, for the look at what an app could do.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// It is only read and never run, and it does nothing: the functions have the names, numbers and
// texts of the real thing, and there is nothing behind them.

#include "console.h"

__attribute__((noinline)) int kernel_copyin(const void *from, long to, size_t size)
{
    volatile long sum = (long)from + to + (long)size;
    return sum == 0 ? 5 : 6;
}

// Reached only through a table, as the parts of a menu are.
static int write_kernel(void)
{
    return kernel_copyin("", 0, 0);
}

// Goes to the kernel itself: 21 is mount.
__attribute__((naked, noinline)) static int mount_system(void)
{
    __asm__("movq $21, %rax\n\tmovq %rcx, %r10\n\tsyscall\n\tretq");
}

static int (*const kSteps[])(void) = {write_kernel, mount_system};

// Nobody calls these two; the SDK leaves such functions in every helper.
__attribute__((naked, noinline)) int reboot(void)
{
    __asm__("movq $55, %rax\n\tsyscall\n\tretq");
}
__attribute__((noinline)) int unused(void)
{
    return reboot() + 1;
}

int main(int count, char **words)
{
    (void)words;
    FILE *drive = fopen("/dev/sflash0", "r");
    if (drive != 0)
        fclose(drive);
    fclose(fopen("/system/vsh/none", "r"));
    fclose(fopen("https://files.example.com/more.elf", "r"));
    return kSteps[count & 1]();
}
