// ORION App Tester - Tests: several tests at once, and which test console takes which.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.hpp"

#include "script/spread.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>

namespace tester::testing
{
namespace
{

struct Begun
{
    std::size_t test = 0;
    int console = 0;
    int beside = 0; // how many others ran when it began
};

// Runs them with a short work each, and tells in which order they began.
std::vector<Begun> spread_out(const std::vector<Place> &tests, int consoles)
{
    std::mutex mutex;
    std::vector<Begun> begun;
    int running = 0;
    spread(tests, consoles,
           [&](std::size_t test, int console)
           {
               {
                   const std::lock_guard lock(mutex);
                   begun.push_back({test, console, running++});
               }
               std::this_thread::sleep_for(std::chrono::milliseconds(5));
               const std::lock_guard lock(mutex);
               --running;
               return true;
           });
    return begun;
}

Place place(const std::string &lines)
{
    std::vector<Test> tests;
    std::vector<std::string> errors;
    parse_tests("test One\nstart\n" + lines, "a.ps5test", {}, &tests, &errors);
    for (const std::string &error : errors)
        check(false, __FILE__, __LINE__, error);
    return tests.empty() ? Place::first : place_of(tests[0]);
}

Place place_of_setting(const std::string &line)
{
    std::vector<Test> tests;
    std::vector<std::string> errors;
    check(parse_tests("test One\n" + line + "\nstart\n", "a.ps5test", {}, &tests, &errors),
          __FILE__, __LINE__, line);
    return tests.empty() ? Place::first : place_of(tests[0]);
}

} // namespace

TEST(begins_every_test_once)
{
    using enum Place;
    const std::vector<Place> tests = {anywhere, first, anywhere, alone, first,
                                      anywhere, alone, anywhere, first, anywhere};
    for (const int consoles : {1, 2, 3, 16})
    {
        const std::vector<Begun> begun = spread_out(tests, consoles);
        std::set<std::size_t> which;
        for (const Begun &each : begun)
            which.insert(each.test);
        CHECK_EQUAL(begun.size(), tests.size());
        CHECK_EQUAL(which.size(), tests.size());
    }
    CHECK(spread_out({}, 3).empty());
}

TEST(keeps_to_the_order_on_one_console)
{
    using enum Place;
    std::size_t next = 0;
    for (const Begun &each : spread_out({alone, anywhere, first, anywhere, alone}, 1))
    {
        CHECK_EQUAL(each.test, next++);
        CHECK_EQUAL(each.console, 1);
        CHECK_EQUAL(each.beside, 0);
    }
}

TEST(runs_tests_at_the_same_time)
{
    // Each ends only when all three have begun, or after a time that is long enough for any PC.
    std::atomic<int> begun = 0;
    std::atomic<int> met = 0;
    spread(std::vector<Place>(3, Place::anywhere), 3,
           [&](std::size_t, int)
           {
               ++begun;
               for (int i = 0; i < 2000 && begun < 3; ++i)
                   std::this_thread::sleep_for(std::chrono::milliseconds(10));
               met += begun == 3 ? 1 : 0;
               return true;
           });
    CHECK_EQUAL(met.load(), 3);
}

TEST(gives_a_test_the_place_it_needs)
{
    using enum Place;
    const std::vector<Place> tests = {anywhere, alone, anywhere, first,    anywhere,
                                      anywhere, first, alone,    anywhere, anywhere};
    const std::vector<Begun> begun = spread_out(tests, 3);
    REQUIRE(begun.size() == tests.size());
    for (std::size_t i = 0; i < begun.size(); ++i)
    {
        const Place wanted = tests[begun[i].test];
        CHECK(wanted == anywhere || begun[i].console == 1);
        CHECK(wanted != alone || begun[i].beside == 0);
        CHECK_EQUAL(wanted == alone, i >= begun.size() - 2); // these come last
    }
}

TEST(begins_nothing_more_when_told_to_stop)
{
    for (const int consoles : {1, 3})
    {
        std::atomic<int> begun = 0;
        spread(std::vector<Place>(50, Place::anywhere), consoles,
               [&](std::size_t, int)
               {
                   ++begun;
                   return false;
               });
        CHECK(begun >= 1 && begun <= consoles);
    }
}

TEST(passes_on_what_goes_wrong_in_a_test)
{
    for (const int consoles : {1, 3})
    {
        std::string what;
        try
        {
            spread(std::vector<Place>(9, Place::anywhere), consoles,
                   [](std::size_t test, int) -> bool
                   {
                       if (test == 2)
                           throw std::runtime_error("the disk is gone");
                       return true;
                   });
        }
        catch (const std::exception &trouble)
        {
            what = trouble.what();
        }
        CHECK_EQUAL(what, "the disk is gone");
    }
}

TEST(knows_the_place_of_a_test)
{
    CHECK(place("press cross\nserve 8080 /version 1.2") == Place::anywhere);
    // What names the first console's address is for that one.
    CHECK(place("write /data/server.txt http://127.0.0.1:8080") == Place::first);
    CHECK(place("write /data/server.txt\n    url = http://LocalHost:8080") == Place::first);
    CHECK(place("expect file /data/server.txt contains 127.0.0.1") == Place::first);
    CHECK(place_of_setting("set SOME_SERVER 127.0.0.1") == Place::first);
    CHECK(place("write /data/server.txt http://127.0.0.12:8080") == Place::anywhere);
    CHECK(place("write /data/server.txt 127.0.0.12, 127.0.0.1") == Place::first);
    CHECK(place_of_setting("loader off") == Place::anywhere);
    // What another test would change, or be in the way of.
    CHECK(place("expect speed 50") == Place::alone);
    CHECK(place("write /data/a.txt 127.0.0.1\nexpect speed 50 for 3s") == Place::alone);
    CHECK(place_of_setting("network open") == Place::alone);
    CHECK(place_of_setting("alone") == Place::alone);
}

} // namespace tester::testing
