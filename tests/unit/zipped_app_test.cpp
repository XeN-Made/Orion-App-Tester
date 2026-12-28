// ORION App Tester - Tests: apps in ZIP files, and the firmware an app was made for.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "anyps5/zipped_app.hpp"
#include "base/json.hpp"
#include "base/process.hpp"
#include "base/text.hpp"
#include "check/firmware.hpp"
#include "service/desk.hpp"

#include <cstring>

namespace tester::testing
{
namespace
{

struct Post
{
    TempFolder temp;
    Package package = make_app(temp / "TEST00001");
    Home home{temp / "home", {}};
    fs::path zip = temp / "Test App v1.zip";
    fs::path folder;
    std::vector<std::string> said;
    std::string error;

    std::vector<Packed> files(const std::string &below = "") const
    {
        return packed_folder(package.folder, below);
    }
    void send(const std::vector<Packed> &files) const
    {
        write_file(zip, make_zip(files));
    }
    bool unpack()
    {
        said.clear();
        return unpack_app(
            home, zip, [&](const std::string &line) { said.push_back(line); }, &folder, &error);
    }
};

} // namespace

TEST(unpacks_an_app_from_a_zip)
{
    for (const char *below : {"", "TEST00001/", "Some release/data/homebrew/TEST00001/"})
    {
        Post post;
        std::vector<Packed> files = post.files(below);
        files.push_back({"Read me.txt", "hello"});
        post.send(files);
        REQUIRE_MESSAGE(post.unpack(), post.error);
        Package package;
        CHECK(read_package(post.folder, &package, &post.error));
        CHECK_EQUAL(package.name, "Test App");
        std::string before;
        std::string after;
        CHECK(read_file(post.package.folder / "eboot.bin", &before) &&
              read_file(post.folder / "eboot.bin", &after) && before == after);
        CHECK(!post.said.empty() && post.said.front().starts_with("Unpacking Test App v1.zip: "));
    }
}

TEST(unpacks_a_zip_again_only_when_it_is_another)
{
    Post post;
    std::vector<Packed> files = post.files();
    files.push_back({"old.txt", "old"});
    post.send(files);
    REQUIRE_MESSAGE(post.unpack(), post.error);
    write_file(post.folder / "mark", "");
    CHECK(post.unpack() && post.said.empty() && fs::exists(post.folder / "mark"));
    files.back() = {"new.txt", "newer"};
    post.send(files);
    REQUIRE_MESSAGE(post.unpack(), post.error);
    CHECK(!fs::exists(post.folder / "mark") && !fs::exists(post.folder / "old.txt"));
    CHECK(fs::exists(post.folder / "new.txt"));
    // A damaged one takes nothing away.
    files.back() = {"broken.txt", "0123456789", true, "no deflate"};
    post.send(files);
    CHECK(!post.unpack());
    CHECK_CONTAINS(post.error, "broken.txt is damaged");
    CHECK(fs::exists(post.folder / "new.txt"));
    CHECK(forget_unpacked(post.home, post.package.folder, &post.error));
    CHECK(fs::exists(post.package.folder)); // somebody's own folder is left alone
    CHECK(forget_unpacked(post.home, post.folder, &post.error));
    CHECK(!fs::exists(post.folder));
}

TEST(says_what_is_wrong_with_a_zip)
{
    Post post;
    const auto complaint = [&]
    {
        fs::path folder;
        CHECK(!place_for_zip(post.home, post.zip, &folder, &post.error));
        return post.error;
    };
    std::vector<Packed> files = post.files("app/");
    for (Packed &file : files)
        file.secret = true;
    post.send(files);
    CHECK_CONTAINS(complaint(), "it has a password; unpack it yourself and add the folder");
    post.send({{"notes.txt", "hello"}});
    CHECK_CONTAINS(complaint(), "there is no PS5 app in it");
    files = post.files("one/");
    for (const Packed &file : post.files("two/"))
        files.push_back(file);
    post.send(files);
    CHECK_CONTAINS(complaint(), "more than one app");
    write_file(post.zip, "Rar! and so on");
    CHECK_CONTAINS(complaint(), "this is not a ZIP file");
    // Its title ID becomes a folder's name.
    post.send({{"eboot.bin", "x"}, {"sce_sys/param.json", R"({"titleId": "../../abc"})"}});
    CHECK_CONTAINS(complaint(), "no usable titleId");
    CHECK(!fs::exists(post.home.root / "unpacked"));
}

TEST(puts_an_app_from_a_zip_on_the_list)
{
    Post post;
    post.send(post.files("TEST00001/"));
    Desk desk{{post.home, own_program(), {"command"}}};
    std::string id;
    REQUIRE(desk.open(&post.error));
    REQUIRE_MESSAGE(desk.add_zip(text_of(post.zip), &id, &post.error), post.error);
    CHECK_EQUAL(id, "TEST00001");
    REQUIRE(desk.wait(30000));
    json::Value job;
    json::parse(desk.job(0), &job);
    CHECK_EQUAL(job["exitCode"].number_or(-1), 0.0);
    CHECK_CONTAINS(desk.job(0), "Test App is unpacked");
    CHECK(!contains(desk.job(0), " %")); // how far it was is no line of its own
    CHECK_CONTAINS(desk.state(), "\"id\": \"TEST00001\"");
    const fs::path folder = post.home.root / "unpacked" / "TEST00001";
    CHECK(fs::exists(folder));
    CHECK(desk.forget_app("TEST00001", &post.error));
    CHECK(!fs::exists(folder) && !contains(desk.state(), "TEST00001"));
    // An agent gives the file where an app is wanted.
    CHECK(desk.safety(text_of(post.zip), &post.error));
    CHECK(desk.wait(30000));
    CHECK_CONTAINS(desk.job(0), "\"onlySafety\": true");
    std::string json;
    CHECK(Desk::folders(text_of(post.temp / "."), &json, &post.error));
    CHECK_CONTAINS(json, "\"zip\": true");
}

TEST(tells_which_firmware_an_app_was_made_for)
{
    const Post post;
    Firmware firmware = check_firmware(post.package.folder);
    CHECK(firmware.looked && firmware.sdk == 0 && firmware.helpers.empty());
    CHECK_EQUAL(firmware.headline(), "Its files do not say for which firmware it was made");

    // The app's program says its SDK in a part of its own.
    std::string program = helper_elf("rest");
    const std::string about = std::string("\x18\0\0\0\0\0\0\0ORBI\0\0\0\0\x01\0\x05\x08", 20) +
                              std::string("\x09\0\x50\x04", 4); // 4.50
    std::uint64_t parts = 0;
    std::memcpy(&parts, program.data() + 32, sizeof(parts));
    std::uint16_t count = 0;
    std::memcpy(&count, program.data() + 56, sizeof(count));
    const std::size_t last = parts + std::size_t{56} * (count - 1u);
    const std::uint32_t type = 0x61000001;
    const std::uint64_t where = program.size();
    const std::uint64_t size = about.size();
    std::memcpy(program.data() + last, &type, sizeof(type));
    std::memcpy(program.data() + last + 8, &where, sizeof(where));
    std::memcpy(program.data() + last + 32, &size, sizeof(size));
    program += about;
    write_file(post.package.folder / "eboot.bin", program);
    firmware = check_firmware(post.package.folder);
    CHECK_EQUAL(show_firmware(firmware.sdk), "4.50");
    CHECK_EQUAL(firmware.headline(), "Made for firmware 4.50 and newer");

    write_file(post.package.folder / "payloads/known.elf", helper_elf("known"));
    firmware = check_firmware(post.package.folder);
    REQUIRE(firmware.helpers.size() == 1);
    CHECK_EQUAL(firmware.helpers[0].name, "payloads/known.elf");
    CHECK_EQUAL(firmware.helpers[0].known.size(), 14u);
    CHECK_EQUAL(firmware.headline(), "Made for firmware 4.50 to 9.60");
    std::string all;
    for (const std::string &detail : firmware.details())
        all += detail + "\n";
    CHECK_CONTAINS(all, "3.00, 3.20, 4.00");
    CHECK_CONTAINS(all, "launch.elf"); // has no such list, which is said
    CHECK_CONTAINS(all, "only a console with it can show");

    write_file(
        post.package.folder / "sce_sys/param.json",
        R"({"titleId": "TEST00001", "requiredSystemSoftwareVersion": "0x1001000000000000"})");
    firmware = check_firmware(post.package.folder);
    CHECK_EQUAL(show_firmware(firmware.required), "10.01");
    CHECK_EQUAL(firmware.headline(), "Its parts were made for different firmwares");
}

} // namespace tester::testing
