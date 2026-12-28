// ORION App Tester - A small test harness for the tester's own tests.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
//   TEST(trim_takes_both_ends)
//   {
//       CHECK_EQUAL(trim(" a "), "a");
//   }

#pragma once

#include "base/files.hpp"

#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>

namespace tester::testing
{

struct Registration
{
    Registration(const char *file, const char *name, void (*function)());
};

// Counts a check that failed and says so. Gives back whether it held.
bool check(bool good, const char *file, int line, const std::string &what);
int failures(); // so far, of all tests

template <typename T> std::string show(const T &value)
{
    if constexpr (std::is_enum_v<T>)
        return std::to_string(static_cast<long long>(value));
    else
    {
        std::ostringstream out;
        out << std::boolalpha << value;
        return out.str();
    }
}

template <typename A, typename B>
bool check_equal(const A &is, const B &wanted, const char *file, int line, const char *what)
{
    const bool good = is == wanted;
    return check(good, file, line,
                 good ? std::string()
                      : std::string(what) + "\n      is:     " + show(is) +
                            "\n      wanted: " + show(wanted));
}

inline bool check_contains(std::string_view text, std::string_view part, const char *file, int line,
                           const char *what)
{
    const bool good = text.find(part) != std::string_view::npos;
    return check(good, file, line,
                 good ? std::string()
                      : std::string(what) + "\n      is:      " + std::string(text) +
                            "\n      without: " + std::string(part));
}

// A folder of the test's own, with a name that is hard on programs: spaces and letters
// beyond ASCII. It goes when the test ends.
class TempFolder
{
  public:
    TempFolder();
    ~TempFolder();
    TempFolder(const TempFolder &) = delete;
    TempFolder &operator=(const TempFolder &) = delete;
    const fs::path &path() const
    {
        return path_;
    }
    fs::path operator/(std::string_view name) const
    {
        return path_ / path_of(name);
    }

  private:
    fs::path path_;
};

} // namespace tester::testing

#define TEST(name)                                                                                 \
    static void test_##name();                                                                     \
    static const ::tester::testing::Registration registered_##name(__FILE__, #name, test_##name);  \
    static void test_##name()

#define CHECK(condition)                                                                           \
    ::tester::testing::check(static_cast<bool>(condition), __FILE__, __LINE__, #condition)
#define CHECK_EQUAL(is, wanted)                                                                    \
    ::tester::testing::check_equal((is), (wanted), __FILE__, __LINE__, #is)
#define CHECK_CONTAINS(text, part)                                                                 \
    ::tester::testing::check_contains((text), (part), __FILE__, __LINE__, #text)
// For what the rest of the test cannot do without.
#define REQUIRE(condition)                                                                         \
    do                                                                                             \
        if (!CHECK(condition))                                                                     \
            return;                                                                                \
    while (false)
// The condition comes first: it is what fills in the message.
#define REQUIRE_MESSAGE(condition, message)                                                        \
    do                                                                                             \
    {                                                                                              \
        const bool holds = static_cast<bool>(condition);                                           \
        if (!::tester::testing::check(holds, __FILE__, __LINE__,                                   \
                                      std::string(#condition ": ") + (message)))                   \
            return;                                                                                \
    } while (false)
