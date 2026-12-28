// ORION App Tester - Tests: looking at a package without running it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "base/picture.hpp"
#include "check/check.hpp"
#include "check/nid.hpp"

namespace tester::testing
{
namespace
{

struct Shelf
{
    TempFolder temp;
    Package package = make_app(temp / "TEST00001");

    // What is found, one a line: "problem: title | detail".
    std::string findings() const
    {
        std::string out;
        for (const Finding &finding : check_package(package, temp / "app.registry.json"))
            out += std::string(name_of(finding.weight)) + ": " + finding.title + " | " +
                   finding.detail + "\n";
        return out;
    }
};

} // namespace

TEST(knows_the_consoles_names)
{
    // Known from the console's own libraries.
    CHECK_EQUAL(nid_of("malloc"), "gQX+4GDQjpM");
    CHECK_EQUAL(nid_of("atexit"), "8G2LB+A3rzg");
    CHECK_EQUAL(nid_of("exit"), "uMei1W9uyNo");
    CHECK_EQUAL(nid_of("sceSystemServiceLoadExec"), "JoBqSQt1yyA");
}

TEST(finds_nothing_in_a_good_package)
{
    const Shelf shelf;
    CHECK_EQUAL(shelf.findings(), "");
}

TEST(finds_what_the_home_screen_does_not_take)
{
    const Shelf shelf;
    const fs::path sce_sys = shelf.package.folder / "sce_sys";
    Picture small;
    small.width = 256;
    small.height = 256;
    small.rgba.assign(std::size_t{256} * 256 * 4, 90);
    save_picture(sce_sys / "icon0.png", small, nullptr);
    write_file(sce_sys / "pic1.dds", "x");
    write_file(sce_sys / "snd0.at9", std::string((2u << 20) + 1, 'x'));
    const std::string found = shelf.findings();
    CHECK_CONTAINS(found, "warning: icon0.png is not a PNG of 512 x 512");
    CHECK_CONTAINS(found, "warning: Only one of pic0.dds and pic1.dds is there");
    CHECK_CONTAINS(found, "warning: snd0.at9 is too large");
    remove_tree(sce_sys / "icon0.png");
    CHECK_CONTAINS(shelf.findings(), "warning: There is no sce_sys/icon0.png");
}

TEST(finds_a_program_a_console_does_not_start)
{
    const Shelf shelf;
    const std::string plain = helper_elf("rest");
    write_file(shelf.package.folder / "eboot.bin", plain);
    CHECK_CONTAINS(shelf.findings(), "problem: eboot.bin is not signed");
    // The segment with the code, moved by one page of 4 KiB in memory only.
    std::string moved = plain;
    for (std::size_t header = 64; header + 56 <= moved.size(); header += 56)
        if (moved.compare(header, 8, std::string("\x01\0\0\0\x05\0\0\0", 8)) == 0)
        {
            moved[header + 17] = static_cast<char>(moved[header + 17] + 0x10);
            break;
        }
    write_file(shelf.package.folder / "eboot.bin", make_self(moved));
    CHECK_CONTAINS(shelf.findings(), "0x80aa001a");
    write_file(shelf.package.folder / "eboot.bin", "garbage");
    CHECK_CONTAINS(shelf.findings(), "problem: eboot.bin cannot be read as a PS5 program");
}

TEST(finds_calls_a_console_answers_differently)
{
    const Shelf shelf;
    const auto line = [](const char *function, const char *library)
    { return "{\"nid\": \"" + nid_of(function) + "#A#B\", \"library\": \"" + library + "\"}"; };
    write_file(shelf.temp / "app.registry.json",
               "[" + line("getaddrinfo", "libScePosixForWebKit.sprx") + "," +
                   line("readdir", "libSceLibcInternal.prx") + "," +
                   line("exit", "libSceLibcInternal.prx") + "," +
                   line("malloc", "libSceLibcInternal.prx") + "]");
    const std::string found = shelf.findings();
    CHECK_CONTAINS(
        found, "problem: The app calls functions of a library it does not load | getaddrinfo: ");
    CHECK_CONTAINS(found, "note: The app contains a call of readdir");
    CHECK_CONTAINS(found, "note: The app has no way to close itself that a console likes");
    CHECK(found.find("malloc") == std::string::npos);
    CHECK(found.starts_with("problem")); // the worst first
    write_file(shelf.temp / "app.registry.json",
               "[" + line("exit", "libSceLibcInternal.prx") + "," +
                   line("sceSystemServiceLoadExec", "libSceSystemService.prx") + "]");
    CHECK_EQUAL(shelf.findings(), "");
}

TEST(finds_helpers_the_tester_cannot_run)
{
    const Shelf shelf;
    write_file(shelf.package.folder / "payloads/faults.elf", helper_elf("faults"));
    write_file(shelf.package.folder / "payloads/broken.elf", "no program");
    // Without its section table a program has no names in it any more, as after "strip".
    std::string stripped = helper_elf("rest");
    stripped.replace(40, 8, std::string(8, '\0'));
    stripped.replace(58, 6, std::string(6, '\0'));
    write_file(shelf.package.folder / "payloads/stripped.elf", stripped);
    const std::string found = shelf.findings();
    CHECK_CONTAINS(
        found,
        "note: faults.elf uses functions the tester does not have | sceTestThisFunctionIsNowhere.");
    CHECK_CONTAINS(found, "warning: broken.elf is no usable helper program");
    CHECK_CONTAINS(found, "note: stripped.elf cannot run in the tester");
}

TEST(finds_two_title_ids)
{
    Shelf shelf;
    fs::rename(shelf.package.folder, shelf.temp / "PPSA12345");
    std::string error;
    REQUIRE(read_package(shelf.temp / "PPSA12345", &shelf.package, &error));
    CHECK_CONTAINS(
        shelf.findings(),
        "warning: The folder has another title ID than the app | The folder is called PPSA12345");
}

TEST(explains_a_folder_that_is_no_app)
{
    TempFolder temp;
    Package package;
    std::string error;
    CHECK(!read_package(temp / "nowhere", &package, &error));
    CHECK_CONTAINS(error, "there is no folder at");
    CHECK(!read_package(temp.path(), &package, &error));
    CHECK_CONTAINS(error, "has no eboot.bin");
    write_file(temp / "eboot.bin", "x");
    write_file(temp / "sce_sys/param.json", "{");
    CHECK(!read_package(temp.path(), &package, &error));
    CHECK_CONTAINS(error, "param.json is not valid");
    // It becomes the name of a folder, so it has to be one that can.
    write_file(temp / "sce_sys/param.json", "{\"titleId\": \"../../../x\"}");
    CHECK(!read_package(temp.path(), &package, &error));
    CHECK_CONTAINS(error, "no usable titleId");
}

} // namespace tester::testing
