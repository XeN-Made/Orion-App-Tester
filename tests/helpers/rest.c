// ORION App Tester - A helper that notices when the console comes back from rest mode.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "console.h"

int main(void)
{
    struct timespec before;
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &before);
    fclose(fopen("/data/resting.txt", "w"));
    while (1)
    {
        usleep(50000);
        clock_gettime(CLOCK_REALTIME, &now);
        if (now.tv_sec - before.tv_sec > 60)
            break;
        before = now;
    }
    FILE *out = fopen("/data/woke.txt", "w");
    fprintf(out, "%ld hours\n", (long)(now.tv_sec - before.tv_sec + 60) / 3600);
    fclose(out);
    return 0;
}
