// ORION App Tester - PS5 program files: ELF, and the signed container around it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tester::elf
{

constexpr std::uint32_t kLoad = 1; // segment types
constexpr std::uint32_t kDynamic = 2;
constexpr std::uint32_t kThreadLocal = 7;
constexpr std::uint32_t kRelro = 0x6474E552;

constexpr std::uint32_t kExecute = 1; // segment flags
constexpr std::uint32_t kWrite = 2;
constexpr std::uint32_t kRead = 4;

constexpr std::uint8_t kObject = 1; // symbol types
constexpr std::uint8_t kFunction = 2;
constexpr std::uint8_t kWeak = 2; // symbol binding

struct Segment
{
    std::uint32_t type = 0;
    std::uint32_t flags = 0;
    std::uint64_t offset = 0;
    std::uint64_t address = 0;
    std::uint64_t file_size = 0;
    std::uint64_t memory_size = 0;
    std::uint64_t align = 0;
};

struct Symbol
{
    std::string name;
    std::uint64_t value = 0;
    std::uint64_t size = 0;
    std::uint8_t type = 0;
    std::uint8_t binding = 0;
    bool defined = false;
};

struct Relocation
{
    std::uint64_t address = 0;
    std::uint32_t type = 0;
    std::uint32_t symbol = 0; // into File::imports
    std::int64_t addend = 0;
};

// A parsed 64-bit x86 ELF. Every offset in it has been checked against the file.
struct File
{
    std::string bytes;
    std::uint16_t type = 0;
    std::uint64_t entry = 0;
    std::vector<Segment> segments;
    std::vector<std::string> needed; // the libraries it asks for
    std::vector<Symbol> imports;     // its dynamic symbols, defined ones too
    std::vector<Symbol> symbols;     // the full table; empty once stripped
    std::vector<Relocation> relocations;
    std::uint64_t names_offset = 0; // the texts its dynamic symbols are named with
    std::uint64_t names_size = 0;
    std::uint64_t init_array = 0; // addresses and byte counts, 0 when there is none
    std::uint64_t init_array_size = 0;
    std::uint64_t fini_array = 0;
    std::uint64_t fini_array_size = 0;

    bool parse(std::string file, std::string *error);
    // The defined symbol of this name in the full table, or null.
    const Symbol *find(std::string_view name) const;
    // The function an address is in, or null; and as "name+0x12", empty when unknown.
    const Symbol *function_at(std::uint64_t address) const;
    std::string name_at(std::uint64_t address) const;
};

bool is_elf(std::string_view bytes);
bool is_self(std::string_view bytes); // the signed container (eboot.bin, .sprx)

// Takes the ELF out of a signed container. Only containers whose parts are neither
// encrypted nor compressed, as homebrew tools make them; anything else is refused.
bool unwrap_self(std::string_view self, std::string *elf, std::string *error);

} // namespace tester::elf
