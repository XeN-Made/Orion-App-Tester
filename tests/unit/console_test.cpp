// ORION App Tester - Tests: the console around the app.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "base/net.hpp"
#include "base/text.hpp"

#include <algorithm>
#include <chrono>
#include <thread>

namespace tester::testing
{

TEST(plays_a_game_and_comes_back)
{
    Stage stage;
    REQUIRE_MESSAGE(stage.good, stage.error);
    stage.write("/data/homebrew/PPSA90001/eboot.bin", "a game");
    stage.write("/data/homebrew/PPSA90001/sce_sys/param.json",
                "{\"localizedParameters\": {\"en-US\": {\"titleName\": \"Blue Harbor\"}}}");
    stage.write("/data/launch.txt", "PPSA90001\nTEST00001\n");
    REQUIRE_MESSAGE(stage.app->start(&stage.error), stage.error);
    REQUIRE(stage.wait([&] { return stage.app->drawing(); }));
    REQUIRE_MESSAGE(stage.app->press({button_mask("cross")}, 80, &stage.error), stage.error);
    REQUIRE(stage.wait([&] { return stage.console->game_in_front() == "PPSA90001"; }));
    CHECK(!stage.app->running());
    const std::vector<TitleStart> starts = stage.console->title_starts();
    REQUIRE(!starts.empty());
    CHECK_EQUAL(starts.back().title, "PPSA90001");
    CHECK(starts.back().accepted);
    CHECK(starts.back().arguments == std::vector<std::string>{"level=3"});
    REQUIRE(stage.console->messages().size() == 1);
    CHECK_EQUAL(stage.console->messages()[0].text, "PPSA90001 is starting");
    CHECK_EQUAL(stage.console->messages()[0].by,
                "launch.elf"); // known by its contents, though it came without a name
    // The helper looks every 20 ms which app is in front; no player is faster than that.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(stage.console->close_game());
    CHECK(!stage.console->close_game());
    REQUIRE(stage.wait([&] { return stage.app->running() && stage.app->drawing(); }));
    CHECK_EQUAL(stage.app->starts(), 2);
    CHECK(stage.helper_ends());
    CHECK_EQUAL(stage.exit_code, 0);
    CHECK_CONTAINS(stage.events(Kind::title),
                   "Blue Harbor (PPSA90001) starts with \"level=3\", by launch.elf");
    CHECK_EQUAL(stage.events(Kind::crash), "");
    CHECK_EQUAL(stage.read("/data/fake/starts.txt"), "start\nstart\n");
}

TEST(refuses_a_title_it_does_not_have)
{
    Stage stage;
    REQUIRE_MESSAGE(stage.good, stage.error);
    stage.write("/data/launch.txt", "PPSA99999\n");
    REQUIRE(stage.send("launch") && stage.helper_ends());
    CHECK_EQUAL(stage.exit_code, 1);
    CHECK_EQUAL(stage.read("/data/launched.txt"), "PPSA99999 0x80940031\n");
    CHECK_CONTAINS(stage.events(Kind::title),
                   "PPSA99999 was not started for launch.elf: it is not installed (0x80940031)");
}

TEST(refuses_a_title_while_another_is_in_front)
{
    Stage stage;
    REQUIRE_MESSAGE(stage.good, stage.error);
    stage.write("/data/homebrew/PPSA90001/eboot.bin", "a game");
    stage.write("/data/launch.txt", "PPSA90001\n");
    REQUIRE_MESSAGE(stage.app->start(&stage.error), stage.error);
    REQUIRE(stage.send("launch"));
    // The file is there a moment before its line is.
    REQUIRE(stage.wait([&] { return contains(stage.read("/data/launched.txt"), "\n"); }));
    CHECK_EQUAL(stage.read("/data/launched.txt"), "with the app in front 0x8094000f\n");
    CHECK_EQUAL(stage.console->game_in_front(), "");
    stage.app->close();
    CHECK(stage.wait([&] { return stage.console->game_in_front() == "PPSA90001"; }));
}

TEST(takes_only_programs_at_the_loader)
{
    int port = 0;
    Stage stage([&](ConsoleSettings &settings) { port = settings.loader_port; });
    REQUIRE_MESSAGE(stage.good, stage.error);
    {
        Socket only_looking;
        CHECK(only_looking.connect(port, &stage.error));
    }
    Socket wrong;
    REQUIRE(wrong.connect(port, &stage.error));
    wrong.send_all("this is no program");
    wrong.finish_sending();
    CHECK(stage.wait(
        [&]
        {
            return contains(stage.events(Kind::warning),
                            "The loader was sent 18 bytes that is no ELF program");
        }));
    CHECK(stage.console->helpers().empty());
}

TEST(gives_the_senders_connection_what_the_helper_prints)
{
    int port = 0;
    Stage stage([&](ConsoleSettings &settings) { port = settings.loader_port; });
    REQUIRE_MESSAGE(stage.good, stage.error);
    stage.write("/data/fault.txt", "code\n");
    Socket sender;
    REQUIRE(sender.connect(port, &stage.error));
    CHECK(sender.send_all(helper_elf("faults")));
    sender.finish_sending();
    std::string line;
    CHECK(LineReader(sender).next(&line));
    CHECK_EQUAL(line, "about to fail: code");
    CHECK(stage.helper_ends());
    CHECK_EQUAL(stage.console->helpers()[0].name, "unknown helper");
}

TEST(has_no_loader_when_the_test_says_so)
{
    int port = 0;
    Stage stage(
        [&](ConsoleSettings &settings)
        {
            settings.loader = false;
            port = settings.loader_port;
        });
    REQUIRE_MESSAGE(stage.good, stage.error);
    Socket sender;
    CHECK(!sender.connect(port, &stage.error));
}

TEST(says_when_its_port_is_taken)
{
    Socket other;
    std::string error;
    REQUIRE(other.listen(0, &error));
    const Stage stage([&](ConsoleSettings &settings) { settings.loader_port = other.port(); });
    CHECK(!stage.good);
    CHECK_CONTAINS(stage.error, "The test console's ELF loader needs this port");
}

TEST(stands_in_for_another_server)
{
    Stage stage;
    REQUIRE_MESSAGE(stage.good, stage.error);
    const int port = free_port();
    REQUIRE_MESSAGE(stage.console->answer_on(port, &stage.error), stage.error);
    for (int i = 0; i < 3; ++i)
    {
        Socket client;
        CHECK(client.connect(port, &stage.error));
        CHECK(client.send_all("USER anonymous\r\n"));
        CHECK(!client.readable(50));
    }
}

TEST(answers_the_web_as_the_test_says)
{
    Stage stage;
    REQUIRE_MESSAGE(stage.good, stage.error);
    const int port = free_port();
    const auto serve = [&](const WebAnswer &answer)
    { check(stage.console->serve(port, answer, &stage.error), __FILE__, __LINE__, stage.error); };
    const auto ask = [&](const std::string &request)
    {
        Socket client;
        std::string got;
        CHECK(client.connect(port, &stage.error) && client.send_all(request));
        char buffer[256];
        for (int size = 0; (size = client.receive(buffer, sizeof(buffer))) > 0;)
            got.append(buffer, static_cast<std::size_t>(size));
        return got;
    };
    const std::string rest = " HTTP/1.1\r\nHost: here\r\n\r\n";
    serve({"/games", 200, "[1, 2]", 0});
    serve({"/games/1", 200, "\x89PNG and more", 0});
    serve({"/saves", 403, "", 0});
    serve({"/slow", 200, "at last", 200});
    CHECK_EQUAL(ask("GET /games?page=2" + rest),
                "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 6\r\n"
                "Connection: close\r\n\r\n[1, 2]");
    // The longest address counts, and what is sent along is not in the way.
    const std::string cover = ask("POST http://127.0.0.1/games/1/cover HTTP/1.1\r\n"
                                  "content-length: 5\r\n\r\nhello");
    CHECK_CONTAINS(cover, "Content-Type: image/png");
    CHECK_CONTAINS(cover, "PNG and more");
    CHECK_CONTAINS(ask("GET /saves" + rest), "HTTP/1.1 403 Error\r\n");
    CHECK_CONTAINS(ask("GET /elsewhere" + rest), "HTTP/1.1 404 Error\r\n");
    const std::string head = ask("HEAD /games" + rest);
    CHECK_CONTAINS(head, "Content-Length: 6\r\n");
    CHECK(head.ends_with("\r\n\r\n"));
    const std::int64_t before = stage.timeline.now();
    CHECK_CONTAINS(ask("GET /slow" + rest), "at last");
    CHECK(stage.timeline.now() - before >= 200);
    CHECK_EQUAL(ask("no request at all\r\n\r\n"), "");
    // A new answer takes the old one's place.
    serve({"/saves", 200, "[]", 0});
    CHECK_CONTAINS(ask("GET /saves" + rest), "\r\n\r\n[]");
    CHECK_EQUAL(stage.console->asked(port, "/games"), 3);
    CHECK_EQUAL(stage.console->asked(port, "/games/1"), 1);
    CHECK_EQUAL(stage.console->asked(port, "/saves"), 2);
    CHECK_EQUAL(stage.console->asked(port, "/never"), 0);
    CHECK_EQUAL(stage.console->asked(port + 1, "/games"), 0);
    const std::string told = stage.events(Kind::web);
    CHECK_CONTAINS(told, format("GET /games?page=2 on port %d: 200, 6 bytes", port));
    CHECK_CONTAINS(told, "200, 7 bytes after 200 ms");
    CHECK_CONTAINS(told, "404, the test has no answer for it");
    // A port that another program has.
    Socket other;
    REQUIRE(other.listen(0, &stage.error));
    CHECK(!stage.console->serve(other.port(), {"/", 200, "", 0}, &stage.error));
    CHECK_CONTAINS(stage.error, "cannot listen on");
}

} // namespace tester::testing
