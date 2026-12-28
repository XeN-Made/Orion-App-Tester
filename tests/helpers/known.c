// ORION App Tester - A helper whose start-up code lists the firmwares it knows, as an SDK's does.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

volatile unsigned found;

// Weak, so that the compiler keeps the list for a version it cannot see.
__attribute__((weak, noinline)) unsigned version(void)
{
    return 0x09600000;
}

int main(void)
{
    static const unsigned known[] = {1};
    switch (version() & 0xffff0000)
    {
    case 0x03000000:
        found = 7 * known[0];
        break;
    case 0x03200000:
        found = 8 * known[0];
        break;
    case 0x04000000:
        found = 11 * known[0];
        break;
    case 0x04030000:
        found = 16 * known[0];
        break;
    case 0x04500000:
        found = 23 * known[0];
        break;
    case 0x05000000:
        found = 32 * known[0];
        break;
    case 0x05500000:
        found = 43 * known[0];
        break;
    case 0x06020000:
        found = 56 * known[0];
        break;
    case 0x07000000:
        found = 71 * known[0];
        break;
    case 0x07610000:
        found = 88 * known[0];
        break;
    case 0x08000000:
        found = 107 * known[0];
        break;
    case 0x08600000:
        found = 128 * known[0];
        break;
    case 0x09000000:
        found = 151 * known[0];
        break;
    case 0x09600000:
        found = 176 * known[0];
        break;
    default:
        return -1;
    }
    return 0;
}
