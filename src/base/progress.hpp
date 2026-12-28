// ORION App Tester - How far something that takes a while has got.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "base/text.hpp"

#include <algorithm>
#include <functional>
#include <string>
#include <utility>

namespace tester
{

// Says "Unpacking x.zip: 35 %", a line for each step of one per cent. A terminal shows them in one
// place, and the browser page as a bar.
class Progress
{
  public:
    Progress(std::string what, std::function<void(const std::string &)> say)
        : what_(std::move(what)), say_(std::move(say))
    {
    }

    void at(double part)
    {
        const int now = std::clamp(static_cast<int>(part * 100.0), 0, 100);
        if (now == last_)
            return;
        last_ = now;
        say_(what_ + format(": %d %%", now));
    }

  private:
    std::string what_;
    std::function<void(const std::string &)> say_;
    int last_ = -1;
};

// Takes such a line apart. False for any other.
inline bool read_progress(const std::string &line, std::string *what, int *percent)
{
    const std::size_t at = line.rfind(": ");
    std::int64_t number = 0;
    if (at == std::string::npos || !line.ends_with(" %") || line.size() < at + 5 ||
        !parse_number(line.substr(at + 2, line.size() - at - 4), &number) || number < 0 ||
        number > 100)
        return false;
    *what = line.substr(0, at);
    *percent = static_cast<int>(number);
    return true;
}

} // namespace tester
