// ORION App Tester - Tests: what an app could do to a console, told without running it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "check/safety.hpp"

#include <algorithm>

namespace tester::testing
{
namespace
{

struct Stranger
{
    TempFolder temp;
    Package package = make_app(temp / "TEST00001");

    void put(const char *file, const std::string &bytes) const
    {
        write_file(package.folder / file, bytes);
    }

    // What is found, one a line: "danger: title | detail | where, where".
    std::string look() const
    {
        std::string out;
        for (const SafetyFinding &finding : check_safety(package.folder).findings)
        {
            out += std::string(name_of(finding.risk)) + ": " + finding.title + " | " +
                   finding.detail + " |";
            for (const std::string &where : finding.where)
                out += " " + where;
            out += "\n";
        }
        return out;
    }
};

// Without its section table a program has no names in it any more, as after "strip".
std::string stripped(std::string program)
{
    program.replace(40, 8, std::string(8, '\0'));
    program.replace(58, 6, std::string(6, '\0'));
    return program;
}

bool has(const std::string &text, std::string_view part)
{
    return text.find(part) != std::string::npos;
}

} // namespace

TEST(finds_nothing_risky_in_a_plain_app)
{
    const Stranger app;
    const Safety safety = check_safety(app.package.folder);
    CHECK(safety.looked);
    CHECK_EQUAL(safety.programs, 2);
    CHECK(safety.risk() <= Risk::note);
    CHECK_EQUAL(safety.headline(), "Nothing risky was found");
}

TEST(finds_what_a_helper_could_do)
{
    const Stranger app;
    app.put("payloads/harm.elf", helper_elf("harm"));
    const std::string found = app.look();
    // Through a table of functions, and through a system call without any name.
    CHECK_CONTAINS(found, "careful: Writes into the kernel's memory");
    CHECK_CONTAINS(found, "careful: Mounts or unmounts drives");
    CHECK_CONTAINS(found, "danger: Names the console's internal storage as a device");
    CHECK_CONTAINS(found, "/dev/sflash0");
    CHECK_CONTAINS(found, "danger: May change the system software");
    CHECK_CONTAINS(found, "/system/vsh/none");
    CHECK_CONTAINS(found, "files.example.com");
    CHECK_CONTAINS(found, "payloads/harm.elf");
    CHECK(found.starts_with("danger")); // the worst first
    CHECK_EQUAL(check_safety(app.package.folder).headline(), "Could damage a console");
}

TEST(says_nothing_about_functions_nobody_calls)
{
    const Stranger app;
    app.put("harm.elf", helper_elf("harm"));
    CHECK(!has(app.look(), "restart the console"));
}

TEST(does_not_vouch_for_a_program_without_names)
{
    const Stranger app;
    app.put("harm.elf", stripped(helper_elf("harm")));
    const std::string found = app.look();
    CHECK_CONTAINS(found, "careful: A helper program without the names of its functions");
    CHECK_CONTAINS(found, "Mounts or unmounts drives");
    // Whether that is used cannot be told here, so it counts.
    CHECK_CONTAINS(found, "careful: Can restart the console or turn it off");
}

TEST(finds_programs_that_hide)
{
    const Stranger app;
    app.put("pictures/cover.png", helper_elf("harm"));
    const std::string found = app.look();
    CHECK_CONTAINS(found, "careful: A program with another kind of file's name");
    CHECK_CONTAINS(found, "danger: Names the console's internal storage as a device");

    const Stranger other;
    other.put("eboot.bin",
              make_self(helper_elf("rest") + std::string(64, 'x') + helper_elf("harm")));
    other.put("carrier.elf", helper_elf("rest") + std::string(64, 'x') + helper_elf("harm"));
    const std::string inside = other.look();
    CHECK_CONTAINS(inside, "note: Has other programs inside");
    CHECK_CONTAINS(inside, "Writes into the kernel's memory");
    CHECK_CONTAINS(inside, "carrier.elf, the program at 0x");
}

TEST(says_when_it_could_not_look)
{
    const Stranger app;
    app.put("eboot.bin", make_self(helper_elf("rest"), 0x2)); // encrypted
    CHECK_CONTAINS(app.look(), "careful: A program that cannot be read");
    std::error_code code;
    fs::remove(app.package.folder / "launch.elf", code);
    CHECK_CONTAINS(app.look(), "careful: No program could be read");

    const Stranger packed;
    packed.put("more.zip", "PK\x03\x04 and so on");
    CHECK_CONTAINS(packed.look(), "note: Has archives, packages or scripts");
}

TEST(survives_broken_programs)
{
    // Whoever made the app may have made it to break the one who looks at it.
    const std::string whole = helper_elf("harm");
    const Stranger app;
    for (std::size_t i = 0; i < 400; ++i)
    {
        std::string broken = whole;
        for (std::size_t j = 0; j < 6; ++j)
            broken[(i * 7919 + j * 104729) % (i % 2 == 0 ? 1024 : whole.size())] =
                static_cast<char>(i * 31 + j * 17);
        app.put("harm.elf", broken);
        CHECK(check_safety(app.package.folder).looked);
    }
    for (std::size_t size = 0; size < whole.size(); size += whole.size() / 60)
    {
        app.put("harm.elf", whole.substr(0, size));
        CHECK(check_safety(app.package.folder).looked);
    }
}

} // namespace tester::testing
