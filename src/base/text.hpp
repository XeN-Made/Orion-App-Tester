// ORION App Tester - Small text helpers: trimming, times, sizes, escaping.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tester
{

std::string_view trim(std::string_view text);
std::string lower(std::string_view text);
std::vector<std::string> split(std::string_view text, char separator);
std::string replace_all(std::string text, std::string_view from, std::string_view to);
bool contains(std::string_view text, std::string_view part);
// Lines, without their ends; a last line without an end counts.
std::vector<std::string> lines_of(std::string_view text);

// printf into a std::string.
std::string format(const char *pattern, ...) __attribute__((format(printf, 1, 2)));

// "500ms", "2s", "1.5 s", "3m", "1h": to milliseconds. A bare number is refused.
bool parse_duration(std::string_view text, std::int64_t *milliseconds);
// "350 ms", "4.2 s", "3 min 5 s", "8 h 0 min"
std::string show_duration(std::int64_t milliseconds);

// "64GB", "1.5 TB", "300 MB", "12 bytes": to bytes, in the units drives are sold in (1000s).
bool parse_size(std::string_view text, std::uint64_t *bytes);
std::string show_size(std::uint64_t bytes);

bool parse_number(std::string_view text, std::int64_t *number);

// Every run of spaces and tabs as one space.
std::string plain_blanks(std::string_view text);

std::string base64(std::string_view bytes);

std::string html_escape(std::string_view text);

// One field of a tab-separated line: tabs, line ends and '%' become %XX.
std::string escape_field(std::string_view text);
std::string unescape_field(std::string_view text);

// A name that is safe as a file name on every system.
std::string file_name_for(std::string_view text);

} // namespace tester
