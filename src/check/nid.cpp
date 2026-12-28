// ORION App Tester - The console's names for functions.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "check/nid.hpp"

#include <array>
#include <bit>
#include <cstdint>

namespace tester
{
namespace
{

std::array<std::uint8_t, 20> sha1(std::string message)
{
    const std::uint64_t bits = message.size() * 8;
    message += '\x80';
    while (message.size() % 64 != 56)
        message += '\0';
    for (int shift = 56; shift >= 0; shift -= 8)
        message += static_cast<char>((bits >> shift) & 0xFF);
    std::uint32_t state[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    for (std::size_t block = 0; block < message.size(); block += 64)
    {
        std::uint32_t words[80];
        for (std::size_t i = 0; i < 16; ++i)
        {
            words[i] = 0;
            for (std::size_t j = 0; j < 4; ++j)
                words[i] = (words[i] << 8) | static_cast<std::uint8_t>(message[block + i * 4 + j]);
        }
        for (std::size_t i = 16; i < 80; ++i)
            words[i] = std::rotl(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);
        auto [a, b, c, d, e] = state;
        for (std::size_t i = 0; i < 80; ++i)
        {
            const std::uint32_t mix = i < 20   ? ((b & c) | (~b & d)) + 0x5A827999
                                      : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1
                                      : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC
                                               : (b ^ c ^ d) + 0xCA62C1D6;
            const std::uint32_t next = std::rotl(a, 5) + mix + e + words[i];
            e = d;
            d = c;
            c = std::rotl(b, 30);
            b = a;
            a = next;
        }
        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
    }
    std::array<std::uint8_t, 20> out{};
    for (std::size_t i = 0; i < 20; ++i)
        out[i] = static_cast<std::uint8_t>(state[i / 4] >> (24 - 8 * (i % 4)));
    return out;
}

} // namespace

std::string nid_of(std::string_view function)
{
    static constexpr std::uint8_t kSalt[] = {0x51, 0x8D, 0x64, 0xA6, 0x35, 0xDE, 0xD8, 0xC1,
                                             0xE6, 0xB0, 0x39, 0xB1, 0xC3, 0xE5, 0x52, 0x30};
    static constexpr char kLetters[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-";
    std::string salted(function);
    for (const std::uint8_t byte : kSalt)
        salted += static_cast<char>(byte);
    const std::array<std::uint8_t, 20> hash = sha1(salted);
    std::uint64_t value = 0;
    for (std::size_t i = 8; i-- > 0;)
        value = (value << 8) | hash[i];
    std::string out;
    for (int shift = 58; shift > 0; shift -= 6)
        out += kLetters[(value >> shift) & 63];
    out += kLetters[(value & 15) << 2];
    return out;
}

} // namespace tester
