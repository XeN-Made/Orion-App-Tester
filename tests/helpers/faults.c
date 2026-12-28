// ORION App Tester - A helper that ends badly, in the way /data/fault.txt says.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "console.h"

int sceTestThisFunctionIsNowhere(int);

__attribute__((noinline)) static int read_setting(const volatile int *where)
{
    return *where;
}

__attribute__((noinline)) static unsigned long measure(const char *text)
{
    return strlen(text) + 1;
}

__attribute__((noinline)) static int share(int total, volatile int people)
{
    return total / people;
}

__attribute__((noinline, optnone)) static int dig(int depth)
{
    volatile char hole[4096];
    hole[0] = (char)depth;
    return depth < 0 ? 0 : dig(depth + 1) + hole[0];
}

int main(void)
{
    char how[32] = "";
    FILE *in = fopen("/data/fault.txt", "r");
    if (in == NULL || fgets(how, sizeof(how), in) == NULL)
        return 2;
    fclose(in);
    printf("about to fail: %s", how);
    fflush(NULL);
    if (strncmp(how, "read", 4) == 0)
        return read_setting((const int *)16);
    if (strncmp(how, "inside", 6) == 0)
        return (int)measure((const char *)16);
    if (strncmp(how, "divide", 6) == 0)
        return share(10, 0);
    if (strncmp(how, "stack", 5) == 0)
        return dig(0);
    if (strncmp(how, "missing", 7) == 0)
        return sceTestThisFunctionIsNowhere(1);
    if (strncmp(how, "abort", 5) == 0)
        abort();
    if (strncmp(how, "code", 4) == 0)
        exit(7);
    if (strncmp(how, "forever", 7) == 0)
        while (1)
            sleep(1);
    return 0;
}
