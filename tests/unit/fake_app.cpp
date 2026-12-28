// ORION App Tester - A stand-in for a converted app, for the tester's own tests.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fake_app.hpp"

#include "anyps5/app_session.hpp"
#include "base/net.hpp"
#include "base/picture.hpp"
#include "base/text.hpp"
#include "hardware/pc.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <thread>

namespace tester::testing
{
namespace
{

fs::path place(const char *variable)
{
#ifdef _WIN32
    const std::wstring name(variable, variable + std::char_traits<char>::length(variable));
    const wchar_t *value = _wgetenv(name.c_str());
#else
    const char *value = std::getenv(variable);
#endif
    return value != nullptr ? fs::path(value) : fs::path();
}

void add_line(const fs::path &file, const std::string &line)
{
    std::error_code code;
    fs::create_directories(file.parent_path(), code);
    std::ofstream(file, std::ios::app | std::ios::binary) << line << "\n";
}

class FakeApp
{
  public:
    int run()
    {
        std::string mode;
        read_file("data/fake/mode.txt", &mode);
        mode = trim(mode);
        add_line("data/fake/starts.txt", "start");
        std::printf("The stand-in app starts\n");
        std::printf("It lies in %s\n", text_of(fs::current_path()).c_str()); // as AnyPS5 does
        std::fflush(stdout);
        if (mode == "crash")
            return end(3);
        record({});
        const auto frame_time = std::chrono::milliseconds(mode == "slow" ? 100 : 16);
        std::string first;
        read_file(place("APS5_PAD_INPUT_FILE"), &first); // what is in it by now is not for us
        last_command_ = std::atoll(first.c_str());
        for (long long frame = 1;; ++frame)
        {
            if (frame == 1 || frame % (mode == "slow" ? 3 : 30) == 0)
                present(frame);
            if (const int code = controller(); code >= 0)
                return end(code);
            if (std::error_code none; fs::exists(place("APS5_SCREENSHOT_TRIGGER"), none))
                picture(mode == "blank");
            std::this_thread::sleep_for(frame_time);
        }
    }

  private:
    static std::int64_t now()
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }

    static void present(long long frame)
    {
        add_line(place("APS5_VIDEOOUT_TELEMETRY_DIR") / "videoout.jsonl",
                 format("{\"v\":1,\"t_ns\":%lld,\"ev\":\"present\",\"n\":%lld,\"fps\":60.0}",
                        static_cast<long long>(now()), frame));
    }

    void record(const Hold &hold)
    {
        const fs::path file = place("APS5_PAD_RECORD");
        if (file.empty())
            return;
        if (std::error_code none; !fs::exists(file, none))
            add_line(file, "APS5_PAD_RECORDING 1");
        add_line(file, format("%lld %x %d %d %d %d 0 0", static_cast<long long>(now() / 1000000),
                              hold.buttons, hold.sticks[0], hold.sticks[1], hold.sticks[2],
                              hold.sticks[3]));
    }

    // What the buttons ask for; an exit code once the app is to end, or -1.
    int controller()
    {
        std::string text;
        read_file(place("APS5_PAD_INPUT_FILE"), &text);
        long long command = 0;
        Hold hold;
        long long milliseconds = 0;
        const int fields = std::sscanf(text.c_str(), "%lld %u %lld %d %d %d %d", &command,
                                       &hold.buttons, &milliseconds, &hold.sticks[0],
                                       &hold.sticks[1], &hold.sticks[2], &hold.sticks[3]);
        if (fields >= 3 && command > last_command_)
        {
            last_command_ = command;
            held_until_ = now() + milliseconds * 1000000;
            if ((hold.buttons & 0x600000) != 0) // a side of the touchpad is read as the touchpad
                hold.buttons = (hold.buttons & ~0x600000u) | 0x100000;
            held_ = hold;
            record(hold);
            return pressed(hold.buttons);
        }
        if (held_until_ != 0 && now() >= held_until_)
        {
            held_until_ = 0;
            held_ = {};
            record({});
        }
        return -1;
    }

    int pressed(unsigned buttons)
    {
        number_ += (buttons & button_mask("right")) != 0  ? 1
                   : (buttons & button_mask("left")) != 0 ? -1
                                                          : 0;
        std::printf("Buttons 0x%x, number %d\n", buttons, number_);
        std::fflush(stdout);
        if ((buttons & button_mask("square")) != 0)
            add_line("data/fake/square.txt", "square");
        if ((buttons & button_mask("circle")) != 0)
            return 0;
        if ((buttons & button_mask("triangle")) != 0)
            return 134;
        if ((buttons & button_mask("cross")) != 0)
        {
            launch();
            return 0;
        }
        while ((buttons & button_mask("options")) != 0)
            std::this_thread::sleep_for(std::chrono::seconds(1));
        return -1;
    }

    static void launch()
    {
        std::string elf;
        std::string port = "9021";
        std::string address = "127.0.0.1";
        std::string error;
        read_file("app0/launch.elf", &elf);
        read_file("data/fake/loader-port.txt", &port);
        read_file("data/fake/address.txt", &address); // its console's, when that is not the first
        const auto number = static_cast<std::uint32_t>(std::atoi(address.c_str() + 8));
        Socket loader;
        if (!loader.connect(std::atoi(port.c_str()), &error, kThisPc - 1 + number) ||
            !loader.send_all(elf))
            std::printf("No loader: %s\n", error.c_str());
        loader.finish_sending();
    }

    void picture(bool blank) const
    {
        Picture picture;
        picture.width = 320;
        picture.height = 180;
        picture.rgba.assign(std::size_t{320} * 180 * 4, 255);
        for (int y = 0; y < 180; ++y)
            for (int x = 0; x < 320; ++x)
                for (int channel = 0; channel < 3; ++channel)
                {
                    const bool bar =
                        x / 32 == number_ && !blank; // a bar that moves with the number
                    picture.rgba[(static_cast<std::size_t>(y) * 320 + static_cast<std::size_t>(x)) *
                                     4 +
                                 static_cast<std::size_t>(channel)] =
                        bar ? 240 : static_cast<std::uint8_t>(blank ? 20 : 20 + y / 2);
                }
        std::error_code none;
        fs::remove(place("APS5_SCREENSHOT_TRIGGER"), none);
        save_picture(place("ANYPS5_SCREENSHOTS") /
                         format("shot-%lld.png", static_cast<long long>(now())),
                     picture, nullptr);
    }

    // As AnyPS5 does when a program ends by itself.
    static int end(int code)
    {
        write_file("anyps5-report.json",
                   format("{\"system\": {\"osVersion\": \"Windows 10.0 build 26300\", \"cpu\": "
                          "\"Test CPU\", \"gpu\": {\"name\": \"Test GPU\"}}, "
                          "\"run\": {\"exitCode\": %d}, \"missing\": {\"functions\": [{\"name\": "
                          "\"sceTestMissing\"}]}}",
                          code));
        return code;
    }

    long long last_command_ = 0;
    std::int64_t held_until_ = 0;
    Hold held_;
    int number_ = 1;
};

} // namespace

int fake_app()
{
    return FakeApp().run();
}

int child(const std::vector<std::string> &arguments)
{
    const std::string what = arguments.size() > 1 ? arguments[1] : std::string();
    const std::string value = arguments.size() > 2 ? arguments[2] : std::string();
    if (what == "say")
        std::printf("%s", value.c_str());
    if (what == "environment")
        std::printf("%s", text_of(place(value.c_str())).c_str());
    if (what == "folder")
        std::printf("%s", text_of(fs::current_path()).c_str());
    Process other;
    if (what == "parent")
    {
        ProcessOptions options;
        std::string error;
        options.program = own_program();
        options.arguments = {"child", "sleep"};
        std::printf("%lu\n", other.start(options, &error) ? other.id() : 0);
    }
    std::fflush(stdout);
    while (what == "busy") // until it is ended
        clock_now(1.0);
    if (what == "echo")
        for (std::string line; std::getline(std::cin, line);)
            std::printf("<%s>\n", line.c_str());
    if (what == "sleep" || what == "parent")
        std::this_thread::sleep_for(std::chrono::minutes(5));
    return what == "exit" ? std::atoi(value.c_str()) : 0;
}

} // namespace tester::testing
