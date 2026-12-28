// ORION App Tester - What happened during a test, in order, with the time of each thing.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/timeline.hpp"

#include <cstdio>

namespace tester
{

const char *name_of(Kind kind)
{
    switch (kind)
    {
    case Kind::test:
        return "test";
    case Kind::app:
        return "app";
    case Kind::helper:
        return "helper";
    case Kind::title:
        return "game";
    case Kind::web:
        return "web";
    case Kind::notice:
        return "message";
    case Kind::warning:
        return "warning";
    case Kind::crash:
        return "crash";
    }
    return "";
}

void Timeline::restart()
{
    const std::lock_guard lock(mutex_);
    start_ = std::chrono::steady_clock::now();
    events_.clear();
}

std::int64_t Timeline::now() const
{
    const std::lock_guard lock(mutex_);
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                                 start_)
        .count();
}

void Timeline::add(Kind kind, std::string text)
{
    const std::lock_guard lock(mutex_);
    const auto at = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start_)
                        .count();
    if (live_)
    {
        std::printf("%8.1f  %-8s %s\n", static_cast<double>(at) / 1000.0, name_of(kind),
                    text.c_str());
        std::fflush(stdout);
    }
    events_.push_back({at, kind, std::move(text)});
}

std::vector<Event> Timeline::events() const
{
    const std::lock_guard lock(mutex_);
    return events_;
}

std::size_t Timeline::size() const
{
    const std::lock_guard lock(mutex_);
    return events_.size();
}

void Timeline::show_live(bool live)
{
    const std::lock_guard lock(mutex_);
    live_ = live;
}

} // namespace tester
