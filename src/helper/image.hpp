// ORION App Tester - Putting a helper's ELF into memory so that it can run here.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "elf/elf.hpp"
#include "helper/start_up.hpp"
#include "helper/world.hpp"

#include <cstdint>
#include <list>
#include <string>
#include <vector>

namespace tester::helper
{

using Start = CONSOLE int (*)(int argc, char **argv, char **environment);
using Plain = CONSOLE void (*)();

class Image
{
  public:
    // Loads it and ties it to the table's functions. One that is missing is no error here:
    // calling it ends the helper with a message that names it.
    bool load(const elf::File &file, const Table &table, std::string *error);

    StartUp start_up = nullptr; // what the SDK runs before all of it; null: there is none
    Start main = nullptr;
    std::vector<Plain> first; // to be called before main, in this order
    std::vector<Plain> last;  // and after it

    // The function an address of the running helper is in ("read_request+0x42"); empty when
    // it lies outside the helper.
    std::string name_at(std::uintptr_t address) const;
    bool holds_code(std::uintptr_t address) const;
    // The console function a call that returns to this address went to; empty when unknown.
    std::string called_before(std::uintptr_t return_address) const;

  private:
    bool place(const elf::File &file, std::string *error);
    bool relocate(const elf::File &file, std::string *error);
    void replace_functions(const elf::File &file);
    bool replace_system_calls(const elf::File &file, std::string *error);
    bool protect(const elf::File &file, std::string *error);
    void *stub(const std::string &name, void *handler); // calls handler(name)
    void jump_to(std::uint64_t at, const void *target);
    bool replace(const elf::Symbol &function, const void *target); // false: too short for it
    bool is_replaced(std::uint64_t address) const;
    bool is_distance(const std::uint8_t *code, const elf::Segment &segment, std::uint64_t at) const;

    const elf::File *file_ = nullptr;
    const Table *table_ = nullptr;
    std::uint8_t *base_ = nullptr;
    std::uint64_t size_ = 0;
    std::uint8_t *stubs_ = nullptr;
    std::size_t stubs_used_ = 0;
    std::size_t stubs_size_ = 0;
    std::list<std::string> names_;      // for the stubs, which keep addresses of them
    std::vector<std::uint64_t> starts_; // of the helper's functions, in order
    struct Range
    {
        std::uint64_t start = 0;
        std::uint64_t end = 0;
    };
    std::vector<Range> replaced_; // what holds the tester's code now
};

} // namespace tester::helper
