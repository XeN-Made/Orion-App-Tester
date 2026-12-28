// ORION App Tester - Where one instruction of x86-64 code ends and the next begins.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "elf/code.hpp"

namespace tester::elf
{
namespace
{

constexpr std::size_t kLongest = 15; // the processor takes no longer one

// What follows an opcode, a letter each, sixteen to a line:
//   .  nothing                         m  an operand (ModRM)
//   b  a number of one byte            M  an operand and a number of one byte
//   z  one of four, two with 66        Z  an operand and one of four (two with 66)
//   w  one of two                      j  a distance of four
//   q  one of four, eight with REX.W   a  an address of eight, four with 67
//   e  one of two and one of one       g, G  an operand, and a number if it is TEST
//   p  it is a prefix itself           r  the REX prefix
//   x  the first byte of a longer opcode
//   -  no instruction in 64-bit code
constexpr char kOne[] = "mmmmbz--mmmmbz-x"
                        "mmmmbz--mmmmbz--"
                        "mmmmbzp-mmmmbzp-"
                        "mmmmbzp-mmmmbzp-"
                        "rrrrrrrrrrrrrrrr"
                        "................"
                        "--xmppppzZbM...."
                        "bbbbbbbbbbbbbbbb"
                        "MZ-Mmmmmmmmmmmmm"
                        "..........-....."
                        "aaaa....bz......"
                        "bbbbbbbbqqqqqqqq"
                        "MMw.xxMZe.w..b-."
                        "mmmm---.mmmmmmmm"
                        "bbbbbbbbjj-b...."
                        "p.pp..gG......mm";
// The same after 0F.
constexpr char kTwo[] = "mmmm-.....-.-m.M"
                        "mmmmmmmmmmmmmmmm"
                        "mmmm----mmmmmmmm"
                        "......-.x-x-----"
                        "mmmmmmmmmmmmmmmm"
                        "mmmmmmmmmmmmmmmm"
                        "mmmmmmmmmmmmmmmm"
                        "MMMMmmm.mmmmmmmm"
                        "jjjjjjjjjjjjjjjj"
                        "mmmmmmmmmmmmmmmm"
                        "...mMm--...mMmmm"
                        "mmmmmmmmmmMmmmmm"
                        "mmMmMMMm........"
                        "mmmmmmmmmmmmmmmm"
                        "mmmmmmmmmmmmmmmm"
                        "mmmmmmmmmmmmmmmm";
static_assert(sizeof(kOne) == 257 && sizeof(kTwo) == 257);

class Reader
{
  public:
    Reader(const std::uint8_t *code, std::size_t size)
        : code_(code), size_(size < kLongest ? size : kLongest)
    {
    }

    Instruction read()
    {
        const char after = opcode();
        if (!follow(after) || at_ > size_)
            return {};
        return {at_, opcode_at_};
    }

  private:
    // 0 past the end, where follow() or read() then finds that it is too long.
    std::uint8_t next()
    {
        const std::uint8_t byte = at_ < size_ ? code_[at_] : std::uint8_t{0};
        ++at_;
        return byte;
    }

    // Reads the prefixes and the opcode, and says what follows.
    char opcode()
    {
        while (at_ < size_)
        {
            opcode_at_ = at_;
            const std::uint8_t byte = next();
            const char kind = kOne[byte];
            if (kind == 'p')
            {
                short_number_ |= byte == 0x66;
                short_address_ |= byte == 0x67;
                wide_ = false; // REX counts only right before the opcode
            }
            else if (kind == 'r')
                wide_ = (byte & 8) != 0;
            else
                return kind == 'x' ? longer(byte) : kind;
        }
        return '-';
    }

    // An opcode of more than one byte: 0F and what follows it, or one behind a VEX (C5, C4) or
    // EVEX (62) prefix, which says in a few bits what 0F, 0F 38 and 0F 3A say otherwise.
    char longer(std::uint8_t first)
    {
        std::uint8_t map = 1;
        if (first == 0xC4)
        {
            map = next() & 0x1F;
            next();
        }
        else if (first == 0xC5)
            next();
        else if (first == 0x62)
        {
            map = next() & 7;
            next();
            next();
        }
        std::uint8_t byte = next();
        if (map == 1 && kTwo[byte] == 'x' && first == 0x0F)
        {
            map = byte == 0x38 ? 2 : 3;
            byte = next();
        }
        const char kind = kTwo[byte];
        switch (map)
        {
        case 1: // behind VEX and EVEX only those with an operand, and VZEROUPPER (77)
            return first == 0x0F || kind == 'm' || kind == 'M' || byte == 0x77 ? kind : '-';
        case 2:
        case 5: // numbers of half the usual width
        case 6:
            return 'm';
        case 3:
            return 'M';
        default:
            return '-';
        }
    }

    bool follow(char kind)
    {
        const std::size_t number = short_number_ && !wide_ ? 2 : 4;
        switch (kind)
        {
        case '.':
            return true;
        case 'b':
            return skip(1);
        case 'z':
            return skip(number);
        case 'w':
            return skip(2);
        case 'j':
            return skip(4);
        case 'q':
            return skip(wide_ ? 8 : number);
        case 'a':
            return skip(short_address_ ? 4 : 8);
        case 'e':
            return skip(3);
        case 'm':
            return operand();
        case 'M':
            return operand() && skip(1);
        case 'Z':
            return operand() && skip(number);
        case 'g':
        case 'G':
        {
            const bool test = at_ < size_ && (code_[at_] & 0x30) == 0;
            return operand() && (!test || skip(kind == 'g' ? 1 : number));
        }
        default:
            return false;
        }
    }

    bool skip(std::size_t bytes)
    {
        at_ += bytes;
        return at_ <= size_;
    }

    // ModRM, and the SIB byte and the distance it asks for.
    bool operand()
    {
        const std::uint8_t byte = next();
        const int mode = byte >> 6;
        if (mode == 3)
            return at_ <= size_; // a register
        std::size_t distance = mode == 0 ? 0U : (mode == 1 ? 1U : 4U);
        const int base = (byte & 7) == 4 ? next() & 7 : byte & 7;
        if (mode == 0 && base == 5)
            distance = 4; // from here, or from nowhere
        return skip(distance);
    }

    const std::uint8_t *code_;
    std::size_t size_;
    std::size_t at_ = 0;
    std::size_t opcode_at_ = 0;
    bool short_number_ = false;
    bool short_address_ = false;
    bool wide_ = false;
};

} // namespace

Instruction read_instruction(const std::uint8_t *code, std::size_t size)
{
    return Reader(code, size).read();
}

} // namespace tester::elf
