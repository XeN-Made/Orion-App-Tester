// ORION App Tester - Tests: reading program files, whole and broken.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "elf/code.hpp"
#include "elf/elf.hpp"

#include <algorithm>
#include <random>
#include <sstream>

namespace tester::testing
{

TEST(reads_a_helper_program)
{
    elf::File file;
    std::string error;
    REQUIRE_MESSAGE(file.parse(helper_elf("launch"), &error), error);
    CHECK_EQUAL(file.type, 3);
    const elf::Symbol *main = file.find("main");
    REQUIRE(main != nullptr);
    CHECK(main->type == elf::kFunction && main->size > 100);
    CHECK_EQUAL(file.name_at(main->value), "main");
    CHECK_EQUAL(file.name_at(main->value + 0x12), "main+0x12");
    CHECK_EQUAL(file.name_at(0), "");
    const auto asks_for = [&](const char *name)
    {
        return std::any_of(file.imports.begin(), file.imports.end(), [&](const elf::Symbol &symbol)
                           { return symbol.name == name && !symbol.defined; });
    };
    CHECK(asks_for("sceSystemServiceLaunchApp") && asks_for("usleep") &&
          !asks_for("sceSystemServiceLoadExec"));
    CHECK(!file.relocations.empty());
    CHECK(file.find("no such function") == nullptr);
}

TEST(refuses_what_is_no_program)
{
    elf::File file;
    std::string error;
    for (const std::string &text : {std::string(), std::string("text"), std::string(64, '\0'),
                                    std::string("\x7f"
                                                "ELF"),
                                    std::string("MZ") + std::string(200, 'x')})
    {
        error.clear();
        CHECK(!file.parse(text, &error) && !error.empty());
        error.clear();
        std::string elf;
        CHECK(!elf::unwrap_self(text, &elf, &error) && !error.empty());
    }
}

// Forms that compilers write, with 0F 05 in their numbers: the bytes of a system call, which is
// one only where an opcode begins (helper/image.cpp).
TEST(tells_where_an_instruction_ends)
{
    const auto bytes = [](const char *hex)
    {
        std::istringstream in(hex);
        std::string code;
        for (unsigned byte = 0; in >> std::hex >> byte;)
            code += static_cast<char>(byte);
        return code;
    };
    const auto read = [](const std::string &code) {
        return elf::read_instruction(reinterpret_cast<const std::uint8_t *>(code.data()),
                                     code.size());
    };
    struct Known
    {
        const char *code;
        std::size_t opcode; // after so many bytes of prefixes
    };
    for (const Known &known : {
             Known{"0F 05", 0},                            // syscall
             Known{"48 0F 05", 1},                         // the same with a prefix
             Known{"C3", 0},                               // ret
             Known{"C2 0F 05", 0},                         // ret 0x50F
             Known{"41 55", 1},                            // push r13
             Known{"68 0F 05 00 00", 0},                   // push 0x50F
             Known{"41 81 FE FF FF 0F 05", 1},             // cmp r14d, 0x50FFFFF
             Known{"66 81 F9 0F 05", 1},                   // cmp cx, 0x50F
             Known{"81 3D 0F 05 00 00 FF FF 0F 05", 0},    // cmp dword [rip + 0x50F], 0x50FFFFF
             Known{"3D FF FF 0F 05", 0},                   // cmp eax, 0x50FFFFF
             Known{"B8 0F 05 00 00", 0},                   // mov eax, 0x50F
             Known{"66 B8 0F 05", 1},                      // mov ax, 0x50F
             Known{"48 B8 0F 05 0F 05 0F 05 0F 05", 1},    // mov rax, 0x50F050F050F050F
             Known{"A1 0F 05 0F 05 0F 05 0F 05", 0},       // mov eax, [0x50F050F050F050F]
             Known{"C6 45 0F 05", 0},                      // mov byte [rbp + 15], 5
             Known{"C7 84 24 0F 05 00 00 0F 05 00 00", 0}, // mov dword [rsp + 0x50F], 0x50F
             Known{"48 8D 04 C5 0F 05 00 00", 1},          // lea rax, [rax * 8 + 0x50F]
             Known{"48 8D 05 0F 05 00 00", 1},             // lea rax, [rip + 0x50F]
             Known{"67 E8 0F 05 00 00", 1},                // call
             Known{"0F 8F 0F 05 00 00", 0},                // jg
             Known{"EB 0F", 0},                            // jmp
             Known{"F6 05 0F 05 00 00 01", 0},             // test byte [rip + 0x50F], 1
             Known{"F6 D8", 0},                            // neg al
             Known{"F7 C7 0F 05 00 00", 0},                // test edi, 0x50F
             Known{"66 F7 C7 0F 05", 1},                   // test di, 0x50F
             Known{"48 F7 D8", 1},                         // neg rax
             Known{"69 C0 0F 05 00 00", 0},                // imul eax, eax, 0x50F
             Known{"F0 48 0F B1 35 0F 05 00 00", 2},       // lock cmpxchg [rip + 0x50F], rsi
             Known{"0F A4 C2 05", 0},                      // shld edx, eax, 5
             Known{"DD 05 0F 05 00 00", 0},                // fld qword [rip + 0x50F]
             Known{"F3 0F 1E FA", 1},                      // endbr64
             Known{"66 2E 0F 1F 84 00 00 00 00 00", 2},    // nop, to fill a gap
             Known{"66 0F 38 00 05 0F 05 00 00", 1},       // pshufb xmm0, [rip + 0x50F]
             Known{"66 0F 3A 0F C1 05", 1},                // palignr xmm0, xmm1, 5
             Known{"C5 F8 77", 0},                         // vzeroupper
             Known{"C5 F9 70 C0 4E", 0},                   // vpshufd xmm0, xmm0, 0x4E
             Known{"C5 F9 6F 05 0F 05 00 00", 0},          // vmovdqa xmm0, [rip + 0x50F]
             Known{"C4 E2 79 18 05 0F 05 00 00", 0},       // vbroadcastss xmm0, [rip + 0x50F]
             Known{"C4 E3 7D 39 C1 01", 0},                // vextracti128 xmm1, ymm0, 1
             Known{"62 F1 7D 48 6F 05 0F 05 00 00", 0},    // vmovdqa32 zmm0, [rip + 0x50F]
         })
    {
        const std::string code = bytes(known.code);
        const elf::Instruction alone = read(code);
        check(alone.length == code.size() && alone.opcode == known.opcode, __FILE__, __LINE__,
              known.code);
        const elf::Instruction followed = read(code + std::string(16, '\x0F'));
        check(followed.length == code.size(), __FILE__, __LINE__, known.code);
        for (std::size_t size = 0; size < code.size(); ++size)
            check(read(code.substr(0, size)).length == 0, __FILE__, __LINE__, known.code);
    }
    for (const char *none : {"06", "0F 04", "C4 E0 00 C0", "C5 F8 05",
                             "66 66 66 66 66 66 66 66 66 66 66 66 66 66 66 66 90"})
        check(read(bytes(none)).length == 0, __FILE__, __LINE__, none);
}

TEST(follows_every_function_to_its_end)
{
    for (const char *helper : {"everything", "faults", "kernel", "launch", "raw", "space"})
    {
        elf::File file;
        std::string error;
        REQUIRE_MESSAGE(file.parse(helper_elf(helper), &error), error);
        for (const elf::Symbol &symbol : file.symbols)
        {
            if (symbol.type != elf::kFunction || symbol.size == 0)
                continue;
            const auto segment = std::find_if(
                file.segments.begin(), file.segments.end(),
                [&](const elf::Segment &each) {
                    return each.type == elf::kLoad && symbol.value - each.address < each.file_size;
                });
            REQUIRE(segment != file.segments.end());
            const auto *code = reinterpret_cast<const std::uint8_t *>(file.bytes.data()) +
                               segment->offset + (symbol.value - segment->address);
            std::uint64_t at = 0;
            while (at < symbol.size)
            {
                const std::size_t length =
                    elf::read_instruction(code + at, symbol.size - at).length;
                if (length == 0)
                    break;
                at += length;
            }
            check(at == symbol.size, __FILE__, __LINE__, file.name_at(symbol.value + at));
        }
    }
}

TEST(survives_a_program_that_is_cut_short)
{
    const std::string whole = helper_elf("everything");
    for (std::size_t size = 0; size < whole.size(); size += size < 1024 ? 7 : 211)
    {
        elf::File file;
        std::string error;
        if (!file.parse(whole.substr(0, size), &error))
            CHECK(!error.empty());
    }
}

TEST(survives_changed_bytes)
{
    const std::string plain = helper_elf("space");
    const std::string signed_one = make_self(plain);
    std::mt19937 random(1);
    for (int round = 0; round < 3000; ++round)
    {
        std::string error;
        std::string elf;
        std::string broken = round % 2 == 0 ? plain : signed_one;
        // Most of what decides anything is in the headers.
        const std::size_t range =
            round % 3 == 0 ? broken.size() : std::min<std::size_t>(broken.size(), 1200);
        for (int i = 0; i < 1 + round % 4; ++i)
            broken[random() % range] = static_cast<char>(random());
        elf::File file;
        if (elf::is_self(broken) ? elf::unwrap_self(broken, &elf, &error) && file.parse(elf, &error)
                                 : file.parse(broken, &error))
        {
            file.name_at(random());
            file.find("main");
        }
    }
    CHECK(true);
}

TEST(takes_a_program_out_of_its_container)
{
    const std::string plain = helper_elf("rest");
    std::string unwrapped;
    std::string error;
    elf::File before;
    elf::File after;
    REQUIRE_MESSAGE(elf::unwrap_self(make_self(plain), &unwrapped, &error), error);
    REQUIRE(before.parse(plain, &error) && after.parse(unwrapped, &error));
    REQUIRE(before.segments.size() == after.segments.size());
    for (const elf::Segment &segment : before.segments)
    {
        if (segment.type != elf::kLoad || segment.file_size == 0)
            continue;
        const std::uint64_t from =
            std::max<std::uint64_t>(segment.offset, 64); // the ELF header says less now
        CHECK(before.bytes.substr(from, segment.offset + segment.file_size - from) ==
              after.bytes.substr(from, segment.offset + segment.file_size - from));
    }
    CHECK(before.imports.size() == after.imports.size() &&
          before.relocations.size() == after.relocations.size());
    CHECK(after.symbols.empty()); // a container does not keep them
}

TEST(refuses_an_encrypted_program)
{
    std::string elf;
    std::string error;
    CHECK(!elf::unwrap_self(make_self(helper_elf("rest"), 0x2), &elf, &error));
    CHECK_CONTAINS(error, "encrypted");
    CHECK(!elf::unwrap_self(make_self(helper_elf("rest"), 0x8), &elf, &error));
    CHECK_CONTAINS(error, "compressed");
}

} // namespace tester::testing
