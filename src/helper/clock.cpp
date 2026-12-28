// ORION App Tester - Time for helper programs.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "helper/world.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <thread>

namespace tester::helper
{
namespace
{

using namespace bsd;

std::atomic<std::int64_t> g_moved{0}; // how far rest mode has moved the wall clock on

constexpr std::int64_t kSecond = 1000000000;

CONSOLE int c_clock_gettime(int clock, Timespec *out)
{
    // The kinds that count from 1970: realtime (0), its precise, fast and "second" forms.
    const bool wall = clock == kClockRealtime || clock == 9 || clock == 10 || clock == 13;
    const std::int64_t now = wall ? wall_clock() : steady_clock();
    *out = {now / kSecond, now % kSecond};
    return 0;
}

CONSOLE int c_clock_getres(int, Timespec *out)
{
    if (out != nullptr)
        *out = {0, 100};
    return 0;
}

CONSOLE int c_gettimeofday(Timeval *out, void *)
{
    const std::int64_t now = wall_clock();
    if (out != nullptr)
        *out = {now / kSecond, now % kSecond / 1000};
    return 0;
}

CONSOLE std::int64_t c_time(std::int64_t *out)
{
    const std::int64_t now = wall_clock() / kSecond;
    if (out != nullptr)
        *out = now;
    return now;
}

CONSOLE double c_difftime(std::int64_t later, std::int64_t earlier)
{
    return static_cast<double>(later - earlier);
}

CONSOLE std::int64_t c_clock()
{
    // FreeBSD counts 128 a second.
    return static_cast<std::int64_t>(static_cast<double>(std::clock()) / CLOCKS_PER_SEC * 128.0);
}

CONSOLE int c_nanosleep(const Timespec *wanted, Timespec *left)
{
    sleep_for(wanted->seconds * kSecond + wanted->nanoseconds);
    if (left != nullptr)
        *left = {};
    return 0;
}

CONSOLE int c_usleep(unsigned microseconds)
{
    sleep_for(std::int64_t{microseconds} * 1000);
    return 0;
}

CONSOLE unsigned c_sleep(unsigned seconds)
{
    sleep_for(seconds * kSecond);
    return 0;
}

// ---- Dates ----

std::int64_t seconds_of(const std::tm &date) // the date as if it were UTC
{
    std::int64_t year = date.tm_year + 1900 + date.tm_mon / 12;
    int month = date.tm_mon % 12;
    if (month < 0)
    {
        month += 12;
        --year;
    }
    const std::int64_t shifted = month < 2 ? year - 1 : year;
    const std::int64_t era = (shifted >= 0 ? shifted : shifted - 399) / 400;
    const std::int64_t of_era = shifted - era * 400;
    const std::int64_t of_year = (153 * ((month + 10) % 12) + 2) / 5;
    const std::int64_t days = era * 146097 + of_era * 365 + of_era / 4 - of_era / 100 + of_year -
                              719468 + date.tm_mday - 1;
    return days * 86400 + date.tm_hour * std::int64_t{3600} + date.tm_min * std::int64_t{60} +
           date.tm_sec;
}

std::tm to_pc(const Tm &date)
{
    std::tm out{};
    out.tm_sec = date.second;
    out.tm_min = date.minute;
    out.tm_hour = date.hour;
    out.tm_mday = date.day;
    out.tm_mon = date.month;
    out.tm_year = date.year;
    out.tm_wday = date.weekday;
    out.tm_yday = date.yearday;
    out.tm_isdst = date.summer;
    return out;
}

Tm *date_of(const std::int64_t *seconds, Tm *out, bool local)
{
    const auto time = static_cast<std::time_t>(*seconds);
    std::tm date{};
#ifdef _WIN32
    const bool ok = (local ? localtime_s(&date, &time) : gmtime_s(&date, &time)) == 0;
#else
    const bool ok = (local ? localtime_r(&time, &date) : gmtime_r(&time, &date)) != nullptr;
#endif
    if (!ok)
    {
        fail(kEinval);
        return nullptr;
    }
    *out = Tm{date.tm_sec,          date.tm_min,  date.tm_hour, date.tm_mday,  date.tm_mon,
              date.tm_year,         date.tm_wday, date.tm_yday, date.tm_isdst, 0,
              local ? "LOC" : "UTC"};
    out->offset = local ? seconds_of(date) - *seconds : 0;
    return out;
}

CONSOLE Tm *c_localtime_r(const std::int64_t *seconds, Tm *out)
{
    return date_of(seconds, out, true);
}

CONSOLE Tm *c_gmtime_r(const std::int64_t *seconds, Tm *out)
{
    return date_of(seconds, out, false);
}

CONSOLE Tm *c_localtime(const std::int64_t *seconds)
{
    static thread_local Tm date;
    return date_of(seconds, &date, true);
}

CONSOLE Tm *c_gmtime(const std::int64_t *seconds)
{
    static thread_local Tm date;
    return date_of(seconds, &date, false);
}

CONSOLE std::int64_t c_mktime(Tm *date)
{
    std::tm own = to_pc(*date);
    const auto seconds = static_cast<std::int64_t>(std::mktime(&own));
    if (seconds != -1)
        date_of(&seconds, date, true); // it also puts the fields into their ranges
    return seconds;
}

CONSOLE std::int64_t c_timegm(Tm *date)
{
    const std::int64_t seconds = seconds_of(to_pc(*date));
    date_of(&seconds, date, false);
    return seconds;
}

CONSOLE std::uint64_t c_strftime(char *out, std::uint64_t size, const char *format, const Tm *date)
{
    const std::tm own = to_pc(*date);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-nonliteral"
    return std::strftime(out, size, format, &own);
#pragma clang diagnostic pop
}

} // namespace

std::int64_t wall_clock()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count() + g_moved;
}

std::int64_t steady_clock()
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

void move_clock(std::int64_t nanoseconds)
{
    g_moved += nanoseconds;
}

void sleep_for(std::int64_t nanoseconds)
{
    constexpr std::int64_t kHour = 3600 * kSecond; // in pieces no clock can overflow
    for (; nanoseconds > 0; nanoseconds -= std::min(nanoseconds, kHour))
        std::this_thread::sleep_for(std::chrono::nanoseconds(std::min(nanoseconds, kHour)));
}

void add_clock(Table *table)
{
    table->add("clock_gettime", c_clock_gettime);
    table->add("system call 232", c_clock_gettime);
    table->add("clock_getres", c_clock_getres);
    table->add("sceKernelClockGettime", c_clock_gettime);
    table->add("gettimeofday", c_gettimeofday);
    table->add("sceKernelGettimeofday", c_gettimeofday);
    table->add("time", c_time);
    table->add("difftime", c_difftime);
    table->add("clock", c_clock);
    table->add("nanosleep", c_nanosleep);
    table->add("_nanosleep", c_nanosleep);
    table->add("sceKernelNanosleep", c_nanosleep);
    table->add("usleep", c_usleep);
    table->add("sceKernelUsleep", c_usleep);
    table->add("sleep", c_sleep);
    table->add("sceKernelSleep", c_sleep);
    table->add("localtime", c_localtime);
    table->add("localtime_r", c_localtime_r);
    table->add("localtime_s", c_localtime_r); // the C standard's: time, then where to put it
    table->add("gmtime", c_gmtime);
    table->add("gmtime_r", c_gmtime_r);
    table->add("gmtime_s", c_gmtime_r);
    table->add("mktime", c_mktime);
    table->add("timegm", c_timegm);
    table->add("strftime", c_strftime);
}

} // namespace tester::helper
