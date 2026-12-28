// ORION App Tester - Tests: this PC next to a PS5, slowing an app and judging its figures.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.hpp"

#include "base/process.hpp"
#include "base/text.hpp"
#include "hardware/meter.hpp"

#include <bitset>
#include <chrono>
#include <thread>

namespace tester::testing
{
namespace
{

Hardware like_a_ps5()
{
    Hardware out;
    out.console = &kConsoles[0];
    out.pc.cores = 8;
    out.pc.gigahertz = 3.5;
    out.pc.cpu_known = true;
    out.pc.gpu = "Radeon RX 6700";
    out.pc.gpu_speed = 1.0;
    return out;
}

// A run at so many frames per second, with a thread and a graphics card this busy.
Measured run_of(double speed, double busiest, double graphics)
{
    Measured out;
    out.seconds = 20.0;
    out.frames = speed * out.seconds;
    out.slowest = speed;
    out.busiest = busiest;
    out.cores = busiest;
    out.graphics = graphics;
    out.memory = 1'000'000'000;
    return out;
}

std::string notes(const Judgement &judgement)
{
    std::string out;
    for (const std::string &note : judgement.notes)
        out += note + "\n";
    return out;
}

} // namespace

TEST(looks_at_this_pc)
{
    const Pc pc = look_at_pc();
    CHECK(!pc.system.empty());
    CHECK(!pc.cpu.empty());
    CHECK(pc.cores >= 1);
    CHECK(pc.threads >= pc.cores);
    CHECK(pc.memory > 1'000'000'000);
    CHECK(pc.gigahertz > 0.3 && pc.gigahertz < 8.0);
    CHECK(pc.core_speed() > 0.1 && pc.core_speed() < 5.0);
}

TEST(knows_processors)
{
    CHECK_EQUAL(work_per_clock("AuthenticAMD", 0x17, 0x71), 1.0); // the PS5's own kind
    CHECK(work_per_clock("AuthenticAMD", 0x17, 0x01) < 1.0);
    CHECK(work_per_clock("AuthenticAMD", 0x19, 0x75) > work_per_clock("AuthenticAMD", 0x19, 0x21));
    CHECK(work_per_clock("GenuineIntel", 6, 0xB7) > work_per_clock("GenuineIntel", 6, 0x9E));
    CHECK_EQUAL(work_per_clock("GenuineIntel", 6, 0x01), 0.0);
    CHECK_EQUAL(work_per_clock("SomebodyElse", 6, 0xB7), 0.0);
}

TEST(knows_graphics_cards_by_their_whole_name)
{
    CHECK_EQUAL(graphics_speed("AMD Radeon RX 6700 (RADV NAVI22)"), 1.0);
    CHECK_EQUAL(graphics_speed("AMD Radeon RX 6700 XT"), 1.2);
    CHECK_EQUAL(graphics_speed("AMD Radeon RX 7600M XT"), 0.9);
    CHECK_EQUAL(graphics_speed("NVIDIA GeForce RTX 4070"), 1.8);
    CHECK_EQUAL(graphics_speed("NVIDIA GeForce RTX 4070 Ti SUPER"), 2.4);
    CHECK(graphics_speed("NVIDIA GeForce RTX 4070 Laptop GPU") < 1.8);
    CHECK_EQUAL(graphics_speed("Microsoft Basic Render Driver"), 0.0);
    CHECK_EQUAL(graphics_speed(""), 0.0);
}

TEST(gives_an_app_no_more_cores_than_asked)
{
    CHECK_EQUAL(only_cores(1000), std::uint64_t{0});
    if (look_at_pc().cores < 2)
        return;
    const std::size_t threads = std::bitset<64>(only_cores(1)).count();
    CHECK(threads == 1 || threads == 2);
}

TEST(holds_an_app_for_the_right_time)
{
    CHECK_EQUAL(hold_for(0.004, 1.0), 0.0);
    CHECK_EQUAL(hold_for(0.004, 0.7), 0.0); // a slower PC gets all the time there is
    // Twice as fast: held for as long as it ran, but for what each hold costs it anyway.
    CHECK(hold_for(0.004, 2.0) < 0.004);
    CHECK(hold_for(0.004, 2.0) > 0.003);
    CHECK_EQUAL(hold_for(0.0001, 2.0), 0.0);
}

TEST(slows_a_program_down_and_measures_it)
{
    // Speeds as they really are would make this depend on the PC: here it is twice a PS5's.
    Hardware hardware = like_a_ps5();
    hardware.pc.gigahertz = clock_now(0.05);
    hardware.pc.per_clock = 2.0 * kConsoles[0].gigahertz / hardware.pc.gigahertz;
    ProcessOptions options;
    options.program = own_program();
    options.arguments = {"child", "busy"};
    Process process;
    std::string error;
    REQUIRE_MESSAGE(process.start(options, &error), error);
    Meter meter(hardware);
    meter.begin(process.id());
    meter.drawing();
    std::this_thread::sleep_for(std::chrono::milliseconds(2500));
    const Measured so_far = meter.result();
    meter.end();
    const Measured measured = meter.result();
    CHECK(so_far.busiest > 0.0);
    // A busy test PC wakes us late, so with a lot of room.
    CHECK(measured.ran > 0.3 && measured.ran < 0.8);
    CHECK(measured.busiest > 0.5);
    CHECK(measured.cores < 1.6);
    CHECK(measured.memory > 100'000);
    // It goes on afterwards, and is not left standing.
    CHECK(process.running());
    process.kill();
}

TEST(leaves_an_app_alone_at_the_pcs_own_speed)
{
    ProcessOptions options;
    options.program = own_program();
    options.arguments = {"child", "busy"};
    Process process;
    std::string error;
    REQUIRE_MESSAGE(process.start(options, &error), error);
    Meter meter({});
    meter.begin(process.id());
    CHECK(!meter.result().any());
    meter.drawing();
    std::this_thread::sleep_for(std::chrono::milliseconds(1300));
    process.kill();
    meter.end(); // also when it has gone already
    CHECK_EQUAL(meter.result().ran, 1.0);
}

TEST(reads_how_long_linux_graphics_worked)
{
    const std::string one = "pos:\t0\ndrm-driver:\tamdgpu\ndrm-client-id:\t7\n"
                            "drm-engine-gfx:\t2000000000 ns\ndrm-engine-compute:\t500000000 ns\n";
    const std::string other = "drm-client-id:\t8\ndrm-engine-gfx:\t1000000000 ns\n";
    CHECK_EQUAL(graphics_seconds({one}), 2.0);
    CHECK_EQUAL(graphics_seconds({one, one}), 2.0); // the same client, open twice
    CHECK_EQUAL(graphics_seconds({one, other}), 3.0);
    CHECK_EQUAL(graphics_seconds({"pos:\t0\nflags:\t02\n"}), -1.0);
    CHECK_EQUAL(graphics_seconds({}), -1.0);
}

TEST(judges_by_what_a_picture_needs)
{
    using Kind = Judgement::Kind;
    const Hardware ps5 = like_a_ps5();
    CHECK_CONTAINS(judge(run_of(60, 0.3, 0.4), ps5).text, "Likely 60");
    CHECK(judge(run_of(60, 0.3, 0.4), ps5).kind == Kind::good);
    CHECK_CONTAINS(judge(run_of(60, 0.95, 0.4), ps5).text, "Near the limit for 60");
    CHECK_CONTAINS(judge(run_of(60, 0.2, 0.95), ps5).text, "Near the limit for 60");
    CHECK_CONTAINS(judge(run_of(40, 0.99, 0.4), ps5).text, "Likely 30");
    CHECK_CONTAINS(judge(run_of(30, 0.99, 0.4), ps5).text, "Near the limit for 30");
    CHECK(judge(run_of(15, 0.99, 0.4), ps5).kind == Kind::bad);
    // Slow here for a reason that is not the hardware's.
    const Judgement waited = judge(run_of(30, 0.1, 0.2), ps5);
    CHECK_CONTAINS(waited.text, "Likely 60");
    CHECK_CONTAINS(notes(waited), "waited for something else");
    // The same work on graphics three times as fast would not fit on a PS5.
    Hardware strong = ps5;
    strong.pc.gpu_speed = 3.0;
    CHECK(judge(run_of(60, 0.3, 0.9), strong).kind == Kind::bad);
}

TEST(says_what_an_estimate_is_worth)
{
    Hardware hardware = like_a_ps5();
    CHECK(judge(run_of(60, 0.3, 0.4), Hardware()).kind == Judgement::Kind::unknown);
    Measured brief = run_of(60, 0.3, 0.4);
    brief.seconds = 1.0;
    CHECK(judge(brief, hardware).kind == Judgement::Kind::unknown);
    hardware.pc.gigahertz = 2.5;
    CHECK_CONTAINS(notes(judge(run_of(30, 0.95, 0.4), hardware)), "processor is slower");
    hardware = like_a_ps5();
    hardware.pc.gpu_speed = 0.0;
    CHECK_CONTAINS(notes(judge(run_of(60, 0.3, 0.9), hardware)), "about the processor only");
    Measured large = run_of(60, 0.3, 0.4);
    large.graphics_memory = 13'000'000'000;
    CHECK_CONTAINS(notes(judge(large, like_a_ps5())), "for an app");
    Measured uneven = run_of(60, 0.3, 0.4);
    uneven.slowest = 20.0;
    CHECK_CONTAINS(notes(judge(uneven, like_a_ps5())), "slowest second had 20");
    hardware.pc.cpu_known = false;
    CHECK_CONTAINS(notes(judge(run_of(60, 0.3, 0.4), hardware)), "is a guess");
}

TEST(knows_the_ps5_models)
{
    CHECK(console_called("ps5") == &kConsoles[0]);
    CHECK(console_called("pc") == nullptr);
    CHECK(is_hardware("pc") && is_hardware("ps5-slim") && !is_hardware("ps6") && !is_hardware(""));
    Hardware hardware = like_a_ps5();
    // What is near the limit on a PS5 and on a Slim fits on a Pro.
    const Measured heavy = run_of(60, 0.3, 0.95);
    CHECK_EQUAL(judge(heavy, hardware).text, "Near the limit for 60 frames per second on a PS5.");
    hardware.console = console_called("ps5-slim");
    CHECK_EQUAL(judge(heavy, hardware).text,
                "Near the limit for 60 frames per second on a PS5 Slim.");
    hardware.console = console_called("ps5-pro");
    CHECK(hardware.core_speed() < 1.0);
    CHECK_EQUAL(judge(heavy, hardware).text, "Likely 60 frames per second on a PS5 Pro.");
    Measured large = heavy;
    large.graphics_memory = 12'000'000'000; // 13 GB with the rest
    CHECK(!contains(notes(judge(large, hardware)), "for an app"));
    hardware.console = &kConsoles[0];
    CHECK_CONTAINS(notes(judge(large, hardware)), "A PS5 has about");
}

} // namespace tester::testing
