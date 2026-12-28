// ORION App Tester - Tests: text, files, pictures, archives, other programs.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "base/json.hpp"
#include "base/net.hpp"
#include "base/picture.hpp"
#include "base/process.hpp"
#include "base/progress.hpp"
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

// Packed as zip programs do it, with codes made for the text; that text is counted out below.
constexpr std::string_view
    kDeflated("\035\226\333\241\344\060\010\103\377\247\012\227\140\336\270\377\306\346\050\077"
              "\073\331\304\030\020\222\270\367\147\047\317\073\326\307\353\027\175\362\235\316"
              "\263\166\354\336\237\071\277\231\174\345\304\343\010\147\274\370\335\167\302\363"
              "\104\023\315\271\114\176\067\117\371\073\065\175\232\163\315\357\360\377\341\375"
              "\362\375\161\356\265\356\045\320\056\067\230\161\225\351\116\163\056\267\120\226"
              "\124\272\122\336\126\001\255\112\206\212\154\123\065\120\241\137\125\141\252\330"
              "\357\073\036\067\217\347\065\032\040\302\133\117\243\167\253\257\217\163\241\210"
              "\340\176\025\115\345\301\175\221\334\034\312\021\103\266\130\362\306\243\202\274"
              "\324\222\252\052\203\372\062\251\064\233\232\163\324\255\332\250\113\077\145\152"
              "\070\324\061\137\116\251\347\032\075\075\336\365\345\053\121\006\232\104\164\021"
              "\333\303\055\275\334\067\267\004\016\021\103\316\063\105\336\031\052\160\372\064"
              "\306\340\134\132\147\342\236\147\003\120\267\205\021\117\344\007\231\055\316\255"
              "\003\005\247\335\365\224\274\363\346\053\263\231\023\212\210\040\066\212\113\142"
              "\270\215\114\176\122\367\147\136\127\117\305\320\352\236\272\063\164\102\104\125"
              "\360\064\163\251\377\226\352\167\352\047\202\322\171\172\115\115\156\367\160\335"
              "\120\260\162\254\040\246\332\076\173\203\271\266\377\054\234\247\132\106\272\305"
              "\060\314\070\024\073\314\246\164\074\200\333\157\153\004\101\151\104\344\315\070"
              "\031\016\334\155\242\322\133\341\073\077\240\135\025\004\170\267\341\125\164\234"
              "\156\042\250\045\250\245\005\036\137\147\071\347\275\114\340\235\175\300\350\167"
              "\304\243\217\070\001\135\132\044\331\001\036\163\340\011\150\220\234\217\171\214"
              "\227\212\031\164\017\231\041\116\031\021\365\361\171\175\116\333\320\173\031\103"
              "\135\042\000\340\051\251\237\205\077\002\044\177\320\271\104\335\325\370\202\216"
              "\227\071\124\276\237\077\007\175\132\346\150\057\334\142\016\231\104\220\250\324"
              "\042\335\325\004\234\151\060\017\042\172\022\174\055\350\256\174\017\210\334\372"
              "\355\225\120\256\144\152\051\001\200\152\006\144\227\260\202\114\272\136\324\005"
              "\363\054\002\362\201\145\161\237\300\023\021\021\105\067\021\314\014\264\362\111"
              "\202\124\062\147\267\065\060\300\322\330\335\115\064\152\101\144\020\261\104\231"
              "\153\052\232\257\334\052\242\020\121\113\150\303\062\110\075\037\006\016\037\210"
              "\160\215\045\124\255\111\302\364\007\364\232\074\330\200\272\044\207\040\323\340"
              "\112\042\024\244\004\007\352\363\214\253\051\027\050\121\343\374\106\117\014\220"
              "\127\022\200\034\240\107\203\144\054\360\034\142\273\006\051\207\001\317\375\241"
              "\301\047\377\101\071\153\252\055\245\065\042\300\123\044\040\211\350\371\311\307"
              "\031\214\251\133\160\026\174\224\246\161\240\167\006\363\064\230\344\035\106\022"
              "\312\256\161\020\061\022\127\004\146\366\144\123\055\043\212\222\337\300\144\203"
              "\166\061\314\041\021\035\070\031\046\301\277\152\212\062\272\236\040\202\253\113"
              "\104\335\117\321\052\344\001\266\112\106\263\200\015\274\162\037\012\031\276\042"
              "\110\300\306\276\060\017\140\037\023\057\246\370\372\065\062\350\254\341\225\207"
              "\214\360\211\007\102\054\355\015\344\202\071\110\122\371\261\027\160\323\120\210"
              "\140\354\374\342\264\237\167\000\235\367\240\001\231\130\274\225\047\110\377\334"
              "\106\342\212\137\213\155\343\270\003\202\126\373\026\005\164\067\004\035\023\214"
              "\030\161\132\065\115\044\035\103\024\062\002\035\215\302\062\101\234\270\176\210"
              "\012\110\221\132\111\164\345\310\143\245\255\001\111\215\167\350\014\230\212\163"
              "\243\000\324\050\303\002\144\056\060\245\337\207\325\040\104\360\115\031\026\272"
              "\103\351\042\207\033\212\024\115\144\100\344\051\071\022\045\377\310\263\162\027"
              "\223\042\310\343\300\206\253\141\035\123\022\327\147\100\056\112\074\371\324\062"
              "\111\125\047\150\322\140\067\343\003\206\136\140\310\022\014\014\201\256\266\065"
              "\270\000\206\374\244\055\030\036\064\117\351\240\252\363\327\001\040\214\213\072"
              "\040\313\267\311\374\352\270\244\252\075\042\340\261\076\355\214\054\335\256\135"
              "\240\335\107\127\232\002\356\041\041\341\270\220\030\154\301\232\226\237\330\340"
              "\255\362\141\103\275\017\006\046\222\237\337\070\375\062\044\264\211\272\020\042"
              "\245\210\302\171\107\360\240\044\171\342\245\055\173\132\215\323\241\055\223\132"
              "\157\222\264\000\374\174\355\056\122\322\326\201\143\043\365\102\136\230\225\010"
              "\043\331\027\220\222\133\131\303\072\251\012\176\142\236\155\350\116\261\250\345"
              "\341\245\125\230\056\277\326\037\000\256\257\164\143\350\037\366\000\272\077\040"
              "\142\043\140\051\243\374\332\044\230\216\372\322\076\322\237\005\332\015\254\117"
              "\372\122\207\140\240\021\322\127\013\130\222\017\246\013\144\227\312\355\201\015"
              "\244\305\005\367\005\354\347\011\166\140\002\130\250\326\324\223\343\375\154\260"
              "\053\010\057\057\206\044\220\113\003\033\006\366\355\332\222\107\214\376\370\320"
              "\316\242\121\334\117\273\110\136\311\032\322\237\105\332\066\131\364\346\337\156"
              "\221\307\233\320\301\210\222\263\254\117\373\066\205\156\163\355\320\225\141\317"
              "\357\017",
              1202);

TEST(unpacks_what_a_zip_program_packed)
{
    TempFolder temp;
    std::string text;
    std::string error;
    for (int i = 0; i < 506; ++i)
        text += std::to_string(i * i % 7919) + (i % 5 == 0 ? "\n" : " ");
    CHECK(unpack_zip(make_zip({{"numbers.txt", text, true, std::string(kDeflated)}}), temp / "out",
                     nullptr, &error));
    CHECK_EQUAL(error, "");
    std::string got;
    CHECK(read_file(temp / "out/numbers.txt", &got) && got == text);
}

TEST(finds_damage_and_passwords_in_a_zip)
{
    TempFolder temp;
    std::string error;
    std::string zip = make_zip({{"a.txt", "some bytes", false}});
    zip[zip.find("some")] = 'S';
    CHECK(!unpack_zip(zip, temp / "out", nullptr, &error));
    CHECK_CONTAINS(error, "a.txt is damaged in the ZIP file");
    CHECK(!unpack_zip(make_zip({{"a.txt", "some bytes", false, {}, true}}), temp / "out", nullptr,
                      &error));
    CHECK_CONTAINS(error, "a.txt needs a password");
}

TEST(tells_progress_from_other_lines)
{
    std::vector<std::string> said;
    Progress progress("Unpacking a: b.zip", [&](const std::string &line) { said.push_back(line); });
    for (const double part : {0.0, 0.001, 0.5, 0.501, 2.0})
        progress.at(part);
    REQUIRE(said.size() == 3);
    std::string what;
    int percent = 0;
    CHECK(read_progress(said[1], &what, &percent));
    CHECK_EQUAL(what, "Unpacking a: b.zip");
    CHECK_EQUAL(percent, 50);
    for (const char *other : {"", " %", ": %", "Passed: 101 %", "a: b %", "one core does 50 %"})
        CHECK(!read_progress(other, &what, &percent));
}

TEST(keeps_a_zip_inside_its_folder)
{
    TempFolder temp;
    for (const char *name : {"../out.txt", "/out.txt", "a/../../out.txt", "C:\\out.txt",
                             "..\\out.txt", "C:out.txt", "a/.. /../out.txt"})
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
