// ORION App Tester - What this PC can do, next to a PS5.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "hardware/pc.hpp"

#include "base/files.hpp"
#include "base/text.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include <cpuid.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sched.h>
#include <sys/utsname.h>
#include <unistd.h>
#endif

namespace tester
{
namespace
{

struct GraphicsCard
{
    const char *name;
    double speed;
};

// Roughly how fast games are on them, with a Radeon RX 6700, which has as many units as the
// PS5's graphics, as 1. An estimate: 20 % to either side is no surprise.
constexpr GraphicsCard kCards[] = {
    {"rx 580", 0.45},         {"rx 5600 xt", 0.75},     {"rx 5700", 0.85},
    {"rx 5700 xt", 0.95},     {"rx 6400", 0.33},        {"rx 6500 xt", 0.45},
    {"rx 6600", 0.8},         {"rx 6600 xt", 0.92},     {"rx 6650 xt", 0.95},
    {"rx 6700", 1.0},         {"rx 6700 xt", 1.2},      {"rx 6750 xt", 1.25},
    {"rx 6800", 1.55},        {"rx 6800 xt", 1.85},     {"rx 6900 xt", 2.0},
    {"rx 6950 xt", 2.1},      {"rx 7600", 1.0},         {"rx 7600 xt", 1.05},
    {"rx 7600s", 0.8},        {"rx 7600m xt", 0.9},     {"rx 7700s", 0.85},
    {"rx 7700 xt", 1.55},     {"rx 7800 xt", 1.85},     {"rx 7900 gre", 2.0},
    {"rx 7900 xt", 2.4},      {"rx 7900 xtx", 2.8},     {"rx 9060 xt", 1.4},
    {"rx 9070", 2.2},         {"rx 9070 xt", 2.5},      {"radeon 680m", 0.2},
    {"radeon 780m", 0.25},    {"radeon 890m", 0.3},     {"gtx 1060", 0.45},
    {"gtx 1070", 0.6},        {"gtx 1080", 0.75},       {"gtx 1080 ti", 0.95},
    {"gtx 1650", 0.38},       {"gtx 1660", 0.55},       {"gtx 1660 super", 0.62},
    {"gtx 1660 ti", 0.62},    {"rtx 2060", 0.75},       {"rtx 2060 super", 0.87},
    {"rtx 2070", 0.9},        {"rtx 2070 super", 1},    {"rtx 2080", 1.1},
    {"rtx 2080 super", 1.15}, {"rtx 2080 ti", 1.35},    {"rtx 3050", 0.6},
    {"rtx 3060", 0.95},       {"rtx 3060 ti", 1.25},    {"rtx 3070", 1.4},
    {"rtx 3070 ti", 1.5},     {"rtx 3080", 1.85},       {"rtx 3080 ti", 2.05},
    {"rtx 3090", 2.1},        {"rtx 3090 ti", 2.3},     {"rtx 4050", 0.8},
    {"rtx 4060", 1.1},        {"rtx 4060 ti", 1.35},    {"rtx 4070", 1.8},
    {"rtx 4070 super", 2.1},  {"rtx 4070 ti", 2.2},     {"rtx 4070 ti super", 2.4},
    {"rtx 4080", 2.8},        {"rtx 4080 super", 2.85}, {"rtx 4090", 3.6},
    {"rtx 5050", 0.95},       {"rtx 5060", 1.3},        {"rtx 5060 ti", 1.5},
    {"rtx 5070", 2.1},        {"rtx 5070 ti", 2.7},     {"rtx 5080", 3.1},
    {"rtx 5090", 4.8},        {"arc a750", 0.95},       {"arc a770", 1.0},
    {"arc b570", 1.05},       {"arc b580", 1.2},
};

struct Processor
{
    std::string vendor;
    std::string name;
    int family = 0;
    int model = 0;
};

Processor look_at_processor()
{
    Processor out;
    unsigned a = 0;
    unsigned b = 0;
    unsigned c = 0;
    unsigned d = 0;
    if (__get_cpuid(0, &a, &b, &c, &d) != 0)
        for (const unsigned part : {b, d, c})
            for (unsigned shift = 0; shift < 32; shift += 8)
                out.vendor += static_cast<char>((part >> shift) & 255);
    if (__get_cpuid(1, &a, &b, &c, &d) != 0)
    {
        out.family = static_cast<int>((a >> 8) & 15);
        out.model = static_cast<int>((a >> 4) & 15);
        if (out.family == 6 || out.family == 15)
            out.model += static_cast<int>((a >> 12) & 0xF0);
        if (out.family == 15)
            out.family += static_cast<int>((a >> 20) & 255);
    }
    for (unsigned leaf = 0x80000002; leaf <= 0x80000004; ++leaf)
        if (__get_cpuid(leaf, &a, &b, &c, &d) != 0)
            for (const unsigned part : {a, b, c, d})
                for (unsigned shift = 0; shift < 32; shift += 8)
                    if (const char letter = static_cast<char>((part >> shift) & 255); letter != 0)
                        out.name += letter;
    out.name = trim(plain_blanks(out.name));
    return out;
}

double measure_clock()
{
    // As many at once as a PS5 has cores: a PC clocks higher for a single one.
    const unsigned count = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u);
    std::vector<double> clocks(count);
    std::vector<std::thread> threads;
    for (double &clock : clocks)
        threads.emplace_back(
            [&clock]
            {
                clock_now(0.03); // out of its sleep
                clock = clock_now(0.06);
            });
    for (std::thread &thread : threads)
        thread.join();
    // The middle one: a thread that had to share its core, or got a slow one, does not count.
    std::sort(clocks.begin(), clocks.end());
    return clocks[clocks.size() / 2];
}

#ifdef _WIN32

struct Core
{
    int kind = 0; // the higher, the faster
    std::uint64_t processors = 0;
};

std::vector<Core> all_cores()
{
    DWORD size = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &size);
    std::vector<unsigned char> bytes(size);
    std::vector<Core> cores;
    if (GetLogicalProcessorInformationEx(
            RelationProcessorCore,
            reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(bytes.data()), &size) == 0)
        return cores;
    for (DWORD at = 0; at < size;)
    {
        const auto *entry =
            reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *>(bytes.data() + at);
        // Other groups exist from 65 processors on; a program starts out in one of them.
        if (entry->Processor.GroupMask[0].Group == 0)
            cores.push_back({entry->Processor.EfficiencyClass, entry->Processor.GroupMask[0].Mask});
        at += entry->Size;
    }
    return cores;
}

std::vector<std::string> graphics_cards()
{
    std::vector<std::string> names;
    DISPLAY_DEVICEW device{};
    device.cb = sizeof(device);
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0) != 0; ++i)
        if (const std::string name = utf8_of(device.DeviceString);
            std::find(names.begin(), names.end(), name) == names.end())
            names.push_back(name);
    return names;
}

std::uint64_t installed_memory()
{
    MEMORYSTATUSEX state{};
    state.dwLength = sizeof(state);
    return GlobalMemoryStatusEx(&state) != 0 ? state.ullTotalPhys : 0;
}

std::string system_name()
{
    DWORD size = 0;
    wchar_t build[16]{};
    size = sizeof(build);
    RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                 L"CurrentBuildNumber", RRF_RT_REG_SZ, nullptr, build, &size);
    return _wtoi(build) >= 22000 ? "Windows 11" : "Windows 10";
}

#else

struct Core
{
    int kind = 0;
    std::uint64_t processors = 0;
};

std::int64_t number_in(const fs::path &file, std::int64_t otherwise)
{
    std::string text;
    std::int64_t number = 0;
    return read_file(file, &text) && parse_number(trim(text), &number) ? number : otherwise;
}

std::vector<Core> all_cores()
{
    std::map<std::pair<std::int64_t, std::int64_t>, Core> cores;
    const int count = std::min(static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN)), 64);
    for (int i = 0; i < count; ++i)
    {
        const fs::path folder = "/sys/devices/system/cpu/cpu" + std::to_string(i);
        Core &core = cores[{number_in(folder / "topology/physical_package_id", 0),
                            number_in(folder / "topology/core_id", i)}];
        core.kind = static_cast<int>(number_in(folder / "cpufreq/cpuinfo_max_freq", 0) / 500000);
        core.processors |= std::uint64_t{1} << i;
    }
    std::vector<Core> out;
    for (const auto &[place, core] : cores)
        out.push_back(core);
    return out;
}

std::vector<std::string> graphics_cards()
{
    // The kernel knows numbers, not names, but for Nvidia's driver. AnyPS5's report has the name.
    std::vector<std::string> names;
    std::error_code code;
    for (const fs::directory_entry &card : fs::directory_iterator("/proc/driver/nvidia/gpus", code))
    {
        std::string text;
        read_file(card.path() / "information", &text);
        for (const std::string &line : lines_of(text))
            if (line.starts_with("Model:"))
                names.emplace_back(trim(std::string_view(line).substr(6)));
    }
    return names;
}

std::uint64_t installed_memory()
{
    return static_cast<std::uint64_t>(sysconf(_SC_PHYS_PAGES)) *
           static_cast<std::uint64_t>(sysconf(_SC_PAGESIZE));
}

std::string system_name()
{
    utsname name{};
    return uname(&name) == 0 ? std::string(name.sysname) + " " + name.release : "Linux";
}

#endif

} // namespace

// Additions that wait for each other: every x86 processor does one in each clock, so their
// number is the clock itself, whatever the system says it is.
double clock_now(double seconds)
{
    using Clock = std::chrono::steady_clock;
    const Clock::time_point began = Clock::now();
    std::uint64_t value = 0;
    std::uint64_t count = 0;
    while (std::chrono::duration<double>(Clock::now() - began).count() < seconds)
        for (int i = 0; i < 1000; ++i, count += 10)
            __asm__ volatile("addq $1, %0\n\taddq $1, %0\n\taddq $1, %0\n\taddq $1, %0\n\t"
                             "addq $1, %0\n\taddq $1, %0\n\taddq $1, %0\n\taddq $1, %0\n\t"
                             "addq $1, %0\n\taddq $1, %0"
                             : "+r"(value));
    return static_cast<double>(count) /
           std::chrono::duration<double, std::nano>(Clock::now() - began).count();
}

double work_per_clock(std::string_view vendor, int family, int model)
{
    // AMD's and Intel's own figures for each generation over the one before.
    if (vendor == "AuthenticAMD")
    {
        if (family == 0x17)
            return model < 0x30 ? 0.87 : 1.0; // Zen, Zen 2
        if (family == 0x19)
            return (model >= 0x10 && model < 0x20) || model >= 0x60 ? 1.34 : 1.19; // Zen 4, Zen 3
        return family == 0x1A ? 1.56 : 0.0;                                        // Zen 5
    }
    if (vendor != "GenuineIntel" || family != 6)
        return 0.0;
    static const std::map<int, double> models = {
        {0x3C, 0.88}, {0x45, 0.88}, {0x46, 0.88},               // Haswell
        {0x3D, 0.9},  {0x47, 0.9},                              // Broadwell
        {0x4E, 0.97}, {0x5E, 0.97}, {0x55, 0.97},               // Skylake
        {0x8E, 0.97}, {0x9E, 0.97}, {0xA5, 0.97}, {0xA6, 0.97}, // and the ones that followed it
        {0x7D, 1.15}, {0x7E, 1.15}, {0xA7, 1.15},               // Ice Lake, Rocket Lake
        {0x8C, 1.18}, {0x8D, 1.18},                             // Tiger Lake
        {0x97, 1.38}, {0x9A, 1.38}, {0xB7, 1.4},                // Alder Lake, Raptor Lake
        {0xBA, 1.4},  {0xBF, 1.38}, {0xAA, 1.4},  {0xAC, 1.4},  // Meteor Lake
        {0xBD, 1.55}, {0xC5, 1.52}, {0xC6, 1.52},               // Lunar Lake, Arrow Lake
    };
    const auto found = models.find(model);
    return found != models.end() ? found->second : 0.0;
}

double graphics_speed(std::string_view name)
{
    const std::string wanted = lower(name);
    const GraphicsCard *best = nullptr;
    for (const GraphicsCard &card : kCards)
    {
        const std::size_t at = wanted.find(card.name);
        const std::size_t end = at + std::strlen(card.name);
        const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
        if (at == std::string::npos || (end < wanted.size() && letter(wanted[end])))
            continue;
        if (best == nullptr || std::strlen(card.name) > std::strlen(best->name))
            best = &card;
    }
    if (best == nullptr)
        return 0.0;
    return best->speed * (contains(wanted, "laptop") ? 0.8 : 1.0); // they get less power
}

std::uint64_t only_cores(int cores)
{
    std::vector<Core> all = all_cores();
    if (static_cast<int>(all.size()) <= cores)
        return 0;
    std::stable_sort(all.begin(), all.end(),
                     [](const Core &a, const Core &b) { return a.kind > b.kind; });
    std::uint64_t mask = 0;
    for (int i = 0; i < cores; ++i)
        mask |= all[static_cast<std::size_t>(i)].processors;
    return mask;
}

const Ps5Model *console_called(std::string_view id)
{
    for (const Ps5Model &console : kConsoles)
        if (id == console.id)
            return &console;
    return nullptr;
}

bool is_hardware(std::string_view id)
{
    return id == "pc" || console_called(id) != nullptr;
}

Pc look_at_pc()
{
    Pc pc;
    const Processor processor = look_at_processor();
    pc.system = system_name();
    pc.cpu = processor.name;
    pc.cores = static_cast<int>(all_cores().size());
    pc.threads = static_cast<int>(std::thread::hardware_concurrency());
    pc.memory = installed_memory();
    pc.gigahertz = measure_clock();
    const double known = work_per_clock(processor.vendor, processor.family, processor.model);
    pc.cpu_known = known > 0.0;
    pc.per_clock = pc.cpu_known ? known : 1.2;
    for (const std::string &name : graphics_cards())
        if (const double speed = graphics_speed(name); pc.gpu.empty() || speed > pc.gpu_speed)
        {
            pc.gpu = name;
            pc.gpu_speed = speed;
        }
    return pc;
}

} // namespace tester
