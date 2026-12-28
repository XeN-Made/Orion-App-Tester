// PS5 App Tester - Tests: text, files, pictures, archives, other programs.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.hpp"

#include "base/json.hpp"
#include "base/net.hpp"
#include "base/picture.hpp"
#include "base/process.hpp"
#include "base/sha256.hpp"
#include "base/text.hpp"
#include "base/zip.hpp"

#include <atomic>
#include <chrono>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#include <sys/stat.h>
#endif

namespace tester::testing
{
namespace
{

using Lines = std::vector<std::string>;

// What a file takes on the drive, which is less than its size when it has holes.
std::uint64_t room_taken(const fs::path &file)
{
#ifdef _WIN32
    DWORD high = 0;
    const DWORD low = GetCompressedFileSizeW(file.c_str(), &high);
    return (static_cast<std::uint64_t>(high) << 32) | low;
#else
    struct stat info = {};
    return ::stat(file.c_str(), &info) == 0 ? static_cast<std::uint64_t>(info.st_blocks) * 512 : 0;
#endif
}

std::string joined(const Lines &lines)
{
    std::string out;
    for (const std::string &line : lines)
        out += "[" + line + "]";
    return out;
}

template <typename T> std::string little(T value)
{
    std::string out;
    for (std::size_t i = 0; i < sizeof(T); ++i)
        out += static_cast<char>((static_cast<std::uint64_t>(value) >> (8 * i)) & 0xFF);
    return out;
}

struct Packed
{
    std::string name;
    std::string bytes;
    bool deflated = false;
};

// A ZIP file as other programs write it, except that nothing in it gets smaller.
std::string make_zip(const std::vector<Packed> &files)
{
    std::string body;
    std::string list;
    for (const Packed &file : files)
    {
        std::string stored = file.bytes;
        if (file.deflated) // one block of the kind that holds its bytes as they are
        {
            const auto size = static_cast<std::uint16_t>(file.bytes.size());
            stored = "\x01" + little(size) + little(static_cast<std::uint16_t>(~size)) + file.bytes;
        }
        const std::uint16_t method = file.deflated ? 8 : 0;
        const std::string about = little(std::uint32_t{0}) + little(std::uint32_t{0}) +
                                  little(static_cast<std::uint32_t>(stored.size())) +
                                  little(static_cast<std::uint32_t>(file.bytes.size())) +
                                  little(static_cast<std::uint16_t>(file.name.size()));
        list += little(std::uint32_t{0x02014b50}) + little(std::uint16_t{20}) +
                little(std::uint16_t{20}) + little(std::uint16_t{0}) + little(method) + about +
                little(std::uint16_t{0}) + little(std::uint16_t{0}) + little(std::uint16_t{0}) +
                little(std::uint16_t{0}) + little(std::uint32_t{0}) +
                little(static_cast<std::uint32_t>(body.size())) + file.name;
        body += little(std::uint32_t{0x04034b50}) + little(std::uint16_t{20}) +
                little(std::uint16_t{0}) + little(method) + about + little(std::uint16_t{0}) +
                file.name + stored;
    }
    const auto count = static_cast<std::uint16_t>(files.size());
    return body + list + little(std::uint32_t{0x06054b50}) + little(std::uint16_t{0}) +
           little(std::uint16_t{0}) + little(count) + little(count) +
           little(static_cast<std::uint32_t>(list.size())) +
           little(static_cast<std::uint32_t>(body.size())) + little(std::uint16_t{0});
}

Picture bars(int width, int height, int bar)
{
    Picture picture;
    picture.width = width;
    picture.height = height;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const bool lit = x * 10 / width == bar;
            const auto shade = static_cast<std::uint8_t>(lit ? 230 : 30 + y * 60 / height);
            picture.rgba.insert(picture.rgba.end(),
                                {shade, shade, static_cast<std::uint8_t>(lit ? 40 : 90), 255});
        }
    return picture;
}

bool process_there(long id)
{
#ifdef _WIN32
    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(id));
    if (process == nullptr)
        return false;
    const bool there = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return there;
#else
    return ::kill(static_cast<pid_t>(id), 0) == 0;
#endif
}

} // namespace

TEST(trims_and_splits)
{
    CHECK_EQUAL(trim("  a b \r\n\t"), "a b");
    CHECK_EQUAL(trim(" \t "), "");
    CHECK_EQUAL(joined(split("a,b,,c,", ',')), "[a][b][][c][]");
    CHECK_EQUAL(joined(split("", ',')), "[]");
    CHECK_EQUAL(joined(lines_of("one\r\ntwo\n\nthree")), "[one][two][][three]");
    CHECK_EQUAL(joined(lines_of("one\n")), "[one]");
    CHECK_EQUAL(joined(lines_of("")), "");
    CHECK_EQUAL(replace_all("a-b-c", "-", "--"), "a--b--c");
    CHECK_EQUAL(plain_blanks("/data\t 825  12"), "/data 825 12");
}

TEST(reads_and_shows_times)
{
    struct
    {
        const char *text;
        std::int64_t milliseconds;
    } const good[] = {{"500ms", 500}, {"2s", 2000},     {"1.5 s", 1500},
                      {"3m", 180000}, {"8h", 28800000}, {" 2 s ", 2000}};
    std::int64_t got = 0;
    for (const auto &each : good)
    {
        CHECK(parse_duration(each.text, &got));
        CHECK_EQUAL(got, each.milliseconds);
    }
    for (const char *bad : {"", "5", "s", "-1s", "1x", "1 2s", "1s later", "nan s", "1e99h"})
        check(!parse_duration(bad, &got), __FILE__, __LINE__,
              std::string("taken as a time: ") + bad);
    CHECK_EQUAL(show_duration(350), "350 ms");
    CHECK_EQUAL(show_duration(4240), "4.2 s");
    CHECK_EQUAL(show_duration(185000), "3 min 5 s");
    CHECK_EQUAL(show_duration(28800000), "8 h 0 min");
}

TEST(reads_and_shows_sizes)
{
    std::uint64_t got = 0;
    CHECK(parse_size("64GB", &got) && got == 64000000000);
    CHECK(parse_size("1.5 TB", &got) && got == 1500000000000);
    CHECK(parse_size("12 bytes", &got) && got == 12);
    for (const char *bad : {"", "GB", "-1GB", "5 parsecs", "5", "1e300 TB"})
        check(!parse_size(bad, &got), __FILE__, __LINE__, std::string("taken as a size: ") + bad);
    CHECK_EQUAL(show_size(12), "12 bytes");
    CHECK_EQUAL(show_size(64000000000), "64.0 GB");
}

TEST(sends_any_text_as_one_field)
{
    for (const std::string text :
         {"plain", "a\tb\r\nc%09%", "", "\xC3\xBC \xE2\x82\xAC", "%", "%zz"})
    {
        const std::string sent = escape_field(text);
        CHECK(sent.find_first_of("\t\r\n") == std::string::npos);
        CHECK_EQUAL(unescape_field(sent), text);
    }
    CHECK_EQUAL(unescape_field("%"), "%");
    CHECK_EQUAL(unescape_field("%4"), "%4");
}

TEST(makes_names_that_are_safe_as_files)
{
    const std::string name = file_name_for("Plays \"a game\": yes/no? <\\|*>\n");
    CHECK(!name.empty() && name.find_first_of("\\/:*?\"<>|\n") == std::string::npos);
    for (const char *odd : {"..", ".", "", "/", "   "})
    {
        const std::string made = file_name_for(odd);
        CHECK(!made.empty() && made != "." && made != "..");
    }
    CHECK_EQUAL(file_name_for("PPSA90001"), "PPSA90001");
}

TEST(escapes_text_for_a_page)
{
    CHECK_EQUAL(html_escape("<b>\"a\" & 'b'</b>"),
                "&lt;b&gt;&quot;a&quot; &amp; &#39;b&#39;&lt;/b&gt;");
}

TEST(hashes_as_everybody_does)
{
    CHECK_EQUAL(sha256_hex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK_EQUAL(sha256_hex("abc"),
                "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_EQUAL(sha256_hex(std::string(1000000, 'a')),
                "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(reads_json)
{
    json::Value value;
    std::string error;
    REQUIRE(json::parse("\xEF\xBB\xBF{\"a\": [1, -2.5e2, true, null], \"b\": {\"c\": "
                        "\"\\u00fc\\n\\ud83d\\ude00\"}}",
                        &value, &error));
    CHECK_EQUAL(value["a"].size(), 4u);
    CHECK_EQUAL(value["a"][1].number_or(0), -250.0);
    CHECK(value["a"][2].bool_or(false));
    CHECK_EQUAL(value["b"]["c"].string_or(""), "\xC3\xBC\n\xF0\x9F\x98\x80");
    CHECK_EQUAL(value["nothing"]["at"]["all"].string_or("none"), "none");
    for (const std::string text : {"\"a\\\"b\\\\c\"", "\"tab\\there\""})
    {
        json::Value read;
        CHECK(json::parse(text, &read) && json::parse(json::quote(read.string_or("")), &read));
    }
    for (const std::string &bad :
         {std::string("{"), std::string("{\"a\" 1}"), std::string("[1,]"), std::string("tru"),
          std::string("1 2"), std::string("\"\\u12\""), std::string(100, '['), std::string()})
        CHECK(!json::parse(bad, &value, &error) && !error.empty());
}

TEST(removes_a_link_but_not_what_it_leads_to)
{
    TempFolder temp;
    std::string error;
    REQUIRE(write_file(temp / "real/file.txt", "text"));
    REQUIRE_MESSAGE(link_folder(temp / "real", temp / "tree/link", &error), error);
    std::string text;
    CHECK(is_link(temp / "tree/link") && !is_link(temp / "real"));
    CHECK(read_file(temp / "tree/link/file.txt", &text) && text == "text");
    CHECK(remove_tree(temp / "tree", &error));
    CHECK(!fs::exists(temp / "tree"));
    CHECK(fs::exists(temp / "real/file.txt"));
    CHECK(remove_tree(temp / "never was there", &error));
}

TEST(empties_a_folder_at_once)
{
    TempFolder temp;
    const fs::path drive = temp / "usb1";
    constexpr int kFiles = 200;
    const auto file = [&](int i) { return drive / "art" / (std::to_string(i) + ".txt"); };
    for (int i = 0; i < kFiles; ++i)
        REQUIRE(write_file(file(i), "text"));
    // Another program reads it all the time. When one file is gone, so are those it looks for next.
    std::atomic<bool> over = false;
    std::atomic<int> rounds = 0;
    std::atomic<int> halves = 0;
    std::thread reader(
        [&]
        {
            for (; !over; ++rounds)
            {
                bool gone = false;
                std::string text;
                for (int i = 0; i < kFiles; ++i)
                {
                    const bool there = read_file(file(i), &text);
                    halves += gone && there ? 1 : 0;
                    gone = gone || !there;
                }
            }
        });
    while (rounds < 2)
        std::this_thread::yield();
    std::string error;
    const bool emptied = empty_folder(drive, temp / "aside", &error);
    over = true;
    reader.join();
    REQUIRE_MESSAGE(emptied, error);
    CHECK_EQUAL(halves.load(), 0);
    CHECK(fs::is_directory(drive) && fs::is_empty(drive) && !fs::exists(temp / "aside"));
    CHECK(empty_folder(temp / "never was there", temp / "aside", &error));
}

TEST(hides_where_a_folder_lies)
{
    const TempFolder temp;
    const fs::path home = temp / "Jane Doe/home";
    fs::create_directories(home);
    const std::string plain = text_of(home);
    const std::string back = replace_all(plain, "/", "\\");
    const auto hide = [&home](const std::string &text) { return hide_folder(text, home, "<it>"); };
    CHECK_EQUAL(hide(plain), "<it>");
    CHECK_EQUAL(hide("no " + plain + "/a.txt, no " + back + "\\b"), "no <it>/a.txt, no <it>\\b");
    CHECK_EQUAL(hide(replace_all(back, "\\", "\\\\") + "\\\\a"), "<it>\\\\a"); // as JSON has it
    CHECK_EQUAL(hide_folder("in " + plain + ".", home / "", "<it>"), "in <it>.");
    const std::string others = plain + "2/a " + plain + "-b " + text_of(home.parent_path());
    CHECK_EQUAL(hide(others), others);
    CHECK_EQUAL(hide_folder(plain, home.root_path(), "<it>"), plain);
    CHECK_EQUAL(hide_folder(plain, {}, "<it>"), plain);
    CHECK(fs::is_directory(user_folder()));
#ifdef _WIN32
    CHECK_EQUAL(hide(lower(plain) + "/a"), "<it>/a");
    const fs::path other = temp.path() / path_of("Zo\xC3\xAB"); // not only plain letters
    CHECK_EQUAL(hide_folder(text_of(other) + "/a", other, "<it>"), "<it>/a");
#endif
}

TEST(knows_what_lies_in_a_folder)
{
    const TempFolder temp;
    write_file(temp / "app/file.txt", "x");
    CHECK(lies_in(temp / "app", temp / "app"));
    CHECK(lies_in(temp / "app/file.txt", temp / "app"));
    CHECK(lies_in(temp / "app/not/there/yet", temp / "app"));
    CHECK(lies_in(temp / "other/../app/report", temp / "app/"));
    CHECK(!lies_in(temp / "app-report", temp / "app"));
    CHECK(!lies_in(temp.path(), temp / "app"));
#ifdef _WIN32
    CHECK(lies_in(temp / "APP/Report", temp / "app"));
    CHECK(!lies_in("Q:/app", temp / "app"));
#endif
}

TEST(copies_what_has_changed)
{
    TempFolder temp;
    Copied copied;
    std::string error;
    std::string text;
    write_file(temp / "from/one.txt", "1");
    write_file(temp / "from/deep/er/two.txt", "2");
    CHECK(sync_tree(temp / "from", temp / "to", &copied, &error));
    CHECK_EQUAL(copied.files, 2u);
    copied = {};
    CHECK(sync_tree(temp / "from", temp / "to", &copied, &error));
    CHECK_EQUAL(copied.files, 0u);
    write_file(temp / "from/one.txt", "changed");
    remove_tree(temp / "from/deep");
    write_file(temp / "to/extra.txt", "from an earlier test");
    CHECK(sync_tree(temp / "from", temp / "to", &copied, &error));
    CHECK_EQUAL(copied.files, 1u);
    CHECK(read_file(temp / "to/one.txt", &text) && text == "changed");
    CHECK(!fs::exists(temp / "to/deep") && !fs::exists(temp / "to/extra.txt"));
}

TEST(lays_folders_over_each_other)
{
    TempFolder temp;
    std::string error;
    std::string text;
    write_file(temp / "a/both.txt", "a");
    write_file(temp / "a/only-a.txt", "a");
    write_file(temp / "b/both.txt", "b");
    CHECK(sync_trees({temp / "a", temp / "b"}, temp / "to", nullptr, &error));
    CHECK(read_file(temp / "to/both.txt", &text) && text == "b");
    CHECK(fs::exists(temp / "to/only-a.txt"));
}

TEST(makes_a_file_large_without_taking_the_room)
{
    const TempFolder temp;
    const fs::path film = temp / "films/a film.mkv";
    std::string error;
    std::string text;
    REQUIRE(write_file(film, "begins"));
    CHECK(size_file(film, 5000000000, &error));
    CHECK_EQUAL(error, "");
    CHECK_EQUAL(fs::file_size(film), 5000000000u);
    CHECK(room_taken(film) < 1000000);
    CHECK(size_file(film, 8, &error));
    CHECK(read_file(film, &text) && text == std::string("begins\0\0", 8));
    CHECK(size_file(temp / "new/empty.bin", 0, &error) &&
          fs::file_size(temp / "new/empty.bin") == 0);
    CHECK(!size_file(temp / "films", 10, &error)); // a folder
    CHECK_CONTAINS(error, "cannot make ");
}

TEST(explains_a_file_it_cannot_read)
{
    const TempFolder temp;
    std::string text;
    std::string error;
    CHECK(!read_file(temp / "nothing.txt", &text, &error));
    CHECK_CONTAINS(error, "nothing.txt");
}

TEST(says_when_a_path_is_too_long_for_this_pc)
{
    const TempFolder temp;
    const fs::path deep = temp / (std::string(120, 'a') + "/" + std::string(120, 'b'));
    std::string error;
    const bool wrote = write_file(deep / "game.bin", "a game", &error);
#ifdef _WIN32
    CHECK(!wrote);
    CHECK_CONTAINS(error, "a shorter --home folder makes room");
#else
    CHECK(wrote);
    CHECK_EQUAL(error, "");
#endif
}

TEST(unpacks_a_zip)
{
    TempFolder temp;
    Copied unpacked;
    std::string error;
    std::string text;
    const std::string zip = make_zip({{"libs/", "", false},
                                      {"libs/a.txt", "stored", false},
                                      {"libs/b.txt", "deflated bytes", true},
                                      {"empty", "", false}});
    CHECK(unpack_zip(zip, temp / "out", &unpacked, &error));
    CHECK_EQUAL(error, "");
    CHECK_EQUAL(unpacked.files, 3u);
    CHECK(read_file(temp / "out/libs/a.txt", &text) && text == "stored");
    CHECK(read_file(temp / "out/libs/b.txt", &text) && text == "deflated bytes");
    CHECK(fs::exists(temp / "out/empty"));
}

TEST(keeps_a_zip_inside_its_folder)
{
    TempFolder temp;
    for (const char *name :
         {"../out.txt", "/out.txt", "a/../../out.txt", "C:\\out.txt", "..\\out.txt", "C:out.txt"})
    {
        std::string error;
        CHECK(!unpack_zip(make_zip({{"good.txt", "good", false}, {name, "bad", false}}),
                          temp / "in/side", nullptr, &error));
        CHECK_CONTAINS(error, "leads out of its folder");
    }
    CHECK(!fs::exists(temp /
                      "in/side/good.txt")); // nothing was written before the bad name was found
}

TEST(survives_a_broken_zip)
{
    TempFolder temp;
    const std::string zip =
        make_zip({{"a.txt", "some bytes", true}, {"b.txt", "more bytes", false}});
    std::mt19937 random(1);
    for (int round = 0; round < 400; ++round)
    {
        std::string broken = zip;
        std::string error;
        for (int i = 0; i < 3; ++i)
            broken[random() % broken.size()] = static_cast<char>(random());
        if (round % 4 == 0)
            broken.resize(random() % broken.size());
        // Any name may come out of this; only the safe ones are written, and into this folder.
        unpack_zip(broken, temp / "out", nullptr, &error);
    }
    CHECK(true);
}

TEST(tells_pictures_apart)
{
    CHECK_EQUAL(difference(bars(320, 180, 3), bars(320, 180, 3)), 0.0);
    CHECK(difference(bars(320, 180, 3), bars(1280, 720, 3)) < 0.05); // the same, larger
    CHECK(difference(bars(320, 180, 3), bars(320, 180, 4)) > 0.05);
    CHECK(!is_blank(bars(320, 180, 3)));
    Picture empty = bars(320, 180, 3);
    empty.rgba.assign(empty.rgba.size(), 17);
    CHECK(is_blank(empty));
    const Picture small = smaller(bars(1920, 1080, 3), 480);
    CHECK(small.width == 480 && small.height == 270);
}

TEST(reads_back_a_picture)
{
    TempFolder temp;
    std::string error;
    Picture read;
    REQUIRE_MESSAGE(save_picture(temp / "new/a.png", bars(64, 36, 2), &error), error);
    REQUIRE_MESSAGE(load_picture(temp / "new/a.png", &read, &error), error);
    CHECK(read.width == 64 && read.height == 36 && read.rgba == bars(64, 36, 2).rgba);
    write_file(temp / "text.png", "this is no picture");
    CHECK(!load_picture(temp / "text.png", &read, &error));
}

TEST(runs_a_program_to_its_end)
{
    TempFolder temp;
    ProcessOptions options;
    std::string printed;
    std::string error;
    int code = -1;
    options.program = own_program();
    // What a command line is easily wrong about.
    for (const std::string text :
         {"two words", "\"quoted\"", "ends in a backslash\\", "back\\\\slashes \\\" and quotes", "",
          "\xC3\xBC\xC3\xB1", "%PATH% $HOME *"})
    {
        options.arguments = {"child", "say", text};
        CHECK(run_program(options, 20000, &printed, &code, &error));
        CHECK_EQUAL(printed, text);
        CHECK_EQUAL(code, 0);
    }
    options.arguments = {"child", "exit", "7"};
    CHECK(run_program(options, 20000, &printed, &code, &error) && code == 7);
    options.arguments = {"child", "environment", "PS5TEST_OF_ITS_OWN"};
    options.environment = {{"PS5TEST_OF_ITS_OWN", "\xC3\xBC = 1"}};
    CHECK(run_program(options, 20000, &printed, &code, &error));
    CHECK_EQUAL(printed, "\xC3\xBC = 1");
    options.arguments = {"child", "folder"};
    options.folder = temp.path();
    CHECK(run_program(options, 20000, &printed, &code, &error));
    CHECK_CONTAINS(printed, text_of(temp.path().filename()));
}

TEST(explains_a_program_it_cannot_start)
{
    TempFolder temp;
    ProcessOptions options;
    std::string printed;
    std::string error;
    int code = 0;
    options.program = temp / "not there.exe";
    CHECK(!run_program(options, 1000, &printed, &code, &error));
    CHECK_CONTAINS(error, "not there.exe");
}

TEST(starts_programs_from_several_threads)
{
    // Each writes its programs anew and starts them right away, as test consoles that are made
    // at the same time do.
    const TempFolder temp;
    std::mutex mutex;
    std::vector<std::string> wrong;
    const auto work = [&](int thread)
    {
        for (int i = 0; i < 25; ++i)
        {
            ProcessOptions options;
            const std::string number = format("%d-%d", thread, i);
#ifdef _WIN32
            options.program = own_program();
            options.arguments = {"child", "say", number};
#else
            options.program = temp / ("program-" + number);
            write_file(options.program, "#!/bin/sh\necho " + number + "\n");
            fs::permissions(options.program, fs::perms::owner_all);
#endif
            std::string printed;
            std::string error;
            int code = -1;
            if (run_program(options, 20000, &printed, &code, &error) && code == 0 &&
                trim(printed) == number)
                continue;
            const std::lock_guard lock(mutex);
            wrong.push_back(number + ": " + error + printed);
        }
    };
    {
        std::vector<std::jthread> threads;
        for (int thread = 0; thread < 4; ++thread)
            threads.emplace_back(work, thread);
    }
    for (const std::string &each : wrong)
        check(false, __FILE__, __LINE__, each);
}

TEST(ends_a_program_that_takes_too_long)
{
    ProcessOptions options;
    std::string printed;
    std::string error;
    int code = 0;
    options.program = own_program();
    options.arguments = {"child", "sleep"};
    const auto before = std::chrono::steady_clock::now();
    CHECK(!run_program(options, 300, &printed, &code, &error));
    CHECK(!error.empty());
    CHECK(std::chrono::steady_clock::now() - before < std::chrono::seconds(10));
}

TEST(leaves_nothing_running_behind)
{
    // A program of ours starts another one and is then ended the hard way.
    Process parent;
    ProcessOptions options;
    std::string error;
    options.program = own_program();
    options.arguments = {"child", "parent"};
    options.pipe = true;
    REQUIRE_MESSAGE(parent.start(options, &error), error);
    char text[64] = "";
    std::size_t got = 0;
    while (got < sizeof(text) - 1 && std::string_view(text).find('\n') == std::string_view::npos)
    {
        const std::size_t more = parent.read(text + got, sizeof(text) - 1 - got);
        if (more == 0)
            break;
        got += more;
    }
    std::int64_t id = 0;
    REQUIRE(parse_number(text, &id) && id > 0);
    CHECK(process_there(static_cast<long>(id)));
    parent.kill();
    for (int i = 0; i < 100 && process_there(static_cast<long>(id)); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(!process_there(static_cast<long>(id)));
}

TEST(reads_lines_from_a_socket)
{
    Socket server;
    std::string error;
    REQUIRE_MESSAGE(server.listen(0, &error), error);
    Socket client;
    REQUIRE_MESSAGE(client.connect(server.port(), &error), error);
    Socket peer = server.accept();
    REQUIRE(peer.valid());
    CHECK(client.send_all("one\ntw"));
    CHECK(client.send_all("o\nrest"));
    client.finish_sending();
    LineReader reader(peer);
    std::string line;
    CHECK(reader.next(&line) && line == "one");
    CHECK(reader.next(&line) && line == "two");
    CHECK(!reader.next(&line)); // "rest" has no end
    CHECK(peer.send_all("still answers\n"));
    LineReader back(client);
    CHECK(back.next(&line) && line == "still answers");
}

TEST(gives_each_address_ports_of_its_own)
{
    Socket first;
    Socket second;
    std::string error;
    REQUIRE_MESSAGE(first.listen(0, &error), error);
    const int port = first.port();
    REQUIRE_MESSAGE(second.listen(port, &error, kThisPc + 1), error);
    CHECK_EQUAL(second.port(), port);
    Socket client;
    REQUIRE_MESSAGE(client.connect(port, &error, kThisPc + 1), error);
    CHECK(second.readable(1000));
    CHECK(!first.readable(0));
    Socket third;
    CHECK(!third.listen(port, &error, kThisPc + 1));
    CHECK_CONTAINS(error, "cannot listen on 127.0.0.2:");
    CHECK(!third.connect(port, &error, kThisPc + 2));
    CHECK_CONTAINS(error, "nothing answers on 127.0.0.3:");
    CHECK_EQUAL(show_address(0x0A0203FF), "10.2.3.255");
}

TEST(writes_to_a_program)
{
    ProcessOptions options;
    options.program = own_program();
    options.arguments = {"child", "echo"};
    options.pipe = true;
    options.input = true;
    Process process;
    std::string error;
    REQUIRE_MESSAGE(process.start(options, &error), error);
    CHECK(process.write("one\ntwo\n"));
    process.close_input();
    std::string printed;
    char buffer[256];
    while (const std::size_t got = process.read(buffer, sizeof(buffer)))
        printed.append(buffer, got);
    CHECK_EQUAL(replace_all(printed, "\r", ""), "<one>\n<two>\n");
    CHECK(process.wait(10000));
    CHECK(!process.write("three\n")); // nobody is there any more, and we still are
}

TEST(writes_bytes_as_base64)
{
    CHECK_EQUAL(base64(""), "");
    CHECK_EQUAL(base64("f"), "Zg==");
    CHECK_EQUAL(base64("fo"), "Zm8=");
    CHECK_EQUAL(base64("foo"), "Zm9v");
    CHECK_EQUAL(base64("foobar"), "Zm9vYmFy");
    CHECK_EQUAL(base64("\xFF\xFE"), "//4=");
}

} // namespace tester::testing
