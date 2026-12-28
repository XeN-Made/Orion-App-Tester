// ORION App Tester - Tests: the ps5test command as somebody types it, and setting it up.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "base/net.hpp"
#include "base/process.hpp"
#include "base/text.hpp"

#include <thread>

namespace tester::testing
{
namespace
{

struct Desk
{
    TempFolder temp;
    Package package = make_app(temp / "TEST00001");
    std::string printed;

    // Types a command. The stand-in app takes the place of one made by AnyPS5.
    int type(std::vector<std::string> words, const fs::path &home = {})
    {
        words.insert(words.begin(), "command");
        words.insert(words.end(), {"--home", text_of(home.empty() ? temp / "home" : home)});
        ProcessOptions options;
        options.program = own_program();
        options.arguments = std::move(words);
        options.folder = temp.path();
        int code = -1;
        std::string error;
        check(run_program(options, 60000, &printed, &code, &error), __FILE__, __LINE__, error);
        return code;
    }

    int run(const std::string &tests, std::vector<std::string> more = {}, const fs::path &home = {})
    {
        write_file(temp / "a.ps5test", tests);
        more.insert(more.begin(),
                    {"run", "TEST00001", "a.ps5test", "--program", text_of(own_program())});
        return type(std::move(more), home);
    }

    std::string file(std::string_view name) const
    {
        std::string text;
        read_file(temp / name, &text);
        return text;
    }
};

// "loader off": the real port may be in use, by another test at the least.
constexpr const char *kTwoTests =
    "loader off\n"
    "test Counts up\nstart\npress right\nexpect log number ${wanted} within 1s\n"
    "test Closes\nstart\npress circle\nexpect closed\n";

} // namespace

TEST(explains_itself)
{
    Desk desk;
    CHECK_EQUAL(desk.type({"--help"}), 0);
    CHECK_CONTAINS(desk.printed, "ps5test run <app folder> [tests]...");
    CHECK_EQUAL(desk.type({}), 2);
    CHECK_EQUAL(desk.type({"--version"}), 0);
    CHECK_CONTAINS(desk.printed, "ps5test 0.");
    CHECK_EQUAL(desk.type({"jump"}), 2);
    CHECK_CONTAINS(desk.printed, "there is no \"jump\"");
    CHECK_EQUAL(desk.type({"run", "--fast", "yes"}), 2);
    CHECK_CONTAINS(desk.printed, "there is no option --fast");
    CHECK_EQUAL(desk.type({"run"}), 2);
    CHECK_CONTAINS(desk.printed, "which app?");
    CHECK_EQUAL(desk.type({"run", "TEST00001", "--hardware", "ps6"}), 2);
    CHECK_CONTAINS(desk.printed, "--hardware is pc, ps5, ps5-slim or ps5-pro");
}

TEST(runs_tests_and_says_how_it_went)
{
    Desk desk;
    CHECK_EQUAL(desk.run(kTwoTests, {"--define", "wanted=2"}), 0);
    CHECK_CONTAINS(desk.printed, "Test 1 of 2: Counts up");
    CHECK_CONTAINS(desk.printed, "Passed: 2 of 2 tests passed");
    CHECK_CONTAINS(desk.file("ps5test-report/index.html"), "Test App");
    CHECK_CONTAINS(desk.file("ps5test-report/results.json"), "\"passed\": true");
    CHECK_CONTAINS(desk.file("ps5test-report/results.txt"), "Test App (TEST00001), 20");
    // The same again, now with one that fails: the earlier report makes room.
    write_file(desk.temp / "ps5test-report/03-old/timeline.txt", "from an earlier run");
    write_file(desk.temp / "ps5test-report/2026-notes/mine.txt", "of my own");
    CHECK_EQUAL(desk.run(kTwoTests, {"--define=wanted=9", "--quiet", "--only", "counts"}), 1);
    CHECK_CONTAINS(desk.printed, "FAILED  Counts up");
    CHECK_CONTAINS(desk.printed, "Failed: 0 of 1 test passed");
    CHECK(desk.printed.find("Test 1 of") == std::string::npos);
    CHECK(!fs::exists(desk.temp / "ps5test-report/03-old"));
    CHECK(!fs::exists(desk.temp / "ps5test-report/02-Closes"));
    CHECK_EQUAL(desk.file("ps5test-report/2026-notes/mine.txt"), "of my own");
}

TEST(runs_like_a_ps5)
{
    Desk desk;
    CHECK_EQUAL(desk.run("loader off\ntest Shows\nstart\nwait 4s\n",
                         {"--hardware", "ps5-pro", "--at-once", "4"}),
                0);
    CHECK_CONTAINS(desk.printed, "one after the other");
    CHECK_CONTAINS(desk.printed, "Like a PS5 Pro: ");
    CHECK_CONTAINS(desk.printed, "on a PS5 Pro.");
    CHECK_CONTAINS(desk.file("ps5test-report/results.json"), "\"hardware\": \"ps5-pro\"");
    CHECK_CONTAINS(desk.file("ps5test-report/index.html"), "Speed and load");
}

TEST(takes_what_the_settings_say)
{
    Desk desk;
    const std::string test = "loader off\ntest Shows\nstart\n";
    CHECK_EQUAL(desk.run(test), 0);
    CHECK_CONTAINS(desk.file("ps5test-report/results.json"), "\"hardware\": \"pc\"");
    write_file(desk.temp / "home/settings.json", "{\"hardware\": \"ps5\"}");
    CHECK_EQUAL(desk.run(test), 0);
    CHECK_CONTAINS(desk.file("ps5test-report/results.json"), "\"hardware\": \"ps5\"");
    CHECK_EQUAL(desk.run(test, {"--hardware=pc"}), 0); // the command line goes first
    CHECK_CONTAINS(desk.file("ps5test-report/results.json"), "\"hardware\": \"pc\"");
    write_file(desk.temp / "home/settings.json", "{\"atOnce\": 400}");
    CHECK_EQUAL(desk.run(test), 2);
    CHECK_CONTAINS(desk.printed, "settings.json cannot be used");
}

TEST(runs_nothing_when_a_test_is_written_wrong)
{
    Desk desk;
    CHECK_EQUAL(desk.run("test One\nstrat\n"), 2);
    CHECK_CONTAINS(desk.printed,
                   "a.ps5test:2: there is no step \"strat\"; did you mean \"start\"?");
    CHECK(!fs::exists(desk.temp / "ps5test-report"));
    CHECK_EQUAL(desk.run("test One\nstart\n", {"--only", "Two"}), 2);
    CHECK_CONTAINS(desk.printed, "no test has \"Two\" in its name");
    CHECK_EQUAL(
        desk.run("define pace usual\ntest One\nstart\nwait ${pace}\n", {"--define", "pase=quick"}),
        2);
    CHECK_CONTAINS(desk.printed, "a.ps5test:4: ");
    CHECK_EQUAL(
        desk.run("define pace 1s\ntest One\nstart\nwait ${pace}\n", {"--define", "pase=2s"}), 2);
    CHECK_CONTAINS(desk.printed, "nothing in them has ${pase}: --define pase=2s changes nothing");
}

TEST(keeps_a_folder_that_is_no_report)
{
    Desk desk;
    write_file(desk.temp / "photos/holiday.jpg", "precious");
    CHECK_EQUAL(desk.run("loader off\ntest One\nstart\n", {"--report", "photos"}), 2);
    CHECK_CONTAINS(desk.printed, "holds something else than an earlier report");
    CHECK_EQUAL(desk.file("photos/holiday.jpg"), "precious");
}

TEST(keeps_out_of_folders_that_are_not_its_own)
{
    Desk desk;
    const std::string tests = "loader off\ntest One\nstart\n";
    CHECK_EQUAL(desk.run(tests, {"--report", "TEST00001/report"}), 2);
    CHECK_CONTAINS(desk.printed, "the results cannot go into the app's own folder");
    CHECK(!fs::exists(desk.temp / "TEST00001/report"));
    write_file(desk.temp / "mine/apps/TEST00001/console/save.bin", "precious");
    CHECK_EQUAL(desk.run(tests, {}, desk.temp / "mine"), 2);
    CHECK_CONTAINS(desk.printed, "has something else in it than the tester's files");
    CHECK_EQUAL(desk.file("mine/apps/TEST00001/console/save.bin"), "precious");
    CHECK_EQUAL(desk.run(tests, {}, desk.temp / "TEST00001/home"), 2);
    CHECK_CONTAINS(desk.printed, "the tester's own folder cannot be in the app's folder");
    // Setting up never replaces a build of one's own.
    write_file(desk.temp / "build/libs/libc.dll", "precious");
    CHECK_EQUAL(desk.type({"setup", "--from", ".", "--anyps5", "build"}), 2);
    CHECK_CONTAINS(desk.printed, "a build of your own needs no setup");
    CHECK_EQUAL(desk.file("build/libs/libc.dll"), "precious");
}

TEST(fails_a_package_a_console_would_not_take)
{
    Desk desk;
    write_file(desk.package.folder / "eboot.bin", helper_elf("rest"));
    CHECK_EQUAL(desk.run("loader off\ntest One\nstart\n"), 1);
    CHECK_CONTAINS(desk.printed, "problem eboot.bin is not signed");
    CHECK_EQUAL(desk.type({"check", "TEST00001"}), 1);
    CHECK_CONTAINS(desk.printed, "AnyPS5 is not installed");
    CHECK_CONTAINS(desk.printed, "This would not work on a console.");
    make_app(desk.package.folder);
    CHECK_EQUAL(desk.type({"check", "TEST00001"}), 0);
    CHECK_CONTAINS(desk.printed, "Nothing was found.");
}

TEST(says_whether_an_app_could_harm_a_console)
{
    Desk desk;
    CHECK_EQUAL(desk.type({"safety", "TEST00001"}), 0);
    CHECK_CONTAINS(desk.printed, "Nothing risky was found");
    write_file(desk.package.folder / "harm.elf", helper_elf("harm"));
    CHECK_EQUAL(desk.type({"safety", "TEST00001", "--report", "look"}), 1);
    CHECK_CONTAINS(desk.printed, "Could damage a console");
    std::string page;
    REQUIRE(read_file(desk.temp / "look/index.html", &page));
    CHECK_CONTAINS(page, "danger");
    CHECK_CONTAINS(page, "/dev/sflash0");
    // A run says it as well, and passes or fails for other reasons.
    CHECK_EQUAL(desk.run("loader off\ntest One\nstart\n"), 0);
    CHECK_CONTAINS(desk.printed, "On a console: could damage a console");
}

TEST(fills_in_the_version_of_the_app)
{
    Desk desk;
    const std::string seen = "loader off\nwrite /data/seen.txt ${version}\n"
                             "test One\nstart\nexpect file /data/seen.txt is ";
    CHECK_EQUAL(desk.run(seen + "01.020.000\n"), 0);
    CHECK_EQUAL(desk.run(seen + "2\n", {"--define", "version=2"}), 0);
    write_file(desk.package.folder / "sce_sys" / "param.json", "{\"titleId\": \"TEST00001\"}");
    CHECK_EQUAL(desk.run(seen + "1\n"), 2);
    CHECK_CONTAINS(desk.printed, "there is no value for ${version}");
}

TEST(runs_a_folder_of_tests)
{
    Desk desk;
    write_file(desk.temp / "suite/b.ps5test", "loader off\ntest Second\nstart\n");
    write_file(desk.temp / "suite/a.ps5test", "loader off\ntest First\nstart\n");
    write_file(desk.temp / "suite/notes.txt", "not a test");
    CHECK_EQUAL(desk.type({"run", "TEST00001", "suite", "--program", text_of(own_program())}), 0);
    CHECK_CONTAINS(desk.printed, "Test 1 of 2: First");
    CHECK_CONTAINS(desk.printed, "Test 2 of 2: Second");
}

TEST(runs_several_tests_at_once)
{
    Desk desk;
    const std::string tests = "loader off\nwrite /data/where.txt ${address}\n"
                              "test Takes longer\nstart\nwait 1500ms\n"
                              "test Is quick\nstart\n"
                              "test Names the first\nstart\n"
                              "expect file /data/where.txt is 127.0.0.1\n"
                              "test Is alone\nalone\nstart\n"
                              "expect file /data/where.txt is ${address}\n"
                              "test Is the last\nstart\n";
    CHECK_EQUAL(desk.run(tests, {"--at-once", "3"}), 0);
    CHECK_CONTAINS(desk.printed, "5 tests, 3 at once");
    CHECK_CONTAINS(desk.printed, "   5 of 5  passed  Is alone (");
    CHECK_CONTAINS(desk.printed, "Passed: 5 of 5 tests passed");
    CHECK(desk.printed.find("Test 1 of") == std::string::npos);
    CHECK(fs::exists(desk.temp / "home/apps/TEST00001/console-3"));
    CHECK_CONTAINS(desk.file("ps5test-report/results.json"), "\"atOnce\": 3");
    CHECK_CONTAINS(desk.file("ps5test-report/index.html"), ", 3 tests at once</span>");
    // Whichever ended first, the results are in the order of the file.
    const std::string results = desk.file("ps5test-report/results.txt");
    std::size_t at = 0;
    for (const char *name :
         {"Takes longer", "Is quick", "Names the first", "Is alone", "Is the last"})
    {
        const std::size_t next = results.find(name);
        check(next != std::string::npos && next > at, __FILE__, __LINE__, name);
        at = next;
    }
}

TEST(tells_which_of_several_tests_failed)
{
    Desk desk;
    CHECK_EQUAL(desk.run("loader off\ntest Good\nstart\ntest Bad\nstart\n"
                         "expect file /data/none.txt within 100ms\n",
                         {"--at-once", "2"}),
                1);
    CHECK_CONTAINS(desk.printed, " of 2  FAILED  Bad (");
    CHECK_CONTAINS(desk.printed,
                   "          line 6: expect file /data/none.txt within 100ms: it is not there");
    CHECK_CONTAINS(desk.printed, "Failed: 1 of 2 tests passed");
    // One test has nothing to run beside it, and is told as it happens.
    CHECK_EQUAL(desk.run("loader off\ntest One\nstart\n", {"--at-once", "3"}), 0);
    CHECK_CONTAINS(desk.printed, "Test 1 of 1: One");
    CHECK_CONTAINS(desk.file("ps5test-report/results.json"), "\"atOnce\": 1");
    for (const char *wrong : {"0", "17", "many"})
    {
        CHECK_EQUAL(desk.run("loader off\ntest One\nstart\n", {"--at-once", wrong}), 2);
        CHECK_CONTAINS(desk.printed, "--at-once wants a number from 1 to 16");
    }
}

TEST(finds_its_own_folder_from_where_it_was_started)
{
    Desk desk;
    CHECK_EQUAL(desk.run("loader off\ntest One\nstart\n", {}, "own"), 0);
    CHECK(fs::exists(desk.temp / "own/apps/TEST00001/console"));
}

TEST(names_a_build_of_anyps5_without_the_way_to_it)
{
    const auto name = [](const char *folder)
    { return Home{"home", path_of(folder)}.engine_name(); };
    CHECK_EQUAL(name(""), anyps5_release().version);
    CHECK_EQUAL(name("/home/me/builds/new one"), "from new one");
    CHECK_EQUAL(name("/home/me/builds/new one/"), "from new one");
}

TEST(does_not_run_twice_at_once)
{
    Desk desk;
    std::string error;
    {
        HomeLock lock;
        REQUIRE(lock.take({desk.temp / "home", {}}, &error));
        CHECK_EQUAL(desk.run("loader off\ntest One\nstart\n"), 2);
        CHECK_CONTAINS(desk.printed, "another ps5test is at work");
        HomeLock second;
        CHECK(!second.take({desk.temp / "home", {}}, &error));
    }
    HomeLock again;
    CHECK(again.take({desk.temp / "home", {}}, &error));
}

TEST(opens_the_app_for_a_person)
{
    Desk desk;
    write_file(desk.temp / "a.ps5test",
               "loader off\nwrite /data/fake/mode.txt crash\ntest One\nstart\npress cross\n");
    // It ends at once here; the command waits a little for a helper to bring it back.
    CHECK_EQUAL(desk.type({"open", "TEST00001", "a.ps5test", "--program", text_of(own_program())}),
                0);
    CHECK_CONTAINS(desk.printed, "The app ended with an error (code 0x3)");
    CHECK_CONTAINS(desk.file("home/apps/TEST00001/logs/app-1.log"), "The stand-in app starts");
}

TEST(says_what_it_needs)
{
    Desk desk;
    CHECK_EQUAL(desk.type({"setup"}), 2);
    CHECK_CONTAINS(desk.printed, "https://github.com/boykopovar/AnyPS5/releases/download/");
    write_file(desk.temp / "a.ps5test", "test One\nstart\n");
    CHECK_EQUAL(desk.type({"run", "TEST00001", "a.ps5test"}), 2);
    CHECK_CONTAINS(desk.printed, "run \"ps5test setup\"");
    CHECK_EQUAL(desk.type({"run", "TEST00001", "a.ps5test", "--anyps5", "own-build"}), 2);
    CHECK_CONTAINS(desk.printed, "own-build is no AnyPS5 build");
}

TEST(installs_only_the_files_it_knows)
{
    Desk desk;
    CHECK_EQUAL(desk.type({"setup", "--from", "."}), 2);
    CHECK_CONTAINS(desk.printed, anyps5_release().converter.name);
    write_file(desk.temp / anyps5_release().converter.name, "something else");
    write_file(desk.temp / anyps5_release().libraries.name, "something else");
    CHECK_EQUAL(desk.type({"setup", "--from", "."}), 2);
    CHECK_CONTAINS(desk.printed, "is not the file AnyPS5 published");
    std::string error;
    CHECK(!engine_ready({desk.temp / "home", {}}, &error));
}

TEST(fetches_and_checks_what_it_fetched)
{
    // A web server that gives the same few bytes for every address, or none.
    Socket server;
    std::string error;
    REQUIRE(server.listen(0, &error));
    std::string answer = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nwrong";
    std::thread web(
        [&]
        {
            for (int request = 0; request < 3; ++request)
            {
                Socket peer = server.accept();
                char ignored[4096];
                peer.receive(ignored, sizeof(ignored));
                peer.send_all(request < 2 ? answer
                                          : "HTTP/1.1 404 Not Found\r\nContent-Length: "
                                            "0\r\nConnection: close\r\n\r\n");
                peer.finish_sending();
            }
        });
    const TempFolder temp;
    const Home home{temp / "home", {}};
    const std::string address = "http://127.0.0.1:" + std::to_string(server.port());
    const auto quiet = [](const std::string &) {};
    CHECK(!download_engine(home, address, quiet, &error));
    CHECK_CONTAINS(error, "is not the file AnyPS5 published (5 bytes");
    CHECK(!download_engine(home, address, quiet, &error));
    CHECK_CONTAINS(error, std::string("cannot fetch ") + anyps5_release().converter.name);
    CHECK_CONTAINS(error, "404");
    web.join();
    CHECK(!engine_ready(home, &error));
}

} // namespace tester::testing
