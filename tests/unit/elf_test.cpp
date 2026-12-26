// PS5 App Tester - Tests: reading program files, whole and broken.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "elf/elf.hpp"

#include <algorithm>
#include <random>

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
