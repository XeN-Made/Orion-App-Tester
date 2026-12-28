// ORION App Tester - Small text helpers: trimming, times, sizes, escaping.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/text.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace tester
{
namespace
{

bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// The number at the start of text and what follows it, trimmed.
bool number_and_unit(std::string_view text, double *number, std::string *unit)
{
    text = trim(text);
    std::size_t end = 0;
    bool digits = false;
    while (end < text.size() && ((text[end] >= '0' && text[end] <= '9') || text[end] == '.'))
    {
        digits = digits || text[end] != '.';
        ++end;
    }
    if (!digits)
        return false;
    *number = std::strtod(std::string(text.substr(0, end)).c_str(), nullptr);
    *unit = lower(trim(text.substr(end)));
    return true;
}

} // namespace

std::string_view trim(std::string_view text)
{
    while (!text.empty() && is_space(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && is_space(text.back()))
        text.remove_suffix(1);
    return text;
}

std::string lower(std::string_view text)
{
    std::string out(text);
    for (char &c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return out;
}

std::vector<std::string> split(std::string_view text, char separator)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true)
    {
        const std::size_t at = text.find(separator, start);
        parts.emplace_back(text.substr(start, at == std::string_view::npos ? at : at - start));
        if (at == std::string_view::npos)
            return parts;
        start = at + 1;
    }
}

std::string replace_all(std::string text, std::string_view from, std::string_view to)
{
    if (from.empty())
        return text;
    for (std::size_t at = text.find(from); at != std::string::npos;
         at = text.find(from, at + to.size()))
        text.replace(at, from.size(), to);
    return text;
}

bool contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

std::vector<std::string> lines_of(std::string_view text)
{
    std::vector<std::string> lines;
    while (!text.empty())
    {
        const std::size_t at = text.find('\n');
        std::string_view line = text.substr(0, at);
        if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1);
        lines.emplace_back(line);
        if (at == std::string_view::npos)
            break;
        text.remove_prefix(at + 1);
    }
    return lines;
}

std::string format(const char *pattern, ...)
{
    va_list arguments;
    va_start(arguments, pattern);
    va_list again;
    va_copy(again, arguments);
    const int length = std::vsnprintf(nullptr, 0, pattern, arguments);
    va_end(arguments);
    std::string out(length > 0 ? static_cast<std::size_t>(length) : 0, '\0');
    if (length > 0)
        std::vsnprintf(out.data(), out.size() + 1, pattern, again);
    va_end(again);
    return out;
}

bool parse_duration(std::string_view text, std::int64_t *milliseconds)
{
    double number = 0.0;
    std::string unit;
    if (!number_and_unit(text, &number, &unit))
        return false;
    double scale = 0.0;
    if (unit == "ms")
        scale = 1.0;
    else if (unit == "s" || unit == "sec" || unit == "second" || unit == "seconds")
        scale = 1000.0;
    else if (unit == "m" || unit == "min" || unit == "minute" || unit == "minutes")
        scale = 60.0 * 1000.0;
    else if (unit == "h" || unit == "hour" || unit == "hours")
        scale = 3600.0 * 1000.0;
    else
        return false;
    *milliseconds = std::llround(number * scale);
    return true;
}

std::string show_duration(std::int64_t milliseconds)
{
    if (milliseconds < 1000)
        return format("%lld ms", static_cast<long long>(milliseconds));
    if (milliseconds < 60 * 1000)
        return format("%.1f s", static_cast<double>(milliseconds) / 1000.0);
    const long long seconds = (milliseconds + 500) / 1000;
    if (seconds < 3600)
        return format("%lld min %lld s", seconds / 60, seconds % 60);
    return format("%lld h %lld min", seconds / 3600, seconds / 60 % 60);
}

std::string plain_blanks(std::string_view text)
{
    std::string out;
    for (const char c : text)
        if (c != ' ' && c != '\t')
            out += c;
        else if (out.empty() || out.back() != ' ')
            out += ' ';
    return out;
}

bool parse_size(std::string_view text, std::uint64_t *bytes)
{
    double number = 0.0;
    std::string unit;
    if (!number_and_unit(text, &number, &unit))
        return false;
    double scale = 0.0;
    if (unit == "b" || unit == "byte" || unit == "bytes")
        scale = 1.0;
    else if (unit == "kb")
        scale = 1e3;
    else if (unit == "mb")
        scale = 1e6;
    else if (unit == "gb")
        scale = 1e9;
    else if (unit == "tb")
        scale = 1e12;
    else
        return false;
    *bytes = static_cast<std::uint64_t>(std::llround(number * scale));
    return true;
}

std::string show_size(std::uint64_t bytes)
{
    const double value = static_cast<double>(bytes);
    if (value >= 1e12)
        return format("%.2f TB", value / 1e12);
    if (value >= 1e9)
        return format("%.1f GB", value / 1e9);
    if (value >= 1e6)
        return format("%.1f MB", value / 1e6);
    if (value >= 1e3)
        return format("%.1f KB", value / 1e3);
    return format("%llu bytes", static_cast<unsigned long long>(bytes));
}

bool parse_number(std::string_view text, std::int64_t *number)
{
    const std::string copy(trim(text));
    if (copy.empty())
        return false;
    char *end = nullptr;
    const long long value = std::strtoll(copy.c_str(), &end, 0);
    if (end == nullptr || *end != '\0')
        return false;
    *number = value;
    return true;
}

std::string base64(std::string_view bytes)
{
    constexpr char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); i += 3)
    {
        unsigned group = 0;
        for (std::size_t k = 0; k < 3; ++k)
            group = (group << 8) |
                    (i + k < bytes.size() ? static_cast<unsigned char>(bytes[i + k]) : 0u);
        for (std::size_t k = 0; k < 4; ++k)
            out += i + k <= bytes.size() ? kLetters[(group >> (18 - 6 * k)) & 63] : '=';
    }
    return out;
}

std::string html_escape(std::string_view text)
{
    std::string out;
    out.reserve(text.size() + text.size() / 8);
    for (const char c : text)
    {
        if (c == '&')
            out += "&amp;";
        else if (c == '<')
            out += "&lt;";
        else if (c == '>')
            out += "&gt;";
        else if (c == '"')
            out += "&quot;";
        else if (c == '\'')
            out += "&#39;";
        else if (static_cast<unsigned char>(c) < 0x20 && c != '\n' && c != '\t')
            out += "\xEF\xBF\xBD"; // a control character shows as the replacement mark
        else
            out += c;
    }
    return out;
}

std::string escape_field(std::string_view text)
{
    std::string out;
    for (const char c : text)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == '%')
            out += format("%%%02X", static_cast<unsigned>(static_cast<unsigned char>(c)));
        else
            out += c;
    }
    return out;
}

std::string unescape_field(std::string_view text)
{
    const auto digit = [](char c) -> int
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        return -1;
    };
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '%' && i + 2 < text.size() && digit(text[i + 1]) >= 0 &&
            digit(text[i + 2]) >= 0)
        {
            out += static_cast<char>(digit(text[i + 1]) * 16 + digit(text[i + 2]));
            i += 2;
        }
        else
            out += text[i];
    }
    return out;
}

std::string file_name_for(std::string_view text)
{
    std::string out;
    for (const char c : text)
    {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        if (plain)
            out += c;
        else if (!out.empty() && out.back() != '-')
            out += '-';
    }
    // No name may end in a dot on Windows, and an empty one names nothing.
    while (!out.empty() && (out.back() == '-' || out.back() == '.'))
        out.pop_back();
    if (out.size() > 80)
        out.resize(80);
    return out.empty() ? std::string("unnamed") : out;
}

} // namespace tester
