// ORION App Tester - Tests: helper programs, run for real.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "base/text.hpp"
#include "elf/elf.hpp"
#include "helper/image.hpp"
#include "helper/world.hpp"

namespace tester::testing
{
namespace
{

struct Fault
{
    std::string event; // the crash the report tells of
    int exit_code = -1;
};

Fault fault(const std::string &how)
{
    Stage stage;
    Fault result;
    if (!check(stage.good, __FILE__, __LINE__, stage.error))
        return result;
    stage.write("/data/fault.txt", how + "\n");
    check(stage.send("faults") && stage.helper_ends(), __FILE__, __LINE__,
          how + ": the helper did not end");
    result.event = stage.events(Kind::crash);
    result.exit_code = stage.exit_code;
    // What it printed before is kept.
    std::string printed;
    read_file(stage.temp / "logs/helper-1-faults.log", &printed);
    check_contains(printed, "about to fail: " + how, __FILE__, __LINE__, "the helper's log");
    return result;
}

void check_everything(Stage *on)
{
    Stage &stage = *on;
    REQUIRE_MESSAGE(stage.good, stage.error);
    REQUIRE(stage.send("everything") && stage.helper_ends());
    const std::string results = stage.read("/data/everything.txt");
    for (const std::string &line : lines_of(results))
        if (line.starts_with("BAD"))
            check(false, "everything.c", 0, line);
    CHECK_CONTAINS(results, "\n0 bad\n");
    CHECK_EQUAL(stage.exit_code, 0);
    CHECK_EQUAL(stage.events(Kind::crash), "");
    std::string printed;
    read_file(stage.temp / "logs/helper-1-everything.log", &printed);
    CHECK_EQUAL(printed, "everything was checked\n");
    CHECK_EQUAL(stage.read("/app0/made/new.txt"), "for the app");
}

} // namespace

TEST(finds_what_it_expects_of_the_console)
{
    Stage stage;
    check_everything(&stage);
}

TEST(finds_the_same_on_a_second_console)
{
    // Its address on the PC is another. To the helper it is 127.0.0.1 all the same, and so are
    // the servers there: nobody listens on the first console.
    Stage stage([](ConsoleSettings &settings) { settings.address = kThisPc + 1; });
    REQUIRE_MESSAGE(stage.good, stage.error);
    const int port = free_port();
    REQUIRE_MESSAGE(stage.console->answer_on(port, &stage.error), stage.error);
    stage.write("/data/server-port.txt", std::to_string(port) + "\n");
    check_everything(&stage);
}

TEST(says_where_a_helper_crashed)
{
    const Fault read = fault("read");
    CHECK_CONTAINS(read.event, "faults.elf crashed: it");
    CHECK_CONTAINS(read.event, "address 0x10 in read_setting");
    CHECK_EQUAL(read.exit_code, 139);
    const Fault divided = fault("divide");
    CHECK_CONTAINS(divided.event, "it divides by zero in share");
}

TEST(says_who_called_the_function_that_crashed)
{
    CHECK_CONTAINS(fault("inside").event, "in strlen(), called from measure");
}

TEST(survives_a_helper_that_fills_its_stack)
{
    const Fault full = fault("stack");
    CHECK_CONTAINS(full.event, "in dig");
    CHECK_EQUAL(full.exit_code, 139);
}

TEST(names_a_function_the_tester_does_not_have)
{
    const Fault missing = fault("missing");
    CHECK_CONTAINS(missing.event, "needs the console function sceTestThisFunctionIsNowhere()");
    CHECK_EQUAL(missing.exit_code, 127);
}

TEST(tells_how_a_helper_ended)
{
    const Fault aborted = fault("abort");
    CHECK_CONTAINS(aborted.event, "faults.elf called abort()");
    CHECK_EQUAL(aborted.exit_code, 134);
    const Fault with_code = fault("code");
    CHECK_EQUAL(with_code.event, "");
    CHECK_EQUAL(with_code.exit_code, 7);
}

TEST(replaces_the_sdks_system_calls)
{
    Stage stage([](ConsoleSettings &settings) { settings.firmware = 0x09600000; });
    REQUIRE_MESSAGE(stage.good, stage.error);
    REQUIRE(stage.send("kernel") && stage.helper_ends());
    CHECK_EQUAL(stage.read("/data/kernel.txt"),
                "pid yes\nunknown 78\nfirmware 0x09600000\ncopyin -1\nprotect 0\nnumbers 0x143c\n");
    CHECK_CONTAINS(stage.events(Kind::warning), "kernel.elf makes system call 999 directly");
    CHECK_CONTAINS(stage.events(Kind::warning), "kernel.elf calls kernel_copyin()");
}

// The tester's own functions lie somewhere else at every start, and now and then an address
// holds the two bytes of a system call, 0F 05. Here every address does, at every place.
TEST(takes_no_address_of_its_own_for_a_system_call)
{
    elf::File file;
    std::string error;
    REQUIRE_MESSAGE(file.parse(helper_elf("kernel"), &error), error);
    for (const std::uintptr_t address : {0x050F050F050F050FU, 0x0F050F050F050F05U})
    {
        helper::Table table;
        for (const char *name : {"inside kernel_get_fw_version", "inside kernel_copyin", "mprotect",
                                 "system call 20", "system call 999"})
            table.add_data(name, reinterpret_cast<void *>(address));
        helper::Image image;
        check(image.load(file, table, &error), __FILE__, __LINE__, error);
    }
}

TEST(refuses_a_system_call_it_cannot_replace)
{
    Stage stage;
    REQUIRE_MESSAGE(stage.good, stage.error);
    REQUIRE(stage.send("raw") && stage.helper_ends());
    CHECK_CONTAINS(stage.events(Kind::crash), "it makes a system call of its own in own_call");
    CHECK_EQUAL(stage.exit_code, 126);
    CHECK(!stage.there("/data/raw-ran.txt"));
}

TEST(runs_a_helper_only_where_its_start_up_code_knows_the_firmware)
{
    const auto send_on = [](std::uint32_t firmware, const auto &look)
    {
        Stage stage([&](ConsoleSettings &settings) { settings.firmware = firmware; });
        REQUIRE_MESSAGE(stage.good, stage.error);
        REQUIRE(stage.send("firmware") && stage.helper_ends());
        look(stage);
    };
    for (const std::uint32_t known : {0x03000000u, 0x04030000u, 0x13600000u})
        send_on(known,
                [](Stage &stage)
                {
                    CHECK(stage.there("/data/ran.txt"));
                    CHECK_EQUAL(stage.exit_code, 0);
                    // That it asked for the kernel meanwhile is nobody's business.
                    CHECK_EQUAL(stage.events(Kind::warning), "");
                });
    send_on(0x14420000,
            [](Stage &stage)
            {
                CHECK(!stage.there("/data/ran.txt"));
                CHECK_EQUAL(stage.exit_code, 126);
                CHECK_CONTAINS(stage.events(Kind::crash),
                               "firmware.elf does not start on firmware 14.42");
            });
    // It says so itself, and ends.
    send_on(0x15020000,
            [](Stage &stage)
            {
                CHECK(!stage.there("/data/ran.txt"));
                CHECK_EQUAL(stage.read("/data/start-up.txt"), "firmware 15.02 is not known\n");
                CHECK_EQUAL(stage.exit_code, 78);
                CHECK_EQUAL(stage.events(Kind::crash), "");
            });
}

TEST(notices_rest_mode)
{
    Stage stage;
    REQUIRE_MESSAGE(stage.good, stage.error);
    REQUIRE(stage.send("rest") && stage.wait([&] { return stage.there("/data/resting.txt"); }));
    stage.console->rest(std::int64_t{8} * 3600 * 1000);
    CHECK(stage.helper_ends());
    CHECK_EQUAL(stage.read("/data/woke.txt"), "8 hours\n");
}

TEST(tells_the_space_on_each_drive)
{
    Stage stage([](ConsoleSettings &settings)
                { settings.drives = {{"/mnt/usb0", 64000000000, 20000000000}}; });
    REQUIRE_MESSAGE(stage.good, stage.error);
    REQUIRE(stage.send("space") && stage.helper_ends());
    const std::string answers = stage.read("/data/space.txt");
    CHECK_CONTAINS(answers, "/data: 412 of 825 GB, on /data\n");
    CHECK_CONTAINS(answers, "/user/app: 412 of 825 GB, on /user\n");
    CHECK_CONTAINS(answers, "/mnt/usb0: 20 of 64 GB, on /mnt/usb0\n");
    CHECK_CONTAINS(answers, "/mnt/usb0/homebrew: 20 of 64 GB, on /mnt/usb0\n");
    CHECK_CONTAINS(answers, "/mnt/usb1: 0 of 0 GB, on /mnt\n"); // no drive in it
    CHECK_CONTAINS(answers, "/mnt/usb9: error 2\n");
}

TEST(finds_a_drive_full)
{
    Stage stage([](ConsoleSettings &settings)
                { settings.drives = {{"/mnt/usb0", 64000000000, 20}}; });
    REQUIRE_MESSAGE(stage.good, stage.error);
    REQUIRE(stage.send("full") && stage.helper_ends());
    CHECK_EQUAL(stage.read("/data/full.txt"), "the first twelve: 12\n"
                                              "twelve more: 8\n"
                                              "another one: error 28\n"
                                              "over what is there: 5\n"
                                              "reads: 12\n"
                                              "ijklmnopqrst\n"
                                              "after a cut: 1\n"
                                              "after a deletion: 20\n"
                                              "emptied: 10\n"
                                              "a second file: 10\n"
                                              "after one took the place of another: 10\n"
                                              "on another drive: 25\n");
    // The report has it once.
    CHECK_CONTAINS(stage.events(Kind::helper),
                   "/mnt/usb0 is full: full.elf cannot write all of /mnt/usb0/a.txt");
    CHECK(stage.events(Kind::helper).find("/mnt/usb0/c.txt") == std::string::npos);
}

TEST(ends_with_the_console)
{
    Stage stage;
    REQUIRE_MESSAGE(stage.good, stage.error);
    stage.write("/data/fault.txt", "forever\n");
    REQUIRE(stage.send("faults"));
    REQUIRE(stage.wait([&] { return contains(stage.events(Kind::helper), "faults.elf starts"); }));
    const std::int64_t before = stage.timeline.now();
    stage.console->stop();
    CHECK(stage.timeline.now() - before < 5000);
    CHECK_EQUAL(stage.events(Kind::crash), "");
}

} // namespace tester::testing
