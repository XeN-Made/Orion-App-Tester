// ORION App Tester - Keeps the Linux program running on systems that are some years old.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Since glibc 2.38 the headers turn strtoul() and its like into __isoc23_strtoul(), which older
// systems do not have. The only difference is that the new ones also read "0b101". The linker
// (--wrap in the Makefile) sends all calls here, those of the C++ library in the program too.

#if defined(__linux__)

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/random.h>

long long old_strtoll(const char *text, char **end, int base) __asm__("strtoll");
unsigned long old_strtoul(const char *text, char **end, int base) __asm__("strtoul");
unsigned long long old_strtoull(const char *text, char **end, int base) __asm__("strtoull");
int old_vsscanf(const char *text, const char *pattern, va_list values) __asm__("vsscanf");

long long __wrap___isoc23_strtoll(const char *text, char **end, int base);
unsigned long __wrap___isoc23_strtoul(const char *text, char **end, int base);
unsigned long long __wrap___isoc23_strtoull(const char *text, char **end, int base);
int __wrap___isoc23_sscanf(const char *text, const char *pattern, ...);
unsigned __wrap_arc4random(void);

// Since glibc 2.36; the C++ library's random_device asks for it.
unsigned __wrap_arc4random(void)
{
    unsigned value = 0;
    if (getrandom(&value, sizeof(value), 0) != (ssize_t)sizeof(value))
        abort();
    return value;
}

long long __wrap___isoc23_strtoll(const char *text, char **end, int base)
{
    return old_strtoll(text, end, base);
}

unsigned long __wrap___isoc23_strtoul(const char *text, char **end, int base)
{
    return old_strtoul(text, end, base);
}

unsigned long long __wrap___isoc23_strtoull(const char *text, char **end, int base)
{
    return old_strtoull(text, end, base);
}

int __wrap___isoc23_sscanf(const char *text, const char *pattern, ...)
{
    va_list values;
    va_start(values, pattern);
    const int found = old_vsscanf(text, pattern, values);
    va_end(values);
    return found;
}

#endif
