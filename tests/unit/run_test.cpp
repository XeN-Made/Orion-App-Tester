// ORION App Tester - Tests: running tests, from the first line to the verdict.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "base/net.hpp"
#include "base/process.hpp"
#include "base/text.hpp"
#include "script/runner.hpp"

#include <chrono>
#include <thread>

namespace tester::testing
{
namespace
{

// Runs tests against the stand-in app (fake_app.hpp).
struct Bench
{
    Bench()
    {
        options.home = {temp / "home", {}};
        options.package = make_app(temp / "TEST00001");
        options.program = own_program();
        options.report = temp / "report";
        options.loader_port = free_port();
        std::string error;
        const AppFolders folders(options.home.app(options.package.title_id));
        check(
            prepare_app(
                options.home, options.package, folders, false, [](const std::string &) {}, &error),
            __FILE__, __LINE__, error);
    }

    TestResult run(const std::string &lines, int console = 1) const
    {
        const std::string text = "write /data/fake/loader-port.txt " +
                                 std::to_string(options.loader_port) + "\ntest A test\n" + lines;
        std::vector<Test> tests;
        std::vector<std::string> errors;
        parse_tests(text, temp / "a.ps5test", {{"address", show_address(address_of(console))}},
                    &tests, &errors);
        for (const std::string &error : errors)
            check(false, __FILE__, __LINE__, error);
        RunOptions own = options;
        own.console = console;
        return !tests.empty() ? run_test(tests[0], own, format("%02d-A-test", console), false)
                              : TestResult();
    }

    bool in_report(std::string_view file) const
    {
        std::error_code code;
        return fs::exists(options.report / path_of(file), code);
    }

    TempFolder temp;
    RunOptions options;
};

std::string story(const TestResult &result)
{
    std::string out = result.why;
    for (const Event &event : result.events)
        out += format("\n      %6.2f  %-7s  ", static_cast<double>(event.at) / 1000.0,
                      name_of(event.kind)) +
               event.text;
    return out;
}

} // namespace

TEST(passes_a_test_that_does_it_all)
{
    Bench bench;
    const TestResult result = bench.run(R"(game PPSA90001 Blue Harbor
drive /mnt/usb0 64GB free 20GB
write /data/launch.txt
  PPSA90001
  TEST00001
start
press right 3 times
expect log number 4
picture The bar
press square, square
hold up 200ms
stick left down 100ms
expect file /data/fake/square.txt has fewer than 3 lines
expect file /data/fake/square.txt is larger than 13 bytes
expect no file /data/launched.txt
expect no message for 200ms
expect no game
press cross
expect game PPSA90001 with level=3
expect message PPSA90001 is starting
wait 300ms
close game
expect app within 30s
expect helper launch.elf
expect helper launch.elf ends
expect file /data/launched.txt contains PPSA90001 0x00004018
close app
expect closed
)");
    check(result.passed, __FILE__, __LINE__, story(result));
    for (const StepResult &step : result.steps)
        check(step.outcome == Outcome::passed, __FILE__, __LINE__, step.text);
    CHECK_EQUAL(result.steps.size(), 27u);
    REQUIRE(result.pictures.size() == 1);
    CHECK_EQUAL(result.pictures[0].name, "The bar");
    CHECK(bench.in_report(result.pictures[0].file));
    // From AnyPS5's account of the first run, which ended by itself.
    CHECK_EQUAL(result.pc, "Windows 11 (build 26300), Test CPU, Test GPU");
    REQUIRE(result.missing.size() == 1);
    CHECK_EQUAL(result.missing[0], "sceTestMissing");
    CHECK(bench.in_report("01-A-test/app-1.log") && bench.in_report("01-A-test/app-2.log") &&
          bench.in_report("01-A-test/timeline.txt"));
    CHECK(!bench.in_report("01-A-test/console")); // kept only after a failure
}

TEST(notes_a_first_picture_that_no_step_waits_for)
{
    Bench bench;
    const TestResult result = bench.run(R"(game PPSA90001 Blue Harbor
write /data/launch.txt
  PPSA90001
  TEST00001
start
press cross
expect game PPSA90001
wait 300ms
close game
wait 3s
)");
    check(result.passed, __FILE__, __LINE__, story(result));
    std::int64_t started = 0;
    std::vector<std::int64_t> pictures; // how long after its start each came
    for (const Event &event : result.events)
    {
        if (event.text.starts_with("The app starts"))
            started = event.at;
        if (event.text.starts_with("The first picture"))
            pictures.push_back(event.at - started);
    }
    REQUIRE(pictures.size() == 2);
    check(pictures[1] < 2000, __FILE__, __LINE__, story(result));
}

TEST(leaves_an_empty_folder_where_a_drive_was)
{
    Bench bench;
    const TestResult result = bench.run(R"(expect file /mnt/usb7
drive /mnt/usb1 64GB free 20GB
write /mnt/usb1/saves/one.txt kept
start
expect file /mnt/usb1/saves/one.txt is kept
unplug /mnt/usb1
expect no file /mnt/usb1/saves
expect file /mnt/usb1
)");
    check(result.passed, __FILE__, __LINE__, story(result));
}

TEST(serves_the_web_to_the_app)
{
    Bench bench;
    CHECK(write_file(bench.temp / "files/list.txt", "from a file"));
    const std::string port = std::to_string(free_port());
    std::string got;
    // In place of the app, which has nothing to ask for.
    std::thread asks(
        [&]
        {
            for (int i = 0; i < 200 && got.empty(); ++i)
            {
                Socket client;
                std::string error;
                std::int64_t number = 0;
                char buffer[512];
                if (parse_number(port, &number) &&
                    client.connect(static_cast<int>(number), &error) &&
                    client.send_all("GET /list HTTP/1.1\r\n\r\n"))
                    for (int size = 0; (size = client.receive(buffer, sizeof(buffer))) > 0;)
                        got.append(buffer, static_cast<std::size_t>(size));
                else
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        });
    const TestResult result =
        bench.run("start\nexpect no request " + port + " /list\nserve " + port +
                  " /list from files/list.txt\nexpect request " + port +
                  " /list once within 20s\nexpect request " + port +
                  " /list once\nexpect request " + port + " /other within 100ms\n");
    asks.join();
    CHECK_CONTAINS(got, "\r\n\r\nfrom a file");
    CHECK(!result.passed);
    check(contains(result.why, "/other within 100ms: nobody has asked for it"), __FILE__, __LINE__,
          story(result));
}

TEST(copies_files_as_new_ones)
{
    Bench bench;
    const auto now = fs::file_time_type::clock::now();
    std::error_code code;
    for (const char *name : {"old.txt", "folder/inside/old.txt"})
    {
        CHECK(write_file(bench.temp / name, "written long ago"));
        fs::last_write_time(bench.temp / name, now - std::chrono::hours(48), code);
        CHECK(!code);
    }
    // A step that fails, so that the console's files are kept.
    const TestResult result =
        bench.run("copy old.txt to /data/new.txt\ncopy folder to "
                  "/data/folder\nstart\nexpect file /data/none.txt within 100ms\n");
    CHECK(!result.passed);
    const fs::path data = AppFolders(bench.options.home.app("TEST00001")).console / "data";
    for (const char *name : {"new.txt", "folder/inside/old.txt"})
    {
        std::string text;
        CHECK(read_file(data / name, &text));
        CHECK_EQUAL(text, "written long ago");
        const auto time = fs::last_write_time(data / name, code);
        check(!code && time > now - std::chrono::minutes(1), __FILE__, __LINE__, name);
    }
}

TEST(fails_when_the_app_crashes)
{
    Bench bench;
    const TestResult result =
        bench.run("start\npress right\npress triangle\nwait 5s\npicture Never taken\n");
    CHECK(!result.passed);
    CHECK_CONTAINS(result.why, "The app ended with an error (code 0x86)");
    REQUIRE(result.steps.size() == 6);
    CHECK(result.steps[2].outcome == Outcome::passed);
    CHECK(result.steps[5].outcome == Outcome::skipped);
    CHECK_CONTAINS(result.last_output, "Buttons 0x20, number 2");
    // Where the app lies on this PC is nobody else's business.
    std::string log;
    CHECK(read_file(bench.options.report / "01-A-test/app-1.log", &log));
    for (const std::string &text : {log, result.last_output})
    {
        CHECK_CONTAINS(text, "It lies in <ps5test>/apps/TEST00001/console");
        CHECK(text.find(text_of(bench.temp.path().filename())) == std::string::npos);
    }
    // What was on its console stays, but not what the tester put there itself.
    CHECK(bench.in_report("01-A-test/console/data/fake/starts.txt"));
    CHECK(!bench.in_report("01-A-test/console/app0") &&
          !bench.in_report("01-A-test/console/data/homebrew"));
}

TEST(fails_when_the_app_does_not_come_up)
{
    Bench bench;
    const TestResult result = bench.run("write /data/fake/mode.txt crash\nstart\n");
    CHECK(!result.passed);
    CHECK_CONTAINS(result.why, "line 4: start: The app ended with an error (code 0x3)");
}

TEST(fails_when_the_app_hangs)
{
    Bench bench;
    const TestResult result = bench.run("start\npress options\npress right\n");
    CHECK(!result.passed);
    CHECK_CONTAINS(result.why, "line 5: press right: the app has stopped reading the controller");
}

TEST(finds_an_empty_picture)
{
    Bench bench;
    const TestResult result =
        bench.run("write /data/fake/mode.txt blank\nstart\npicture Library\n");
    CHECK(!result.passed);
    CHECK_CONTAINS(result.why, "the picture is empty");
}

TEST(compares_pictures)
{
    Bench bench;
    const char *lines = "start\npicture Bar like wanted/bar.png\n";
    CHECK_CONTAINS(bench.run(lines).why, "to compare with yet; run once with --accept");
    bench.options.accept = true;
    const TestResult kept = bench.run(lines);
    check(kept.passed, __FILE__, __LINE__, story(kept));
    CHECK(fs::exists(bench.temp / "wanted/bar.png"));
    bench.options.accept = false;
    const TestResult same = bench.run(lines);
    check(same.passed, __FILE__, __LINE__, story(same));
    const TestResult moved =
        bench.run("start\npress right 4 times\npicture Bar like wanted/bar.png within 3%\n");
    CHECK(!moved.passed);
    CHECK_CONTAINS(moved.why, "of it differs from bar.png; up to 3 % is allowed");
    REQUIRE(!moved.pictures.empty());
    CHECK_EQUAL(moved.pictures.back().file, "01-A-test/failed.png");
}

TEST(says_what_it_saw_instead)
{
    Bench bench;
    struct
    {
        const char *line;
        const char *says;
    } const kinds[] = {
        {"expect file /data/none.txt within 100ms", "it is not there"},
        {"expect no file /data/a.txt within 100ms", "it is still there"},
        {"expect file /data/a.txt contains two within 100ms", "it begins with: one"},
        {"expect file /data/a.txt is on within 100ms", "it is: one"},
        {"expect file /data/a.txt has fewer than 1 lines within 100ms", "it has 1 lines"},
        {"expect file /data/a.txt is larger than 1KB within 100ms", "it has 4 bytes"},
        {"expect helper a.elf within 100ms", "no helper was sent to the loader"},
        {"expect message Hello within 100ms", "no such message was shown"},
        {"expect game PPSA90001 within 100ms", "no game is in front"},
        {"expect closed within 100ms", "the app is still running after 100 ms"},
        {"expect log never printed within 100ms", "the app has not printed that"},
        {"expect no log number 1 for 100ms", "it did happen"},
        {"expect speed 500 for 4s", "frames per second"},
        {"close game", "no game is in front"},
        {"send none.elf", "none.elf"},
        {"copy none.txt to /data/none.txt", "none.txt"},
    };
    for (const auto &each : kinds)
    {
        const TestResult result = bench.run(
            std::string("write /data/a.txt one\nstart\npress touchpad\n") + each.line + "\n");
        check(!result.passed, __FILE__, __LINE__, std::string("passed: ") + each.line);
        check_contains(result.why, std::string("line 6: ") + each.line + ": ", __FILE__, __LINE__,
                       each.line);
        check_contains(result.why, each.says, __FILE__, __LINE__, each.line);
    }
}

TEST(starts_each_test_on_a_console_as_good_as_new)
{
    Bench bench;
    const TestResult first =
        bench.run("write /data/left-behind.txt x\ngame PPSA90001 Blue Harbor\nstart\nexpect file "
                  "/data/homebrew/PPSA90001/eboot.bin\n");
    check(first.passed, __FILE__, __LINE__, story(first));
    const TestResult second = bench.run(
        "start\nexpect no file /data/left-behind.txt\nexpect no file /data/homebrew/PPSA90001\n"
        "expect file /data/homebrew/TEST00001/eboot.bin\nexpect file "
        "/user/appmeta/TEST00001/icon0.png\n");
    check(second.passed, __FILE__, __LINE__, story(second));
}

TEST(keeps_two_consoles_apart)
{
    // Both use the same ports at the same time, each at its own address.
    const Bench bench;
    const std::string port = std::to_string(free_port());
    const auto run = [&](const std::string &game, int console)
    {
        return bench.run("write /data/fake/address.txt ${address}\ngame " + game +
                             " Its game\nwrite /data/launch.txt " + game + "\nserve " + port +
                             " /which " + game + "\nstart\npress cross\nexpect game " + game +
                             " with level=3\nwait 1s\nexpect message " + game +
                             " is starting\nexpect no file /data/homebrew/" +
                             (console == 1 ? "PPSA90002" : "PPSA90001") + "\nclose game\n",
                         console);
    };
    TestResult second;
    std::thread other([&] { second = run("PPSA90002", 2); });
    const TestResult first = run("PPSA90001", 1);
    other.join();
    check(first.passed, __FILE__, __LINE__, story(first));
    check(second.passed, __FILE__, __LINE__, story(second));
    CHECK(bench.in_report("01-A-test/app-1.log") && bench.in_report("02-A-test/app-1.log"));
}

TEST(runs_without_a_loader)
{
    Bench bench;
    const TestResult result =
        bench.run("loader off\nstart\npress cross\nexpect closed\nexpect log No loader\n");
    check(result.passed, __FILE__, __LINE__, story(result));
}

TEST(runs_helpers_without_the_app)
{
    Bench bench;
    write_file(bench.temp / "rest.elf", helper_elf("rest"));
    const TestResult result = bench.run(
        "send rest.elf\nexpect file /data/resting.txt\nexpect no file /data/woke.txt\nrest 8h\n"
        "expect file /data/woke.txt is 8 hours\nexpect helper rest.elf ends\n");
    check(result.passed, __FILE__, __LINE__, story(result));
}

} // namespace tester::testing
