// ORION App Tester - PS5 program files: ELF, and the signed container around it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "elf/elf.hpp"

#include "base/text.hpp"

#include <algorithm>
#include <cstring>

namespace tester::elf
{
namespace
{

template <typename T> bool read_at(std::string_view bytes, std::uint64_t offset, T *value)
{
    if (offset > bytes.size() || bytes.size() - offset < sizeof(T))
        return false;
    std::memcpy(value, bytes.data() + offset, sizeof(T));
    return true;
}

bool inside(std::string_view bytes, std::uint64_t offset, std::uint64_t size)
{
    return offset <= bytes.size() && size <= bytes.size() - offset;
}

struct RawSegment
{
    std::uint32_t type, flags;
    std::uint64_t offset, address, physical, file_size, memory_size, align;
};
static_assert(sizeof(RawSegment) == 56);

struct RawSection
{
    std::uint32_t name, type;
    std::uint64_t flags, address, offset, size;
    std::uint32_t link, info;
    std::uint64_t align, entry_size;
};
static_assert(sizeof(RawSection) == 64);

struct RawSymbol
{
    std::uint32_t name;
    std::uint8_t info, other;
    std::uint16_t section;
    std::uint64_t value, size;
};
static_assert(sizeof(RawSymbol) == 24);

struct RawRelocation
{
    std::uint64_t address, info;
    std::int64_t addend;
};
static_assert(sizeof(RawRelocation) == 24);

struct Dynamic
{
    std::uint64_t strings = 0, strings_size = 0, symbols = 0, hash = 0;
    std::uint64_t relocations = 0, relocations_size = 0, plt = 0, plt_size = 0;
};

std::string string_at(std::string_view table, std::uint64_t offset)
{
    if (offset >= table.size())
        return {};
    const std::string_view rest = table.substr(offset);
    return std::string(rest.substr(0, rest.find('\0')));
}

Symbol symbol_from(const RawSymbol &raw, std::string_view names)
{
    Symbol symbol;
    symbol.name = string_at(names, raw.name);
    symbol.value = raw.value;
    symbol.size = raw.size;
    symbol.type = raw.info & 15;
    symbol.binding = raw.info >> 4;
    symbol.defined = raw.section != 0;
    return symbol;
}

} // namespace

bool is_elf(std::string_view bytes)
{
    return bytes.size() >= 64 && bytes.starts_with("\x7f"
                                                   "ELF");
}

bool is_self(std::string_view bytes)
{
    return bytes.size() >= 32 &&
           (bytes.starts_with("\x4f\x15\x3d\x1d") || bytes.starts_with("\x54\x14\xf5\xee"));
}

bool File::parse(std::string file, std::string *error)
{
    *this = File{};
    bytes = std::move(file);
    const auto fail = [&](const char *why)
    {
        *error = why;
        return false;
    };
    if (!is_elf(bytes))
        return fail("this is not an ELF file");
    if (bytes[4] != 2 || bytes[5] != 1)
        return fail("this ELF is not a 64-bit little-endian one");
    std::uint16_t machine = 0;
    std::uint64_t segments_at = 0;
    std::uint64_t sections_at = 0;
    std::uint16_t segment_size = 0;
    std::uint16_t segment_count = 0;
    std::uint16_t section_size = 0;
    std::uint16_t section_count = 0;
    read_at(bytes, 16, &type);
    read_at(bytes, 18, &machine);
    read_at(bytes, 24, &entry);
    read_at(bytes, 32, &segments_at);
    read_at(bytes, 40, &sections_at);
    read_at(bytes, 54, &segment_size);
    read_at(bytes, 56, &segment_count);
    read_at(bytes, 58, &section_size);
    read_at(bytes, 60, &section_count);
    if (machine != 62)
        return fail("this ELF is not for x86-64, the PS5's processor");
    if (segment_count != 0 && segment_size != sizeof(RawSegment))
        return fail("the ELF's program headers have an unknown size");
    for (std::uint16_t i = 0; i < segment_count; ++i)
    {
        RawSegment raw{};
        if (!read_at(bytes, segments_at + std::uint64_t{i} * sizeof(raw), &raw))
            return fail("the ELF ends inside its program headers: it is cut short");
        if ((raw.type == kLoad || raw.type == kDynamic) &&
            !inside(bytes, raw.offset, raw.file_size))
            return fail("the ELF ends before its last segment: it is cut short");
        segments.push_back({raw.type, raw.flags, raw.offset, raw.address, raw.file_size,
                            raw.memory_size, raw.align});
    }

    // An address in memory, as a place in the file.
    const auto file_offset = [&](std::uint64_t address, std::uint64_t *offset)
    {
        for (const Segment &segment : segments)
            if (segment.type == kLoad && address >= segment.address &&
                address - segment.address < segment.file_size)
            {
                *offset = segment.offset + (address - segment.address);
                return true;
            }
        return false;
    };

    Dynamic dynamic;
    std::vector<std::uint64_t> needed_names;
    for (const Segment &segment : segments)
    {
        if (segment.type != kDynamic)
            continue;
        for (std::uint64_t at = segment.offset; at + 16 <= segment.offset + segment.file_size;
             at += 16)
        {
            std::int64_t tag = 0;
            std::uint64_t value = 0;
            read_at(bytes, at, &tag);
            read_at(bytes, at + 8, &value);
            if (tag == 0)
                break;
            switch (tag)
            {
            case 1:
                needed_names.push_back(value);
                break;
            case 2:
                dynamic.plt_size = value;
                break;
            case 4:
                dynamic.hash = value;
                break;
            case 5:
                dynamic.strings = value;
                break;
            case 6:
                dynamic.symbols = value;
                break;
            case 7:
                dynamic.relocations = value;
                break;
            case 8:
                dynamic.relocations_size = value;
                break;
            case 10:
                dynamic.strings_size = value;
                break;
            case 23:
                dynamic.plt = value;
                break;
            case 25:
                init_array = value;
                break;
            case 26:
                fini_array = value;
                break;
            case 27:
                init_array_size = value;
                break;
            case 28:
                fini_array_size = value;
                break;
            default:
                break;
            }
        }
    }
    std::string_view names;
    std::uint64_t names_at = 0;
    if (dynamic.strings != 0 && file_offset(dynamic.strings, &names_at) &&
        inside(bytes, names_at, dynamic.strings_size))
    {
        names = std::string_view(bytes).substr(names_at, dynamic.strings_size);
        names_offset = names_at;
        names_size = names.size();
    }
    for (const std::uint64_t name : needed_names)
        needed.push_back(string_at(names, name));

    std::uint32_t highest = 0; // symbol used by a relocation: the table has no length of its own
    const auto read_relocations = [&](std::uint64_t address, std::uint64_t size)
    {
        std::uint64_t at = 0;
        if (size == 0)
            return true;
        if (!file_offset(address, &at) || !inside(bytes, at, size))
            return false;
        for (std::uint64_t i = 0; i + sizeof(RawRelocation) <= size; i += sizeof(RawRelocation))
        {
            RawRelocation raw{};
            read_at(bytes, at + i, &raw);
            const auto symbol = static_cast<std::uint32_t>(raw.info >> 32);
            relocations.push_back(
                {raw.address, static_cast<std::uint32_t>(raw.info), symbol, raw.addend});
            highest = std::max(highest, symbol);
        }
        return true;
    };
    if (!read_relocations(dynamic.relocations, dynamic.relocations_size) ||
        !read_relocations(dynamic.plt, dynamic.plt_size))
        return fail("the ELF's relocations point outside the file");
    std::uint64_t symbols_at = 0;
    if (dynamic.symbols != 0 && file_offset(dynamic.symbols, &symbols_at))
    {
        std::uint32_t count = highest + 1;
        std::uint64_t hash_at = 0;
        std::uint32_t chains = 0;
        if (dynamic.hash != 0 && file_offset(dynamic.hash, &hash_at) &&
            read_at(bytes, hash_at + 4, &chains))
            count = std::max(count, chains);
        for (std::uint32_t i = 0; i < count; ++i)
        {
            RawSymbol raw{};
            if (!read_at(bytes, symbols_at + std::uint64_t{i} * sizeof(raw), &raw))
            {
                if (i <= highest)
                    return fail("the ELF's symbols point outside the file");
                break;
            }
            imports.push_back(symbol_from(raw, names));
        }
    }

    // The full symbol table is found through the sections, which strip removes.
    for (std::uint16_t i = 0; section_size == sizeof(RawSection) && i < section_count; ++i)
    {
        RawSection section{};
        RawSection strings{};
        if (!read_at(bytes, sections_at + std::uint64_t{i} * sizeof(section), &section))
            break;
        if (section.type != 2 || !inside(bytes, section.offset, section.size) ||
            !read_at(bytes, sections_at + std::uint64_t{section.link} * sizeof(strings),
                     &strings) ||
            !inside(bytes, strings.offset, strings.size))
            continue;
        const std::string_view table = std::string_view(bytes).substr(strings.offset, strings.size);
        for (std::uint64_t at = 0; at + sizeof(RawSymbol) <= section.size; at += sizeof(RawSymbol))
        {
            RawSymbol raw{};
            read_at(bytes, section.offset + at, &raw);
            if (raw.name != 0 && raw.section != 0)
                symbols.push_back(symbol_from(raw, table));
        }
    }
    return true;
}

const Symbol *File::find(std::string_view name) const
{
    const Symbol *found = nullptr;
    for (const Symbol &symbol : symbols)
        // A program can have several static functions of one name; the global one is meant.
        if (symbol.name == name &&
            (found == nullptr || (found->binding == 0 && symbol.binding != 0)))
            found = &symbol;
    return found;
}

const Symbol *File::function_at(std::uint64_t address) const
{
    const Symbol *best = nullptr;
    for (const Symbol &symbol : symbols)
        if (symbol.type == kFunction && symbol.value <= address &&
            address - symbol.value < std::max<std::uint64_t>(symbol.size, 1) &&
            (best == nullptr || symbol.value > best->value))
            best = &symbol;
    return best;
}

std::string File::name_at(std::uint64_t address) const
{
    const Symbol *best = function_at(address);
    if (best == nullptr)
        return {};
    return address == best->value
               ? best->name
               : best->name +
                     format("+0x%llx", static_cast<unsigned long long>(address - best->value));
}

bool unwrap_self(std::string_view self, std::string *elf, std::string *error)
{
    const auto fail = [&](const char *why)
    {
        *error = why;
        return false;
    };
    if (!is_self(self))
        return fail("this is not a PS5 program");
    struct Part
    {
        std::uint64_t flags, offset, stored, size;
    };
    std::uint16_t count = 0;
    read_at(self, 24, &count);
    std::vector<Part> parts(count);
    for (std::uint16_t i = 0; i < count; ++i)
        if (!read_at(self, 32 + std::uint64_t{i} * sizeof(Part), &parts[i]))
            return fail("the program is cut short: it ends inside its list of parts");
    const std::uint64_t elf_at = 32 + std::uint64_t{count} * sizeof(Part);
    if (elf_at > self.size() || !is_elf(self.substr(elf_at)))
        return fail("the program's inner ELF header is missing or encrypted");
    const std::string_view inner = self.substr(elf_at);
    std::uint64_t segments_at = 0;
    std::uint16_t segment_count = 0;
    read_at(inner, 32, &segments_at);
    read_at(inner, 56, &segment_count);
    std::vector<RawSegment> segments(segment_count);
    std::uint64_t end = segments_at + std::uint64_t{segment_count} * sizeof(RawSegment);
    if (!inside(inner, segments_at, end - segments_at))
        return fail("the program is cut short: it ends inside its program headers");
    for (std::uint16_t i = 0; i < segment_count; ++i)
        read_at(inner, segments_at + std::uint64_t{i} * sizeof(RawSegment), &segments[i]);

    constexpr std::uint64_t kEncrypted = 0x2;
    constexpr std::uint64_t kCompressed = 0x8;
    constexpr std::uint64_t kHasData = 0x800; // the others are tables of hashes
    std::uint64_t size = end;
    for (const Part &part : parts)
    {
        if ((part.flags & kHasData) == 0)
            continue;
        const std::uint64_t index = (part.flags >> 20) & 0xFFF;
        if ((part.flags & kEncrypted) != 0)
            return fail("the program is encrypted: only programs you built yourself can be tested");
        if ((part.flags & kCompressed) != 0)
            return fail("the program is stored compressed, which this version cannot read");
        if (index >= segments.size() || !inside(self, part.offset, part.stored) ||
            part.stored > segments[index].file_size)
            return fail("the program's list of parts does not fit its contents");
        if (segments[index].offset > (std::uint64_t{1} << 40) ||
            segments[index].file_size > self.size())
            return fail("the program's inner ELF has a segment in an impossible place");
        size = std::max(size, segments[index].offset + part.stored);
    }
    if (size > self.size() * 2 + (1u << 20))
        return fail("the program's inner ELF has a segment in an impossible place");
    elf->assign(static_cast<std::size_t>(size), '\0');
    std::memcpy(elf->data(), inner.data(), static_cast<std::size_t>(end));
    for (const Part &part : parts)
        if ((part.flags & kHasData) != 0)
            std::memcpy(elf->data() + segments[(part.flags >> 20) & 0xFFF].offset,
                        self.data() + part.offset, static_cast<std::size_t>(part.stored));

    // Segments that lie inside another one are not listed on their own. The dynamic
    // table is the one the converter wants, and it is always inside a loaded segment.
    std::memset(elf->data() + 40, 0, 8); // the section table was not kept: say so
    std::memset(elf->data() + 58, 0, 6);
    return true;
}

} // namespace tester::elf
