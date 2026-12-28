// ORION App Tester - A helper with the PS5 payload SDK's direct system calls in it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The SDK links small functions into every helper that go to the kernel without the C
// library. Run as they are, they would make system calls of the PC with the console's numbers.

#include "console.h"

#define SYSTEM_CALL(name, number)                                                                  \
    __attribute__((naked, noinline)) long name(void)                                               \
    {                                                                                              \
        __asm__("movq $" #number ", %rax\n\tmovq %rcx, %r10\n\tsyscall\n\tretq");                  \
    }

SYSTEM_CALL(direct_getpid, 20)
SYSTEM_CALL(direct_unknown, 999)

// These two have names the tester knows from the SDK and replaces.
__attribute__((noinline)) unsigned kernel_get_fw_version(void)
{
    volatile unsigned address = 0;
    return address + 1 + (unsigned)direct_unknown();
}
__attribute__((noinline)) int kernel_copyin(const void *from, long to, size_t size)
{
    volatile long sum = (long)from + to + (long)size;
    return sum == 0 ? 5 : 6;
}

// The SDK also has some functions of the C library of its own, with a system call in them.
__attribute__((noinline)) int mprotect(void *address, size_t size, int rights)
{
    long result = 74;
    __asm__ volatile("syscall"
                     : "+a"(result)
                     : "D"(address), "S"(size), "d"(rights)
                     : "rcx", "r11", "memory");
    return (int)result;
}

// The two bytes of a system call, 0F 05, turn up in numbers as well, and are none there.
__attribute__((naked, noinline)) long numbers(void)
{
    __asm__("cmpl $0x050FFFFF, %edi\n\t"
            "movabsq $0x0000050F00000001, %rax\n\t"
            "testw $0x050F, %ax\n\t"
            "movl $0x050F, %eax\n\t"
            "leaq 0x050F(%rax,%rax,2), %rax\n\t"
            "retq");
}

int main(void)
{
    FILE *out = fopen("/data/kernel.txt", "w");
    fprintf(out, "pid %s\n", direct_getpid() > 0 ? "yes" : "no");
    fprintf(out, "unknown %ld\n", direct_unknown());
    fprintf(out, "firmware 0x%08x\n", kernel_get_fw_version());
    fprintf(out, "copyin %d\n", kernel_copyin("", 0, 0));
    fprintf(out, "protect %d\n", mprotect(out, 1, 1));
    fprintf(out, "numbers 0x%lx\n", numbers());
    fclose(out);
    return 0;
}
