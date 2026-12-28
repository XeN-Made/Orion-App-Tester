// ORION App Tester - Putting a helper's ELF into memory so that it can run here.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "helper/image.hpp"

#include "base/text.hpp"
#include "elf/code.hpp"

#include <algorithm>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace tester::helper
{
namespace
{

constexpr std::size_t kStub = 32;
constexpr std::size_t kJump = 13;     // bytes of a jump to anywhere
constexpr std::size_t kCallStub = 14; // bytes of the SDK's own system call functions

std::uint8_t *reserve(std::size_t size)
{
#ifdef _WIN32
    return static_cast<std::uint8_t *>(
        VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
#else
    void *memory =
        mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return memory != MAP_FAILED ? static_cast<std::uint8_t *>(memory) : nullptr;
#endif
}

bool set_rights(std::uint8_t *memory, std::size_t size, std::uint32_t flags)
{
    const bool write = (flags & elf::kWrite) != 0;
    const bool execute = (flags & elf::kExecute) != 0;
#ifdef _WIN32
    const DWORD rights = execute ? (write ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ)
                                 : (write ? PAGE_READWRITE : PAGE_READONLY);
    DWORD before = 0;
    if (VirtualProtect(memory, size, rights, &before) == 0)
        return false;
    FlushInstructionCache(GetCurrentProcess(), memory, size);
    return true;
#else
    return mprotect(memory, size,
                    PROT_READ | (write ? PROT_WRITE : 0) | (execute ? PROT_EXEC : 0)) == 0;
#endif
}

[[noreturn]] CONSOLE void missing(const char *name)
{
    world().note(Kind::crash, world().name + " needs the console function " + name +
                                  "(), which this version of the tester does not have: that is a "
                                  "gap in the tester, not a fault of the helper");
    finish(127);
}

// A function of the SDK that reads or changes the console's kernel.
CONSOLE std::int64_t no_kernel(const char *name)
{
    if (start_up_asks_kernel())
        return -1;
    world().note(
        Kind::warning,
        world().name + " calls " + name +
            "(), which reaches into the console's kernel: there is none here, so it did nothing");
    const std::string_view what = name;
    return what.starts_with("kernel_get_") ? 0 : -1;
}

CONSOLE std::int64_t no_system_call(const char *number)
{
    world().note(
        Kind::warning,
        world().name + " makes system call " + number +
            " directly, which the tester does not know: it is told that there is no such call");
    return bsd::kEnosys;
}

template <typename T> T read_value(const std::uint8_t *from)
{
    T value{};
    std::memcpy(&value, from, sizeof(value));
    return value;
}

// The two bytes of a system call, 0F 05, also turn up in the numbers of other instructions, as in
// 0x050FFFFF. Read from the start of its function on, each instruction shows where the next one
// begins. False as well where one is not known: then nothing is sure.
bool is_in_another(const std::uint8_t *code, std::uint64_t size, std::uint64_t function,
                   std::uint64_t at)
{
    for (std::uint64_t place = function; place <= at;)
    {
        const elf::Instruction one = elf::read_instruction(code + place, size - place);
        if (one.length == 0 || place + one.opcode == at)
            return false;
        place += one.length;
        if (place > at)
            return true;
    }
    return false;
}

} // namespace

bool Image::load(const elf::File &file, const Table &table, std::string *error)
{
    file_ = &file;
    table_ = &table;
    if (file.type != 3)
    {
        *error = "it is linked to a fixed address; helpers are built position-independent";
        return false;
    }
    for (const elf::Segment &segment : file.segments)
        if (segment.type == elf::kThreadLocal && segment.memory_size != 0)
        {
            *error = "it has thread-local variables, which this version cannot run";
            return false;
        }
    const elf::Symbol *entry = file.find("main");
    if (entry == nullptr)
    {
        *error = "its symbol table was removed (stripped), so its main() cannot be found; build it "
                 "without -s";
        return false;
    }
    if (!place(file, error) || !relocate(file, error))
        return false;
    replace_functions(file);
    if (!replace_system_calls(file, error))
        return false;
    main = reinterpret_cast<Start>(base_ + entry->value);
    if (const elf::Symbol *before = file.find("__kernel_init"); before != nullptr)
        start_up = reinterpret_cast<StartUp>(base_ + before->value);
    const auto functions = [&](std::uint64_t address, std::uint64_t size)
    {
        std::vector<Plain> out;
        for (std::uint64_t at = address; at + 8 <= address + size && at + 8 <= size_; at += 8)
            if (const auto function = read_value<std::uintptr_t>(base_ + at);
                function != 0 && function != ~std::uintptr_t{0})
                out.push_back(reinterpret_cast<Plain>(function));
        return out;
    };
    first = functions(file.init_array, file.init_array_size);
    last = functions(file.fini_array, file.fini_array_size);
    std::reverse(last.begin(), last.end());
    return protect(file, error);
}

bool Image::place(const elf::File &file, std::string *error)
{
    for (const elf::Segment &segment : file.segments)
    {
        if (segment.type != elf::kLoad)
            continue;
        if (segment.memory_size < segment.file_size || segment.address > (1u << 30) ||
            segment.memory_size > (1u << 30))
        {
            *error = "its segments make no sense";
            return false;
        }
        size_ = std::max(size_, segment.address + segment.memory_size);
    }
    size_ = (size_ + 0x3FFF) & ~std::uint64_t{0x3FFF};
    stubs_size_ = (file.imports.size() + 1024) * kStub;
    base_ = size_ != 0 ? reserve(size_) : nullptr;
    stubs_ = reserve(stubs_size_);
    if (base_ == nullptr || stubs_ == nullptr)
    {
        *error = "there is no memory for it";
        return false;
    }
    for (const elf::Segment &segment : file.segments)
        if (segment.type == elf::kLoad)
            std::memcpy(base_ + segment.address, file.bytes.data() + segment.offset,
                        segment.file_size);
    return true;
}

bool Image::relocate(const elf::File &file, std::string *error)
{
    std::vector<std::uint64_t> addresses(file.imports.size(), 0);
    for (std::size_t i = 1; i < file.imports.size();
         ++i) // the first symbol is always the empty one
    {
        const elf::Symbol &symbol = file.imports[i];
        void *address = symbol.defined ? base_ + symbol.value : table_->find(symbol.name);
        if (address == nullptr && symbol.binding != elf::kWeak)
            address = stub(symbol.name, reinterpret_cast<void *>(missing));
        addresses[i] = reinterpret_cast<std::uintptr_t>(address);
    }
    for (const elf::Relocation &relocation : file.relocations)
    {
        if (relocation.address > size_ - 8 ||
            relocation.symbol >= std::max<std::size_t>(file.imports.size(), 1))
        {
            *error = "one of its relocations points outside of it";
            return false;
        }
        std::uint64_t value = 0;
        switch (relocation.type)
        {
        case 0:
            continue;
        case 8: // relative
            value = reinterpret_cast<std::uintptr_t>(base_) +
                    static_cast<std::uint64_t>(relocation.addend);
            break;
        case 1: // an address, with something added
            value = addresses[relocation.symbol] + static_cast<std::uint64_t>(relocation.addend);
            break;
        case 6: // global data
        case 7: // jump slot
            value = addresses[relocation.symbol];
            break;
        default:
            *error = format("it has a relocation of type %u, which this version cannot handle",
                            relocation.type);
            return false;
        }
        std::memcpy(base_ + relocation.address, &value, sizeof(value));
    }
    return true;
}

void *Image::stub(const std::string &name, void *handler)
{
    if (stubs_used_ + kStub > stubs_size_)
        return handler; // more than any helper has: the message is then without its name
    names_.push_back(name);
    std::uint8_t *at = stubs_ + stubs_used_;
    stubs_used_ += kStub;
    const auto text = reinterpret_cast<std::uintptr_t>(names_.back().c_str());
    const auto target = reinterpret_cast<std::uintptr_t>(handler);
    const std::uint8_t first_argument[] = {0x48, 0xBF}; // mov rdi, text
    const std::uint8_t into_rax[] = {0x48, 0xB8};       // mov rax, handler
    const std::uint8_t go[] = {0xFF, 0xE0};             // jmp rax
    std::memcpy(at, first_argument, 2);
    std::memcpy(at + 2, &text, 8);
    std::memcpy(at + 10, into_rax, 2);
    std::memcpy(at + 12, &target, 8);
    std::memcpy(at + 20, go, 2);
    return at;
}

void Image::jump_to(std::uint64_t at, const void *target)
{
    // mov r11, target; jmp r11: r11 is the one register a function may use for this.
    const auto address = reinterpret_cast<std::uintptr_t>(target);
    const std::uint8_t into_r11[] = {0x49, 0xBB};
    const std::uint8_t go[] = {0x41, 0xFF, 0xE3};
    std::memcpy(base_ + at, into_r11, 2);
    std::memcpy(base_ + at + 2, &address, 8);
    std::memcpy(base_ + at + 10, go, 3);
}

bool Image::replace(const elf::Symbol &function, const void *target)
{
    // A function too short for the jump may use the gap before the next one.
    const auto next = std::upper_bound(starts_.begin(), starts_.end(), function.value);
    const std::uint64_t end =
        std::min(size_, next != starts_.end() ? *next : function.value + function.size);
    if (end < function.value + kJump)
        return false;
    // What is left of the old function is never reached; if it is after all, it stops there.
    std::memset(base_ + function.value, 0xCC, end - function.value);
    jump_to(function.value, target);
    replaced_.push_back({function.value, end});
    return true;
}

bool Image::is_replaced(std::uint64_t address) const
{
    return std::any_of(replaced_.begin(), replaced_.end(), [&](const Range &range)
                       { return address >= range.start && address < range.end; });
}

// The SDK's functions that lead to the kernel are linked into every helper.
void Image::replace_functions(const elf::File &file)
{
    for (const elf::Symbol &symbol : file.symbols)
        if (symbol.type == elf::kFunction)
            starts_.push_back(symbol.value);
    std::sort(starts_.begin(), starts_.end());
    for (const elf::Symbol &symbol : file.symbols)
    {
        if (symbol.type != elf::kFunction || symbol.binding == 0)
            continue; // a static function is the helper's own, whatever its name
        const void *own = table_->find("inside " + symbol.name);
        if (own != nullptr)
            replace(symbol, own);
        else if (symbol.name.starts_with("kernel_"))
            replace(symbol, stub(symbol.name, reinterpret_cast<void *>(no_kernel)));
    }
}

// Outside of every function that has a name (the jumps to a library's functions): the same two
// bytes also turn up in the distance of a jump or of an address, which is told by where it leads.
bool Image::is_distance(const std::uint8_t *code, const elf::Segment &segment,
                        std::uint64_t at) const
{
    for (std::uint64_t back = 0; back <= 2; ++back)
    {
        const std::uint64_t field = at - back; // where a 4-byte distance would begin
        if (at < back + 2 || field + 4 > segment.file_size)
            continue;
        const std::int64_t target = static_cast<std::int64_t>(segment.address + field + 4) +
                                    read_value<std::int32_t>(code + field);
        const std::uint8_t before = code[field - 1];
        const bool jump = before == 0xE8 || before == 0xE9 ||
                          (code[field - 2] == 0x0F && (before & 0xF0) == 0x80);
        if ((jump || (before & 0xC7) == 0x05) && target >= 0 &&
            static_cast<std::uint64_t>(target) < size_)
            return true;
    }
    return false;
}

bool Image::replace_system_calls(const elf::File &file, std::string *error)
{
    // mov rax, <number>; mov r10, rcx; syscall; ret
    const auto is_call = [&](const std::uint8_t *at)
    {
        return at[0] == 0x48 && at[1] == 0xC7 && at[2] == 0xC0 && at[7] == 0x49 && at[8] == 0x89 &&
               at[9] == 0xCA && at[10] == 0x0F && at[11] == 0x05 && at[12] == 0xC3;
    };
    for (const elf::Segment &segment : file.segments)
    {
        if (segment.type != elf::kLoad || (segment.flags & elf::kExecute) == 0 ||
            segment.file_size < kCallStub)
            continue;
        // Looked for in the helper's file: in memory there are addresses of this one start by
        // now, and any two bytes turn up in those by chance.
        const auto *const code =
            reinterpret_cast<const std::uint8_t *>(file.bytes.data()) + segment.offset;
        for (std::uint64_t at = 0; at + kJump <= segment.file_size; ++at)
        {
            if (code[at] != 0x48 || !is_call(code + at) || is_replaced(segment.address + at))
                continue;
            const std::string number = std::to_string(read_value<std::uint32_t>(code + at + 3));
            void *known = table_->find("system call " + number);
            jump_to(segment.address + at,
                    known != nullptr ? known
                                     : stub(number, reinterpret_cast<void *>(no_system_call)));
            replaced_.push_back({segment.address + at, segment.address + at + kJump});
        }
        // What is left would be a system call of this PC, with a number that means something
        // else here.
        for (std::uint64_t at = 0; at + 2 <= segment.file_size; ++at)
        {
            if (code[at] != 0x0F || code[at + 1] != 0x05 || is_replaced(segment.address + at))
                continue;
            const elf::Symbol *known = file.function_at(segment.address + at);
            if (known != nullptr && known->value >= segment.address
                    ? is_in_another(code, segment.file_size, known->value - segment.address, at)
                    : is_distance(code, segment, at))
                continue;
            // The SDK also has some functions of the C library of its own (mmap, mprotect).
            const void *own =
                known != nullptr && known->binding != 0 ? table_->find(known->name) : nullptr;
            if (own != nullptr && replace(*known, own))
                continue;
            const std::string function = file.name_at(segment.address + at);
            *error =
                "it makes a system call of its own" +
                (function.empty() ? std::string() : " in " + function) +
                ", in a form this version cannot replace; running it could do anything to this PC";
            return false;
        }
    }
    return true;
}

bool Image::protect(const elf::File &file, std::string *error)
{
    // Segments share no page: the console's are 16 KiB, and the linker keeps them apart.
    for (const elf::Segment &segment : file.segments)
    {
        if (segment.type != elf::kLoad || segment.memory_size == 0)
            continue;
        const std::uint64_t start = segment.address & ~std::uint64_t{0xFFF};
        const std::uint64_t end = std::min(size_, (segment.address + segment.memory_size + 0xFFF) &
                                                      ~std::uint64_t{0xFFF});
        if (!set_rights(base_ + start, end - start, segment.flags))
        {
            *error = "this PC does not let it be made runnable";
            return false;
        }
    }
    return true;
}

bool Image::holds_code(std::uintptr_t address) const
{
    const auto start = reinterpret_cast<std::uintptr_t>(base_);
    if (address < start || address - start >= size_)
        return false;
    return std::any_of(file_->segments.begin(), file_->segments.end(),
                       [&](const elf::Segment &segment)
                       {
                           return segment.type == elf::kLoad &&
                                  (segment.flags & elf::kExecute) != 0 &&
                                  address - start >= segment.address &&
                                  address - start < segment.address + segment.file_size;
                       });
}

std::string Image::name_at(std::uintptr_t address) const
{
    const auto start = reinterpret_cast<std::uintptr_t>(base_);
    if (address < start || address - start >= size_)
        return {};
    const std::string name = file_->name_at(address - start);
    return !name.empty()
               ? name
               : format("address 0x%llx", static_cast<unsigned long long>(address - start));
}

std::string Image::called_before(std::uintptr_t return_address) const
{
    const auto readable = [&](std::uintptr_t address)
    {
        const auto start = reinterpret_cast<std::uintptr_t>(base_);
        return address >= start && address - start + 8 <= size_;
    };
    if (!holds_code(return_address) || !readable(return_address - 6))
        return {};
    const auto *after = reinterpret_cast<const std::uint8_t *>(return_address);
    const auto through = [&](std::uintptr_t slot) // the address in one of the helper's slots
    {
        return readable(slot) ? table_->name_of(reinterpret_cast<const void *>(
                                    *reinterpret_cast<const std::uintptr_t *>(slot)))
                              : std::string();
    };
    if (after[-6] == 0xFF && after[-5] == 0x15) // call [slot]
        return through(return_address + static_cast<std::uintptr_t>(
                                            std::int64_t{read_value<std::int32_t>(after - 4)}));
    if (after[-5] == 0xE8) // call to a small function that jumps on through a slot
    {
        const std::uintptr_t target =
            return_address +
            static_cast<std::uintptr_t>(std::int64_t{read_value<std::int32_t>(after - 4)});
        if (holds_code(target))
            if (const auto *code = reinterpret_cast<const std::uint8_t *>(target);
                code[0] == 0xFF && code[1] == 0x25)
                return through(
                    target + 6 +
                    static_cast<std::uintptr_t>(std::int64_t{read_value<std::int32_t>(code + 2)}));
    }
    return {};
}

} // namespace tester::helper
