// ORION App Tester - Several tests at once: which test console takes which test, and when.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "script/spread.hpp"

#include "base/net.hpp"
#include "base/text.hpp"

#include <algorithm>
#include <exception>
#include <mutex>
#include <string>
#include <thread>

namespace tester
{
namespace
{

// "127.0.0.1" and "localhost", but not "127.0.0.12".
bool names_the_first(const std::string &text)
{
    if (contains(lower(text), "localhost"))
        return true;
    const std::string address = show_address(kThisPc);
    for (std::size_t at = text.find(address); at != std::string::npos; at = text.find(address, at))
    {
        at += address.size();
        if (at == text.size() || text[at] < '0' || text[at] > '9')
            return true;
    }
    return false;
}

} // namespace

Place place_of(const Test &test)
{
    // How fast the app is depends on what else the PC does. A port that is open to the network
    // is the same one for all test consoles.
    if (test.alone || test.open_network ||
        std::any_of(test.steps.begin(), test.steps.end(),
                    [](const Step &step) { return step.thing == Thing::speed; }))
        return Place::alone;
    const bool first =
        std::any_of(test.steps.begin(), test.steps.end(), [](const Step &step)
                    { return names_the_first(step.source) || names_the_first(step.text); }) ||
        std::any_of(test.variables.begin(), test.variables.end(),
                    [](const auto &variable) { return names_the_first(variable.second); });
    return first ? Place::first : Place::anywhere;
}

void spread(const std::vector<Place> &tests, int consoles,
            const std::function<bool(std::size_t test, int console)> &work)
{
    if (consoles < 2)
    {
        std::size_t next = 0;
        while (next < tests.size() && work(next, 1))
            ++next;
        return;
    }
    std::mutex mutex; // everything below
    std::vector<bool> begun(tests.size());
    bool stopped = false;
    std::exception_ptr trouble;

    const auto take = [&](const std::vector<Place> &places, std::size_t *test)
    {
        const std::lock_guard lock(mutex);
        for (const Place place : places)
            for (std::size_t i = 0; i < tests.size() && !stopped; ++i)
                if (!begun[i] && tests[i] == place)
                {
                    begun[i] = true;
                    *test = i;
                    return true;
                }
        return false;
    };
    const auto run = [&](int console, const std::vector<Place> &places)
    {
        for (std::size_t test = 0; take(places, &test);)
        {
            bool more = false;
            std::exception_ptr thrown;
            try
            {
                more = work(test, console);
            }
            catch (...) // it would end the program if it left a thread
            {
                thrown = std::current_exception();
            }
            const std::lock_guard lock(mutex);
            stopped = stopped || !more;
            if (thrown != nullptr)
                trouble = thrown;
        }
    };

    {
        std::vector<std::jthread> others;
        for (int console = 2; console <= consoles; ++console)
            others.emplace_back(run, console, std::vector{Place::anywhere});
        // What only the first one can do is not left for the end, when the others are idle.
        run(1, {Place::first, Place::anywhere});
    }
    run(1, {Place::alone});
    if (trouble != nullptr)
        std::rethrow_exception(trouble);
}

} // namespace tester
