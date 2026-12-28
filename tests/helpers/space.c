// ORION App Tester - A helper that asks how much space the drives have.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "console.h"

struct statfs
{
    uint32_t f_version, f_type;
    uint64_t f_flags, f_bsize, f_iosize, f_blocks, f_bfree;
    int64_t f_bavail;
    uint64_t f_files;
    int64_t f_ffree;
    uint64_t f_counters[4], f_spare[10];
    uint32_t f_namemax, f_owner;
    int32_t f_fsid[2];
    char f_charspare[80], f_fstypename[16], f_mntfromname[88], f_mntonname[88];
};
int statfs(const char *, struct statfs *);

int main(void)
{
    static const char *const kPlaces[] = {
        "/data", "/user/app", "/mnt/usb0", "/mnt/usb0/homebrew", "/mnt/usb1", "/mnt/usb9"};
    FILE *out = fopen("/data/space.txt", "w");
    mkdir("/mnt/usb0/homebrew", 0777);
    for (int i = 0; i < 6; ++i)
    {
        struct statfs info;
        memset(&info, 0, sizeof(info));
        if (statfs(kPlaces[i], &info) != 0)
            fprintf(out, "%s: error %d\n", kPlaces[i], errno);
        else
            fprintf(out, "%s: %.0f of %.0f GB, on %s\n", kPlaces[i],
                    (double)info.f_bavail * (double)info.f_bsize / 1e9,
                    (double)info.f_blocks * (double)info.f_bsize / 1e9, info.f_mntonname);
    }
    fclose(out);
    return 0;
}
