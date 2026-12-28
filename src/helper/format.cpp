// ORION App Tester - printf and scanf as a helper program calls them.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "helper/format.hpp"

#include "base/text.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace tester::helper
{
namespace
{

enum class Length : unsigned char
{
    none,
    tiny,  // hh
    small, // h
    wide,  // l, ll, z, j, t: all 64 bits on the console
    extra, // L
};

Length read_length(const char **at)
{
    const char *p = *at;
    Length length = Length::none;
    if (p[0] == 'h' && p[1] == 'h')
    {
        length = Length::tiny;
        p += 2;
    }
    else if (*p == 'h')
    {
        length = Length::small;
        ++p;
    }
    else if (p[0] == 'l' && p[1] == 'l')
    {
        length = Length::wide;
        p += 2;
    }
    else if (*p == 'l' || *p == 'z' || *p == 'j' || *p == 't' || *p == 'q')
    {
        length = Length::wide;
        ++p;
    }
    else if (*p == 'L')
    {
        length = Length::extra;
        ++p;
    }
    *at = p;
    return length;
}

// Text of the console's 32-bit wide characters, as UTF-8.
std::string narrow(const std::uint32_t *text)
{
    std::string out;
    for (; *text != 0; ++text)
    {
        const std::uint32_t c = *text;
        if (c < 0x80)
            out += static_cast<char>(c);
        else if (c < 0x800)
        {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 63));
        }
        else if (c < 0x10000)
        {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 63));
            out += static_cast<char>(0x80 | (c & 63));
        }
        else
        {
            out += static_cast<char>(0xF0 | ((c >> 18) & 7));
            out += static_cast<char>(0x80 | ((c >> 12) & 63));
            out += static_cast<char>(0x80 | ((c >> 6) & 63));
            out += static_cast<char>(0x80 | (c & 63));
        }
    }
    return out;
}

} // namespace

std::uint64_t Arguments::integer()
{
    std::uint64_t value = 0;
    if (general_offset < 48)
    {
        std::memcpy(&value, saved + general_offset, sizeof(value));
        general_offset += 8;
        return value;
    }
    std::memcpy(&value, stack, sizeof(value));
    stack += 8;
    return value;
}

double Arguments::real()
{
    double value = 0.0;
    if (float_offset < 176)
    {
        std::memcpy(&value, saved + float_offset, sizeof(value));
        float_offset += 16;
        return value;
    }
    std::memcpy(&value, stack, sizeof(value));
    stack += 8;
    return value;
}

double Arguments::long_real()
{
    // Always on the stack, 16 bytes at a place that divides by 16: a 64-bit
    // mantissa, then the exponent and the sign.
    const auto place = (reinterpret_cast<std::uintptr_t>(stack) + 15) & ~std::uintptr_t{15};
    stack = reinterpret_cast<const std::uint8_t *>(place) + 16;
    std::uint64_t mantissa = 0;
    std::uint16_t top = 0;
    std::memcpy(&mantissa, reinterpret_cast<const void *>(place), sizeof(mantissa));
    std::memcpy(&top, reinterpret_cast<const void *>(place + 8), sizeof(top));
    const int exponent = top & 0x7FFF;
    double value = 0.0;
    if (exponent == 0x7FFF)
        value = (mantissa << 1) == 0 ? HUGE_VAL : std::nan("");
    else
        value = std::ldexp(static_cast<double>(mantissa), exponent - 16383 - 63);
    return (top & 0x8000) != 0 ? -value : value;
}

std::string print(const char *format, Arguments &arguments)
{
    std::string out;
    if (format == nullptr)
        return out;
    for (const char *p = format; *p != '\0';)
    {
        if (*p != '%')
        {
            out += *p++;
            continue;
        }
        const char *const start = p++;
        std::string flags;
        while (*p != '\0' && std::strchr("-+ #0'", *p) != nullptr)
        {
            if (*p != '\'') // thousands: this system's locale has none
                flags += *p;
            ++p;
        }
        int width = -1;
        if (*p == '*')
        {
            width = static_cast<int>(arguments.integer());
            if (width < 0)
            {
                flags += '-';
                width = width == INT32_MIN ? 0 : -width;
            }
            ++p;
        }
        else
            while (*p >= '0' && *p <= '9')
                width = (width < 0 ? 0 : width) * 10 + (*p++ - '0');
        int precision = -1;
        if (*p == '.')
        {
            ++p;
            precision = 0;
            if (*p == '*')
            {
                precision = static_cast<int>(arguments.integer()); // below 0: as if not given
                ++p;
            }
            else
                while (*p >= '0' && *p <= '9')
                    precision = precision * 10 + (*p++ - '0');
        }
        const Length length = read_length(&p);
        const char kind = *p;
        if (kind == '\0')
        {
            out += start; // a '%' left open at the end
            break;
        }
        ++p;
        // Wider than any real use, and far from what would exhaust the PC.
        width = width > (1 << 20) ? (1 << 20) : width;
        precision = precision > (1 << 20) ? (1 << 20) : precision;
        std::string piece = "%" + flags + (width >= 0 ? std::to_string(width) : "") +
                            (precision >= 0 ? "." + std::to_string(precision) : "");
        const auto padded = [&](const std::string &text)
        {
            const std::size_t fill = width > static_cast<int>(text.size())
                                         ? static_cast<std::size_t>(width) - text.size()
                                         : 0;
            const bool left = flags.find('-') != std::string::npos;
            return left ? text + std::string(fill, ' ') : std::string(fill, ' ') + text;
        };
        switch (kind)
        {
        case '%':
            out += '%';
            break;
        case 'd':
        case 'i':
        {
            const std::uint64_t raw = arguments.integer();
            long long value = static_cast<std::int32_t>(raw);
            if (length == Length::wide)
                value = static_cast<long long>(raw);
            else if (length == Length::small)
                value = static_cast<std::int16_t>(raw);
            else if (length == Length::tiny)
                value = static_cast<std::int8_t>(raw);
            piece += "lld";
            char text[128];
            const int size = std::snprintf(text, sizeof(text), piece.c_str(), value);
            if (size >= 0 && size < static_cast<int>(sizeof(text)))
                out.append(text, static_cast<std::size_t>(size));
            else
            {
                std::string longer(static_cast<std::size_t>(size), '\0');
                std::snprintf(longer.data(), longer.size() + 1, piece.c_str(), value);
                out += longer;
            }
            break;
        }
        case 'u':
        case 'x':
        case 'X':
        case 'o':
        case 'p':
        {
            const std::uint64_t raw = arguments.integer();
            unsigned long long value = static_cast<std::uint32_t>(raw);
            if (length == Length::wide || kind == 'p')
                value = raw;
            else if (length == Length::small)
                value = static_cast<std::uint16_t>(raw);
            else if (length == Length::tiny)
                value = static_cast<std::uint8_t>(raw);
            if (kind == 'p')
            {
                out += padded(tester::format("0x%llx", value));
                break;
            }
            piece += "ll";
            piece += kind;
            std::string text(
                static_cast<std::size_t>(std::snprintf(nullptr, 0, piece.c_str(), value)), '\0');
            std::snprintf(text.data(), text.size() + 1, piece.c_str(), value);
            out += text;
            break;
        }
        case 'c':
            out += padded(std::string(1, static_cast<char>(arguments.integer())));
            break;
        case 's':
        case 'S':
        {
            const auto address = static_cast<std::uintptr_t>(arguments.integer());
            std::string text = "(null)";
            if (address != 0 && (length == Length::wide || kind == 'S'))
                text = narrow(reinterpret_cast<const std::uint32_t *>(address));
            else if (address != 0)
            {
                // With a precision the text may have no end of its own.
                const char *from = reinterpret_cast<const char *>(address);
                std::size_t size = 0;
                while ((precision < 0 || size < static_cast<std::size_t>(precision)) &&
                       from[size] != '\0')
                    ++size;
                text.assign(from, size);
            }
            if (precision >= 0 && text.size() > static_cast<std::size_t>(precision))
                text.resize(static_cast<std::size_t>(precision));
            out += padded(text);
            break;
        }
        case 'f':
        case 'F':
        case 'e':
        case 'E':
        case 'g':
        case 'G':
        case 'a':
        case 'A':
        {
            const double value = length == Length::extra ? arguments.long_real() : arguments.real();
            piece += kind;
            std::string text(
                static_cast<std::size_t>(std::snprintf(nullptr, 0, piece.c_str(), value)), '\0');
            std::snprintf(text.data(), text.size() + 1, piece.c_str(), value);
            out += text;
            break;
        }
        case 'n':
        {
            const auto address = static_cast<std::uintptr_t>(arguments.integer());
            if (length == Length::wide)
                *reinterpret_cast<std::int64_t *>(address) = static_cast<std::int64_t>(out.size());
            else
                *reinterpret_cast<std::int32_t *>(address) = static_cast<std::int32_t>(out.size());
            break;
        }
        default:
            out.append(start,
                       static_cast<std::size_t>(p - start)); // not a conversion: as it stands
            break;
        }
    }
    return out;
}

int scan(const char *text, const char *format, Arguments &arguments)
{
    // Every argument is an address, so the PC's sscanf can do the work once the
    // sizes in the format are spelled the PC's way: "long" there may be 32 bits.
    std::string own;
    int wanted = 0;
    for (const char *p = format; *p != '\0';)
    {
        own += *p;
        if (*p++ != '%')
            continue;
        if (*p == '%')
        {
            own += *p++;
            continue;
        }
        const bool skipped = *p == '*';
        while (*p == '*' || (*p >= '0' && *p <= '9'))
            own += *p++;
        const Length length = read_length(&p);
        const bool real = *p != '\0' && std::strchr("fFeEgGaA", *p) != nullptr;
        if (length == Length::wide)
            own += real ? "l" : "ll";
        else if (length == Length::small)
            own += "h";
        else if (length == Length::tiny)
            own += "hh";
        if (*p == '[')
        {
            own += *p++;
            if (*p == '^')
                own += *p++;
            if (*p == ']')
                own += *p++;
            while (*p != '\0' && *p != ']')
                own += *p++;
        }
        if (*p != '\0')
            own += *p++;
        wanted += skipped ? 0 : 1;
    }
    void *to[16] = {};
    for (int i = 0; i < wanted && i < 16; ++i)
        to[i] = reinterpret_cast<void *>(static_cast<std::uintptr_t>(arguments.integer()));
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wformat-nonliteral"
#pragma clang diagnostic ignored "-Wformat-security"
    return std::sscanf(text, own.c_str(), to[0], to[1], to[2], to[3], to[4], to[5], to[6], to[7],
                       to[8], to[9], to[10], to[11], to[12], to[13], to[14], to[15]);
#pragma clang diagnostic pop
}

} // namespace tester::helper
