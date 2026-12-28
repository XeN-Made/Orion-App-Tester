// ORION App Tester - Tests: reading test files.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.hpp"

#include "script/script.hpp"

#include <random>
#include <set>
#include <string>
#include <vector>

namespace tester::testing
{
namespace
{

struct Read
{
    std::vector<Test> tests;
    std::vector<std::string> errors;
    bool good = false;

    std::string mistakes() const
    {
        std::string out;
        for (const std::string &error : errors)
            out += error + "\n";
        return out;
    }
};

Read read(const std::string &text, const Defines &defines = {},
          const fs::path &file = "tests/a.ps5test")
{
    Read result;
    result.good = parse_tests(text, file, defines, &result.tests, &result.errors);
    check(result.good == result.errors.empty(), __FILE__, __LINE__,
          "it says what is wrong exactly when something is");
    return result;
}

constexpr const char *kEverything = R"(# Lines above the first test are for all of them.
network open
firmware 9.60
game PPSA90001 Blue Harbor
write /data/shared.txt for everybody

test Does it all
loader on
set MY_VARIABLE some value
copy files/a.bin to /data/a file.bin
write /data/list.txt
  first
    indented

  last

size /data/a film.mkv 1.5 GB
remove /data/old
drive /mnt/usb0 64GB free 20GB
listen 2121
write /data/a list.txt
  one line
serve 8080 /games after 2s [1, 2]
serve 8080 /games/1/cover from files/cover.png
serve 8080 /saves error 403 not yours
serve 8080 /list
  [
    3
  ]
send /data/homebrew/TEST00001/helper.elf
send local.elf
start within 90s
wait 1.5s
rest 8h
press cross
press up, l1+r1 3 times
hold options 2s
stick left up-right 300ms
picture The library
picture The library like library.png within 12%
unplug /mnt/usb0
expect file /data/a.txt
expect no file /data/b.txt within 2s
expect file /data/c.txt contains one is two within 3s
expect file /data/d.txt is 5
expect file /data/e.txt has fewer than 20 lines
expect file /data/f.bin is smaller than 2MB
expect file /data/g.bin is larger than 1KB
expect helper a.elf
expect helper a.elf ends with code 3 within 1m
expect message Ready
expect no message
expect no message Error for 2s
expect game PPSA90001 with level=3
expect no game
expect app within 40s
expect closed
expect log all good
expect speed 50 for 3s
expect request 8080 /games?page=2 within 5s
expect request 8080 /list once
expect no request 8080 /saves for 2s
close game
close app

test Another one
loader off
start
)";

} // namespace

TEST(reads_a_whole_file)
{
    const Read got = read(kEverything);
    CHECK_EQUAL(got.mistakes(), "");
    REQUIRE(got.tests.size() == 2);
    const Test &test = got.tests[0];
    CHECK_EQUAL(test.name, "Does it all");
    CHECK_EQUAL(test.line, 7);
    CHECK(test.loader && test.open_network);
    CHECK_EQUAL(test.firmware, 0x09600000u);
    REQUIRE(test.variables.size() == 1);
    CHECK(test.variables[0].first == "MY_VARIABLE" && test.variables[0].second == "some value");
    REQUIRE(test.steps.size() == 48);
    std::size_t at = 0;
    const auto next = [&]() -> const Step & { return test.steps[at++]; };
    {
        const Step &game = next();
        CHECK(game.act == Act::game && game.path == "PPSA90001" && game.text == "Blue Harbor" &&
              game.line == 4);
        const Step &shared = next();
        CHECK(shared.act == Act::write && shared.path == "/data/shared.txt" &&
              shared.text == "for everybody\n");
        const Step &copy = next();
        CHECK(copy.act == Act::copy && text_of(copy.pc) == "tests/files/a.bin" &&
              copy.path == "/data/a file.bin");
        const Step &list = next();
        CHECK(list.act == Act::write && list.path == "/data/list.txt");
        CHECK_EQUAL(list.text, "first\n  indented\n\nlast\n");
        const Step &film = next();
        CHECK(film.act == Act::size && film.path == "/data/a film.mkv" && film.size == 1500000000);
        CHECK(next().act == Act::remove);
        const Step &drive = next();
        CHECK(drive.act == Act::drive && drive.size == 64000000000 &&
              drive.available == 20000000000);
        const Step &listen = next();
        CHECK(listen.act == Act::listen && listen.number == 2121.0);
        const Step &spaced = next();
        CHECK(spaced.act == Act::write && spaced.path == "/data/a list.txt" &&
              spaced.text == "one line\n");
        const Step &games = next();
        CHECK(games.act == Act::serve && games.number == 8080.0 && games.path == "/games" &&
              games.text == "[1, 2]" && games.time == 2000 && games.status == 200);
        const Step &cover = next();
        CHECK(cover.path == "/games/1/cover" && text_of(cover.pc) == "tests/files/cover.png" &&
              cover.time == 0);
        const Step &saves = next();
        CHECK(saves.status == 403 && saves.text == "not yours");
        CHECK_EQUAL(next().text, "[\n  3\n]\n");
        const Step &sent = next();
        CHECK(sent.act == Act::send && sent.path == "/data/homebrew/TEST00001/helper.elf" &&
              sent.pc.empty());
        const Step &local = next();
        CHECK(local.act == Act::send && local.path.empty() &&
              text_of(local.pc) == "tests/local.elf");
        const Step &start = next();
        CHECK(start.act == Act::start && start.within == 90000);
        const Step &wait = next();
        CHECK(wait.act == Act::wait && wait.time == 1500);
        const Step &rest = next();
        CHECK(rest.act == Act::rest && rest.time == 28800000);
    }
    {
        const Step &press = next();
        CHECK(press.act == Act::press && press.holds.size() == 1 &&
              press.holds[0].buttons == 0x4000);
        const Step &several = next();
        REQUIRE(several.holds.size() == 6);
        CHECK(several.holds[0].buttons == 0x10 && several.holds[1].buttons == 0xC00 &&
              several.holds[5].buttons == 0xC00);
        const Step &hold = next();
        CHECK(hold.holds[0].buttons == 0x8 && hold.time == 2000);
        const Step &stick = next();
        CHECK(stick.holds[0].buttons == 0 && stick.time == 300);
        CHECK((stick.holds[0].sticks == std::array<int, 4>{255, 0, 128, 128}));
        const Step &picture = next();
        CHECK(picture.act == Act::picture && picture.text == "The library" && picture.pc.empty());
        const Step &like = next();
        CHECK(like.text == "The library" && text_of(like.pc) == "tests/library.png" &&
              like.number == 12.0);
        CHECK(next().act == Act::unplug);
    }
    {
        const Step &there = next();
        CHECK(there.act == Act::expect && there.thing == Thing::file &&
              there.match == Match::there && !there.no && there.within == 10000);
        const Step &gone = next();
        CHECK(gone.thing == Thing::file && gone.no && gone.path == "/data/b.txt" &&
              gone.within == 2000);
        const Step &contains = next();
        CHECK(contains.match == Match::contains && contains.path == "/data/c.txt" &&
              contains.text == "one is two" && contains.within == 3000);
        const Step &is = next();
        CHECK(is.match == Match::is && is.path == "/data/d.txt" && is.text == "5");
        const Step &lines = next();
        CHECK(lines.match == Match::fewer_lines && lines.number == 20.0);
        const Step &smaller = next();
        CHECK(smaller.match == Match::smaller && smaller.size == 2000000 &&
              smaller.path == "/data/f.bin");
        const Step &larger = next();
        CHECK(larger.match == Match::larger && larger.size == 1000);
    }
    {
        const Step &sent = next();
        CHECK(sent.thing == Thing::helper && sent.text == "a.elf");
        const Step &ended = next();
        CHECK(ended.thing == Thing::helper_ends && ended.number == 3.0 && ended.within == 60000);
        const Step &message = next();
        CHECK(message.thing == Thing::message && message.text == "Ready");
        const Step &none = next();
        CHECK(none.thing == Thing::message && none.no && none.text.empty() && none.time == 0);
        const Step &watched = next();
        CHECK(watched.no && watched.text == "Error" && watched.time == 2000);
        const Step &game = next();
        CHECK(game.thing == Thing::game && game.text == "PPSA90001" && game.with == "level=3");
        const Step &no_game = next();
        CHECK(no_game.thing == Thing::game && no_game.no);
        const Step &app = next();
        CHECK(app.thing == Thing::app && app.within == 40000);
        const Step &closed = next();
        CHECK(closed.thing == Thing::closed && closed.within == 60000);
        const Step &log = next();
        CHECK(log.thing == Thing::log && log.text == "all good");
        const Step &speed = next();
        CHECK(speed.thing == Thing::speed && speed.number == 50.0 && speed.time == 3000);
        const Step &request = next();
        CHECK(request.thing == Thing::request && request.number == 8080.0 &&
              request.path == "/games?page=2" && request.within == 5000 && !request.once);
        CHECK(next().once);
        const Step &unasked = next();
        CHECK(unasked.thing == Thing::request && unasked.no && unasked.time == 2000);
        CHECK(next().act == Act::close_game);
        CHECK(next().act == Act::close_app);
    }
    // The second test has the shared lines, and nothing of the first.
    const Test &other = got.tests[1];
    CHECK(!other.loader && other.open_network && other.variables.empty());
    CHECK_EQUAL(other.steps.size(), 3u);
}

TEST(says_what_is_wrong_and_where)
{
    struct
    {
        const char *line;
        const char *says;
    } const wrong[] = {
        {"pres cross", "there is no step \"pres\"; did you mean \"press\"?"},
        {"dance", "there is no step \"dance\""},
        {"press crss", "there is no button \"crss\"; there are cross, circle"},
        {"press cross 0 times", "from 1 to 500"},
        {"hold cross", "at most 5s"},
        {"hold cross 6s", "at most 5s"},
        {"stick left up-down 1s", "the directions are"},
        {"stick up 1s", "stick <left or right>"},
        {"wait 5", "wait <time>"},
        {"wait", "wait <time>"},
        {"write data/a.txt x", "a path on the console begins with \"/\""},
        {"write /data/../a.txt x", "has no \"..\" in it"},
        {"remove /", "a path on the console"},
        {"copy a.txt /data/a.txt", "copy <file or folder on this PC> to"},
        {"size /data/film.mkv", "size <path> <size>"},
        {"size 1.5GB", "size <path> <size>"},
        {"size film.mkv 1.5GB", "begins with"},
        {"size /data/film.mkv large", "size <path> <size>"},
        {"drive /mnt/usb0", "drive <path> <size>"},
        {"drive /mnt/usb0 1GB free 2GB", "drive <path> <size>"},
        {"game PPSA1 Name", "game <title ID> <name>"},
        {"game PPSA90001", "game <title ID> <name>"},
        {"send", "send <helper program>"},
        {"listen 99999", "listen <port>"},
        {"serve /games 1", "serve <port> <address> <text>"},
        {"serve 8080 games 1", "serve <port> <address> <text>"},
        {"serve 8080 /games after lunch 1", "after <time>"},
        {"serve 8080 /games error 200", "a number from 400 to 599"},
        {"serve 8080 /games 1\n  2", "serve <port> <address> <text>"},
        {"expect request /games", "expect request <port> <address>"},
        {"expect request 8080 /games twice", "with \"once\""},
        {"expect no request 8080 /games once", "with \"once\""},
        {"start now", "takes nothing but \"within <time>\""},
        {"picture", "a picture needs a name"},
        {"picture a like b.png within 5", "within <number>%"},
        {"close window", "close game"},
        {"expect", "a test cannot expect \"\""},
        {"expect filee /data/a", "did you mean \"file\"?"},
        {"expect file data/a.txt", "expect file <path>"},
        {"expect file /data/a.txt has fewer than many lines", "expect file <path>"},
        {"expect file /data/a.txt for 2s", "\"for\" is not for files"},
        {"expect no message x within 2s", "write \"for <time>\""},
        {"expect message", "expect message <part of its text>"},
        {"expect helper", "expect helper <file name>"},
        {"expect helper a.elf ends badly", "ends with code <number>"},
        {"expect game Blue Harbor", "expect game <title ID>"},
        {"expect no app", "expect closed"},
        {"expect speed fast", "expect speed <frames per second>"},
        {"loader maybe", "belongs before the first \"start\""},
        {"  indented", "continues a \"write\" or \"serve\" above it"},
        {"include nothing.ps5test", "nothing.ps5test"},
        {"write /data/a.txt ${user}", "there is no value for ${user}"},
        {"write /data/a.txt ${user", "there is no value for ${user"},
        {"define", "write \"define <name> <value>\""},
        {"define pace=quick", "write \"define <name> <value>\""},
        {"define address 127.0.0.9", "what ${address} stands for is not for a test to say"},
        {"define version 02.000.000", "what ${version} stands for is not for a test to say"},
    };
    for (const auto &each : wrong)
    {
        const Read got = read(std::string("test One\nstart\n") + each.line + "\n");
        check(got.errors.size() == 1, __FILE__, __LINE__,
              std::string(each.line) + ": one mistake, not " + got.mistakes());
        check_contains(got.mistakes(), "tests/a.ps5test:3: ", __FILE__, __LINE__, each.line);
        check_contains(got.mistakes(), each.says, __FILE__, __LINE__, each.line);
    }
}

TEST(says_what_is_wrong_with_a_setting)
{
    for (const auto &[line, says] : {std::pair{"loader maybe", "loader on"},
                                     {"network ajar", "network open"},
                                     {"alone please", "with nothing behind it"},
                                     {"firmware 9", "firmware 9.60"},
                                     {"set A=1", "set <VARIABLE> <value>"}})
    {
        const Read got = read(std::string("test One\n") + line + "\nstart\n");
        check_contains(got.mistakes(), "tests/a.ps5test:2: ", __FILE__, __LINE__, line);
        check_contains(got.mistakes(), says, __FILE__, __LINE__, line);
    }
}

TEST(knows_which_test_runs_alone)
{
    const Read got = read("test One\nalone\nstart\ntest Two\nstart\n");
    CHECK_EQUAL(got.mistakes(), "");
    REQUIRE(got.tests.size() == 2);
    CHECK(got.tests[0].alone && !got.tests[1].alone);
}

TEST(wants_a_test_that_runs_something)
{
    CHECK_CONTAINS(read("").mistakes(), "there is no test in it");
    CHECK_CONTAINS(read("start\n").mistakes(), "there is no test in it");
    CHECK_CONTAINS(read("test\nstart\n").mistakes(), "a test needs a name");
    CHECK_CONTAINS(read("test One\nwait 1s\n").mistakes(), "runs nothing");
    CHECK_EQUAL(read("test One\nsend a.elf\n").mistakes(), "");
    CHECK_CONTAINS(read("test One\nloader off\nsend a.elf\nstart\n").mistakes(),
                   "a.ps5test:3: there is no loader to send it to");
}

TEST(tells_every_mistake_at_once)
{
    const Read got = read("test One\nstrat\npress a\nstart\nwait\n");
    CHECK_EQUAL(got.errors.size(), 3u);
    CHECK_CONTAINS(got.mistakes(), "did you mean \"start\"?");
}

TEST(includes_other_files)
{
    TempFolder temp;
    write_file(temp / "shared/base.txt", "game PPSA90001 Blue Harbor\ninclude deeper.txt\n");
    write_file(temp / "shared/deeper.txt",
               "write /data/deep.txt ${what}\ncopy near.bin to /data/near.bin\n");
    const Read got = read("include shared/base.txt\ntest One\nstart\n", {{"what", "in the deep"}},
                          temp / "a.ps5test");
    CHECK_EQUAL(got.mistakes(), "");
    REQUIRE(got.tests.size() == 1 && got.tests[0].steps.size() == 4);
    CHECK_EQUAL(got.tests[0].steps[1].text, "in the deep\n");
    // A path is looked for beside the file that names it.
    CHECK_EQUAL(text_of(got.tests[0].steps[2].pc), text_of(temp / "shared/near.bin"));
    write_file(temp / "circle.txt", "include circle.txt\n");
    CHECK_CONTAINS(read("include circle.txt\ntest One\nstart\n", {}, temp / "a.ps5test").mistakes(),
                   "include each other in a circle");
    // A mistake is told with the file it is in.
    write_file(temp / "bad.txt", "\ndrive\n");
    CHECK_CONTAINS(read("include bad.txt\ntest One\nstart\n", {}, temp / "a.ps5test").mistakes(),
                   "bad.txt:2: ");
}

TEST(fills_in_what_a_name_stands_for)
{
    TempFolder temp;
    write_file(temp / "base.txt", "define pace usual\nwrite /data/pace.txt ${pace}\n");
    const std::string text = "include base.txt\n"
                             "define who the ${pace} two\n"
                             "define nobody\n"
                             "test One\nstart\nwrite /data/a.txt for ${who}${nobody}\n"
                             "define who all\n"
                             "test Two\nstart\nwrite /data/a.txt\n    for ${who}\n";
    const Read own = read(text, {{"other", "x"}}, temp / "a.ps5test");
    CHECK_EQUAL(own.mistakes(), "");
    REQUIRE(own.tests.size() == 2 && own.tests[0].steps.size() == 3);
    CHECK_EQUAL(own.tests[0].steps[0].text, "usual\n");
    CHECK_EQUAL(own.tests[0].steps[2].text, "for the usual two\n");
    CHECK_EQUAL(own.tests[1].steps[2].text, "for all\n");
    // The command line comes first, and is told which of its names were of use.
    std::vector<Test> tests;
    std::vector<std::string> errors;
    std::set<std::string> used;
    CHECK(parse_tests(text, temp / "a.ps5test", {{"pace", "quick"}, {"other", "x"}}, &tests,
                      &errors, &used));
    REQUIRE(tests.size() == 2 && tests[0].steps.size() == 3);
    CHECK_EQUAL(tests[0].steps[0].text, "quick\n");
    CHECK_EQUAL(tests[0].steps[2].text, "for the quick two\n");
    CHECK(used == std::set<std::string>{"pace"});
}

TEST(keeps_text_as_it_is_written)
{
    const Read got = read("test One\nwrite /data/a.txt\n\tone\n\t\ttwo # not a comment\n\nwrite "
                          "/data/b.txt { \"a\": 1 }  \nwrite /data/empty.txt\nstart\n");
    CHECK_EQUAL(got.mistakes(), "");
    REQUIRE(got.tests.size() == 1 && got.tests[0].steps.size() == 4);
    CHECK_EQUAL(got.tests[0].steps[0].text, "one\n\ttwo # not a comment\n");
    CHECK_EQUAL(got.tests[0].steps[1].text, "{ \"a\": 1 }\n");
    CHECK_EQUAL(got.tests[0].steps[2].text, "");
}

TEST(reads_a_file_from_windows)
{
    const Read got = read("test One\r\nwrite /data/a.txt\r\n  text\r\nstart\r\n");
    CHECK_EQUAL(got.mistakes(), "");
    REQUIRE(got.tests.size() == 1);
    CHECK_EQUAL(got.tests[0].name, "One");
    CHECK_EQUAL(got.tests[0].steps[0].text, "text\n");
}

TEST(survives_any_text)
{
    const std::string good = kEverything;
    std::mt19937 random(1);
    for (int round = 0; round < 1500; ++round)
    {
        std::string text = good;
        for (int i = 0; i < 6; ++i)
        {
            const std::size_t at = random() % text.size();
            switch (random() % 4)
            {
            case 0:
                text[at] = static_cast<char>(random());
                break;
            case 1:
                text.erase(at, random() % 30);
                break;
            case 2:
                text.insert(at, text.substr(random() % text.size(), random() % 20));
                break;
            default:
                text.insert(at, 1, "\n \t+,-%${}/."[random() % 12]);
            }
        }
        read(text);
    }
}

} // namespace tester::testing
