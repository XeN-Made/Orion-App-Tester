// ORION App Tester - A test console with a stand-in app on it, for the tester's own tests.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "base/net.hpp"
#include "base/picture.hpp"
#include "base/process.hpp"
#include "base/text.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

// The helpers' files, inside this program.
#ifdef _WIN32
#define READ_ONLY ".section .rdata,\"dr\"\n"
#else
#define READ_ONLY ".section .rodata\n"
#endif
#define EMBED(name)                                                                                \
    __asm__(READ_ONLY ".globl helper_" #name "\n.globl helper_" #name "_end\nhelper_" #name        \
                      ":\n.incbin \"build/helpers/" #name ".elf\"\nhelper_" #name                  \
                      "_end:\n.byte 0\n.text\n");                                                  \
    extern "C" const char helper_##name[];                                                         \
    extern "C" const char helper_##name##_end[]

EMBED(everything);
EMBED(faults);
EMBED(firmware);
EMBED(full);
EMBED(kernel);
EMBED(known);
EMBED(launch);
EMBED(harm);
EMBED(raw);
EMBED(rest);
EMBED(space);

namespace tester::testing
{
namespace
{

template <typename T> std::string little(T value)
{
    std::string out;
    for (std::size_t i = 0; i < sizeof(T); ++i)
        out += static_cast<char>((static_cast<std::uint64_t>(value) >> (8 * i)) & 0xFF);
    return out;
}

std::uint32_t crc_of(const std::string &bytes)
{
    std::uint32_t crc = 0xFFFFFFFF;
    for (const char byte : bytes)
    {
        crc ^= static_cast<std::uint8_t>(byte);
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 1) != 0 ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
    }
    return ~crc;
}

} // namespace

std::string make_zip(const std::vector<Packed> &files)
{
    std::string body;
    std::string list;
    for (const Packed &file : files)
    {
        std::string stored = file.packed.empty() ? file.bytes : file.packed;
        if (file.deflated &&
            file.packed.empty()) // one block of the kind that holds its bytes as they are
        {
            const auto size = static_cast<std::uint16_t>(file.bytes.size());
            stored = "\x01" + little(size) + little(static_cast<std::uint16_t>(~size)) + file.bytes;
        }
        const std::uint16_t method = file.deflated ? 8 : 0;
        const std::uint16_t flags = file.secret ? 1 : 0;
        const std::string about = little(std::uint32_t{0}) + little(crc_of(file.bytes)) +
                                  little(static_cast<std::uint32_t>(stored.size())) +
                                  little(static_cast<std::uint32_t>(file.bytes.size())) +
                                  little(static_cast<std::uint16_t>(file.name.size()));
        list += little(std::uint32_t{0x02014b50}) + little(std::uint16_t{20}) +
                little(std::uint16_t{20}) + little(flags) + little(method) + about +
                little(std::uint16_t{0}) + little(std::uint16_t{0}) + little(std::uint16_t{0}) +
                little(std::uint16_t{0}) + little(std::uint32_t{0}) +
                little(static_cast<std::uint32_t>(body.size())) + file.name;
        body += little(std::uint32_t{0x04034b50}) + little(std::uint16_t{20}) + little(flags) +
                little(method) + about + little(std::uint16_t{0}) + file.name + stored;
    }
    const auto count = static_cast<std::uint16_t>(files.size());
    return body + list + little(std::uint32_t{0x06054b50}) + little(std::uint16_t{0}) +
           little(std::uint16_t{0}) + little(count) + little(count) +
           little(static_cast<std::uint32_t>(list.size())) +
           little(static_cast<std::uint32_t>(body.size())) + little(std::uint16_t{0});
}

std::vector<Packed> packed_folder(const fs::path &folder, const std::string &below)
{
    std::vector<Packed> out;
    for (const fs::directory_entry &entry : fs::recursive_directory_iterator(folder))
        if (Packed file; entry.is_regular_file() && read_file(entry.path(), &file.bytes))
        {
            file.name =
                below + replace_all(text_of(entry.path().lexically_relative(folder)), "\\", "/");
            out.push_back(std::move(file));
        }
    return out;
}

std::string helper_elf(std::string_view name)
{
    struct Embedded
    {
        const char *name, *from, *to;
    };
    static constexpr Embedded kAll[] = {
        {"everything", helper_everything, helper_everything_end},
        {"faults", helper_faults, helper_faults_end},
        {"firmware", helper_firmware, helper_firmware_end},
        {"full", helper_full, helper_full_end},
        {"kernel", helper_kernel, helper_kernel_end},
        {"known", helper_known, helper_known_end},
        {"launch", helper_launch, helper_launch_end},
        {"harm", helper_harm, helper_harm_end},
        {"raw", helper_raw, helper_raw_end},
        {"rest", helper_rest, helper_rest_end},
        {"space", helper_space, helper_space_end},
    };
    for (const Embedded &each : kAll)
        if (name == each.name)
            return std::string(each.from, each.to);
    check(false, __FILE__, __LINE__, "there is no helper " + std::string(name));
    return {};
}

std::string make_self(const std::string &elf, std::uint64_t extra)
{
    const auto number = [&](std::size_t at, std::size_t size)
    {
        std::uint64_t value = 0;
        for (std::size_t i = size; i-- > 0;)
            value = (value << 8) | static_cast<unsigned char>(elf.at(at + i));
        return value;
    };
    const auto bytes = [](std::uint64_t value, std::size_t size)
    {
        std::string out;
        for (std::size_t i = 0; i < size; ++i)
            out += static_cast<char>((value >> (8 * i)) & 0xFF);
        return out;
    };
    const std::uint64_t headers = number(32, 8);
    const std::uint64_t count = number(56, 2);
    std::vector<std::uint64_t> loaded;
    for (std::uint64_t i = 0; i < count; ++i)
        if (number(headers + i * 56, 4) == 1)
            loaded.push_back(i);
    const std::string own = elf.substr(0, headers + count * 56);
    const std::uint64_t start = 32 + loaded.size() * 2 * 32 + own.size();
    std::string list;
    std::string data;
    for (const std::uint64_t index : loaded)
    {
        // Each part comes after a table of its hashes.
        list += bytes((index << 20) | 0x10004, 8) + bytes(start + data.size(), 8) + bytes(32, 8) +
                bytes(32, 8);
        data += std::string(32, 'h');
        const std::uint64_t size = number(headers + index * 56 + 32, 8);
        list += bytes((index << 20) | 0x804 | extra, 8) + bytes(start + data.size(), 8) +
                bytes(size, 8) + bytes(size, 8);
        data += elf.substr(number(headers + index * 56 + 8, 8), size);
    }
    return "\x4f\x15\x3d\x1d" + std::string(20, '\0') + bytes(loaded.size() * 2, 2) +
           std::string(6, '\0') + list + own + data;
}

Package make_app(const fs::path &folder)
{
    write_file(folder / "eboot.bin", make_self(helper_elf("rest")));
    write_file(folder / "sce_sys" / "param.json",
               "{\"titleId\": \"TEST00001\", \"contentId\": "
               "\"UP0000-TEST00001_00-0000000000000000\", \"contentVersion\": \"01.020.000\", "
               "\"localizedParameters\": {\"defaultLanguage\": \"en-US\", \"en-US\": "
               "{\"titleName\": \"Test App\"}}}");
    Picture icon;
    icon.width = 512;
    icon.height = 512;
    icon.rgba.assign(std::size_t{512} * 512 * 4, 200);
    save_picture(folder / "sce_sys" / "icon0.png", icon, nullptr);
    write_file(folder / "launch.elf", helper_elf("launch"));
    Package package;
    std::string error;
    const bool good = read_package(folder, &package, &error);
    check(good, __FILE__, __LINE__, "the test's app: " + error);
    return package;
}

int free_port()
{
    // Not one that the system hands out by itself: another program may be given that before the
    // test listens on it. Test programs that run side by side begin at places of their own, and
    // Linux in WSL has a range of its own, because Windows sees its ports as well.
#ifdef _WIN32
    constexpr int kFirst = 10000;
    const auto own = static_cast<unsigned>(_getpid()) / 4;
#else
    constexpr int kFirst = 21000;
    const auto own = static_cast<unsigned>(getpid());
#endif
    constexpr unsigned kPorts = 11000;
    static std::atomic<unsigned> next{0};
    std::string error;
    for (int tries = 0; tries < 200; ++tries)
    {
        const int port = kFirst + static_cast<int>((own * 97 + next++) % kPorts);
        Socket socket;
        if (socket.listen(port, &error))
            return port;
    }
    check(false, __FILE__, __LINE__, "no free port: " + error);
    return 0;
}

Stage::Stage(const std::function<void(ConsoleSettings &)> &change)
    : home{temp / "home", {}}, package(make_app(temp / "TEST00001")),
      folders(home.app(package.title_id))
{
    ConsoleSettings settings;
    settings.root = folders.console;
    settings.logs = temp / "logs";
    settings.app = package;
    settings.loader_port = free_port();
    if (change)
        change(settings);
    const auto quiet = [](const std::string &) {};
    if (!prepare_app(home, package, folders, false, quiet, &error) ||
        !fresh_console(home, package, folders, own_program(), &error))
        return;
    write("/data/fake/loader-port.txt", std::to_string(settings.loader_port));
    app = std::make_unique<AppSession>(folders, timeline, temp / "logs", AppSession::Options{});
    console = std::make_unique<Console>(settings, *app, timeline);
    good = console->start(&error);
}

Stage::~Stage()
{
    if (failures() == failures_before_)
        return;
    for (const Event &event : timeline.events())
        std::printf("      %6.2f  %-7s  %s\n", static_cast<double>(event.at) / 1000.0,
                    name_of(event.kind), event.text.c_str());
}

std::string Stage::read(std::string_view path) const
{
    std::string text;
    read_file(folders.console / path_of(path.substr(1)), &text);
    return text;
}

void Stage::write(std::string_view path, std::string_view text) const
{
    std::string why;
    check(write_file(folders.console / path_of(path.substr(1)), text, &why), __FILE__, __LINE__,
          why);
}

bool Stage::there(std::string_view path) const
{
    std::error_code code;
    return fs::exists(folders.console / path_of(path.substr(1)), code);
}

bool Stage::send(std::string_view helper)
{
    const fs::path file = temp / (std::string(helper) + ".elf");
    return write_file(file, helper_elf(helper), &error) && console->send(file, &error);
}

bool Stage::helper_ends(std::size_t count)
{
    const bool ended = wait(
        [&] { return console->helpers().size() >= count && console->helpers()[count - 1].ended; },
        30000);
    if (ended)
        exit_code = console->helpers()[count - 1].exit_code;
    return ended;
}

bool Stage::wait(const std::function<bool()> &so, std::int64_t milliseconds)
{
    for (const std::int64_t end = timeline.now() + milliseconds; timeline.now() < end;)
    {
        if (so())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return so();
}

std::string Stage::events(Kind kind) const
{
    std::string out;
    for (const Event &event : timeline.events())
        if (event.kind == kind)
            out += event.text + "\n";
    return out;
}

} // namespace tester::testing
