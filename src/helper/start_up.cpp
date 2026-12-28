// ORION App Tester - Whether a helper's start-up code knows the console's firmware.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "helper/start_up.hpp"

#include "helper/world.hpp"

#include <cstdint>

namespace tester::helper
{
namespace
{

// One thread runs then, the helper's first.
bool g_starting = false;
bool g_asked_kernel = false;

CONSOLE int find_function(int, const char *name, void **out)
{
    *out = all_functions().find(name);
    return *out != nullptr ? 0 : -1;
}

// What a loader gives a helper (the SDK's payload_args_t). It wants all of it to be there before
// it looks at the firmware.
struct Given
{
    CONSOLE int (*find_function)(int library, const char *name, void **out);
    const int *pipe;
    const int *sockets;
    std::int64_t pipe_address;
    std::int64_t kernel_address;
    int *result;
};

} // namespace

bool knows_firmware(StartUp start_up)
{
    if (start_up == nullptr)
        return true;
    // Numbers no file of the helper's has.
    static const int pipe[] = {1003, 1004};
    static const int sockets[] = {1005, 1006};
    static int result = 0;
    static const Given given{find_function, pipe, sockets, 0x1000, 0x2000, &result};
    g_starting = true;
    const bool well = start_up(&given) == 0;
    g_starting = false;
    return well || g_asked_kernel;
}

bool start_up_asks_kernel()
{
    g_asked_kernel = g_asked_kernel || g_starting;
    return g_starting;
}

} // namespace tester::helper
