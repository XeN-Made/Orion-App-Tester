// ORION App Tester - A helper whose start-up code knows firmwares up to 13.60, like an SDK's.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two functions have the names and the ways of the PS5 payload SDK's (crt/kernel.c). Some
// firmwares stand for other SDKs: 15.02 for one that writes down that it does not know it before
// it ends, 3.00 for one that wants nothing else of the kernel, and 4.03 for one that has the
// console look its functions up.

#include "console.h"

struct given
{
    int (*find_function)(int library, const char *name, void *out);
    const int *pipe;
    const int *sockets;
    long pipe_address;
    long kernel_address;
    int *result;
};

// The tester puts a function of its own in the place of this one. Weak, so that the compiler
// expects no more of it than of any function it does not see.
__attribute__((weak, noinline)) long __crt_syscall(long number, long first, long second, long third)
{
    volatile long sum = number + first + second + third;
    return sum;
}

int __kernel_init(const struct given *given)
{
    static const char said[] = "firmware 15.02 is not known\n";
    unsigned char *module = 0;
    if (given->pipe[0] < 0 || given->sockets[1] < 0 || given->pipe_address == 0 ||
        given->kernel_address == 0)
        return -14;
    if (__crt_syscall(649, 2, 8, (long)&module) != 0 || module == 0)
        return -14;
    const unsigned version = *(const unsigned short *)(module + 0x16);
    if (version == 0x1502)
    {
        long file = __crt_syscall(5, (long)"/data/not-there/start-up.txt", 0x209, 0666);
        if (file < 0)
            file = __crt_syscall(5, (long)"/data/start-up.txt", 0x209, 0666);
        __crt_syscall(4, file, (long)said, sizeof(said) - 1);
        __crt_syscall(6, file, 0, 0);
        __crt_syscall(1, 78, 0, 0);
    }
    if (version == 0x0403)
    {
        int (*function)(void) = 0;
        return given->find_function(0x2001, "getpid", &function) != 0 || function() <= 0;
    }
    if (version == 0x0300)
        return 0;
    if (version > 0x1360)
        return -78;
    return (int)__crt_syscall(105, given->sockets[0], 0, 0); // on to the kernel
}

int main(void)
{
    fclose(fopen("/data/ran.txt", "w"));
    return 0;
}
