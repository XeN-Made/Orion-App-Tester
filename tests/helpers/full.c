// ORION App Tester - A helper that writes until the drive is full.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "console.h"

static FILE *out;

static void tell(const char *what, long long result)
{
    if (result < 0)
        fprintf(out, "%s: error %d\n", what, errno);
    else
        fprintf(out, "%s: %lld\n", what, result);
}

// The drive at /mnt/usb0 has 20 bytes left.
int main(void)
{
    char text[16];
    out = fopen("/data/full.txt", "w");
    int file = open("/mnt/usb0/a.txt", O_CREAT | O_RDWR | O_TRUNC, 0777);
    tell("the first twelve", write(file, "abcdefghijkl", 12));
    tell("twelve more", write(file, "mnopqrstuvwx", 12));
    tell("another one", write(file, "y", 1));
    tell("over what is there", pwrite(file, "ABCDE", 5, 0));
    tell("reads", pread(file, text, 16, 8));
    fprintf(out, "%.12s\n", text);
    // What is cut off or deleted makes room again.
    ftruncate(file, 15);
    lseek(file, 15, 0);
    tell("after a cut", write(file, "z", 1) < 0 ? -1 : 1);
    close(file);
    file = open("/mnt/usb0/b.txt", O_CREAT | O_WRONLY | O_TRUNC, 0777);
    unlink("/mnt/usb0/a.txt");
    tell("after a deletion", write(file, "0123456789012345678901234", 25));
    close(file);
    file = open("/mnt/usb0/b.txt", O_WRONLY | O_TRUNC, 0777);
    tell("emptied", write(file, "0123456789", 10));
    close(file);
    file = open("/mnt/usb0/c.txt", O_CREAT | O_WRONLY, 0777);
    tell("a second file", write(file, "0123456789012", 13));
    close(file);
    rename("/mnt/usb0/b.txt", "/mnt/usb0/c.txt");
    file = open("/mnt/usb0/d.txt", O_CREAT | O_WRONLY, 0777);
    tell("after one took the place of another", write(file, "0123456789012", 13));
    close(file);
    // Another drive has all the room it needs.
    file = open("/data/other.txt", O_CREAT | O_WRONLY, 0777);
    tell("on another drive", write(file, "0123456789012345678901234", 25));
    close(file);
    fclose(out);
    return 0;
}
