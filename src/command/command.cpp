// ORION App Tester - The ps5test command: what it is asked to do, and its exit code.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "command/command.hpp"

#include "anyps5/app_files.hpp"
#include "anyps5/home.hpp"
#include "anyps5/zipped_app.hpp"
#include "base/progress.hpp"
#include "base/text.hpp"
#include "check/check.hpp"
#include "check/firmware.hpp"
#include "report/report.hpp"
#include "script/runner.hpp"
#include "script/script.hpp"
#include "script/spread.hpp"
#include "service/desk.hpp"
#include "service/mcp.hpp"
#include "service/settings.hpp"
#include "service/web_ui.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <exception>
#include <iostream>
#include <mutex>
#include <set>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace tester
{
namespace
{

constexpr const char *kUsage = R"(ps5test - tests a PS5 homebrew app on this PC

  ps5test ui                              the tester in your browser
  ps5test run <app folder> [tests]...     run tests: files, or folders of *.ps5test files;
                                          without any, three quick ones that suit every app
  ps5test check <app folder>              would a console accept the package?
  ps5test safety <app folder>             could it harm a console? Reads the app, does not run it
  ps5test open <app folder> [test file]   try the app by hand, set up as the file's first test
  ps5test setup --from <folder>           install AnyPS5 from its two release files
  ps5test setup --download                fetch these two files from AnyPS5's own page first
  ps5test mcp                             the tester for an AI agent, which starts this itself

The app folder is the one that goes to /data/homebrew on a console: eboot.bin, sce_sys, ...
A ZIP file with that folder in it, and without a password, does as well.

  --hardware <which>       ps5, ps5-slim or ps5-pro: only eight cores, slowed to that console's
                           speed, and an estimate of how the app would do on one;
                           pc: all this PC has (the usual)
  --report <folder>        where the results go (ps5test-report)
  --only <text>            only the tests with this in their name
  --at-once <number>       run this many tests at the same time, each on a console of its own
  --define <name>=<value>  the value of ${name} in the tests; ${app} is the app folder
  --accept                 keep the pictures of this run as the ones to compare with
  --anyps5 <folder>        use this AnyPS5 build (its relinker and libs), not the release
  --home <folder>          the tester's own folder
  --quiet                  print only the results
  --port <number>          for ui: the port of the page
  --network                for ui: let other computers in your network use the page as well
  --no-browser             for ui: only print the address

Settings made in the browser hold here too; an option goes before them.

Exit code: 0 all passed, 1 something failed, 2 the tests could not run.
Of safety: 0 nothing risky was found, 1 something was, 2 it could not look.
)";

struct Options
{
    std::vector<std::string> words; // everything that is no option
    fs::path home = usual_home();
    fs::path report;  // empty: ps5test-report, or none for safety
    fs::path program; // for the tester's own tests: a PC program to use as the app
    fs::path engine;
    fs::path from;
    std::string only;
    std::string hardware; // empty: what the settings say, and the same for at_once
    int at_once = 0;
    int port = 0;
    bool network = false;
    bool no_browser = false;
    Settings settings;
    Defines defines;
    bool download = false;
    bool accept = false;
    bool quiet = false;
    bool help = false;
    bool version = false;
};

bool g_in_progress = false; // the last line is one that is written over

void end_progress()
{
    if (g_in_progress)
        std::printf("\n");
    g_in_progress = false;
}

bool on_a_screen()
{
#ifdef _WIN32
    return GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_CHAR;
#else
    return isatty(STDOUT_FILENO) == 1;
#endif
}

void say(const std::string &text)
{
    std::string what;
    int percent = 0;
    if (read_progress(text, &what, &percent) && on_a_screen())
    {
        std::printf("\r%s", text.c_str());
        std::fflush(stdout);
        g_in_progress = true;
        return;
    }
    end_progress();
    std::printf("%s\n", text.c_str());
    std::fflush(stdout);
}

int complain(const std::string &text)
{
    end_progress();
    std::fflush(stdout);
    std::fprintf(stderr, "ps5test: %s\n", text.c_str());
    return kCouldNotRun;
}

bool read_options(const std::vector<std::string> &arguments, Options *options, std::string *error)
{
    for (std::size_t i = 0; i < arguments.size(); ++i)
    {
        std::string name = arguments[i];
        if (!name.starts_with("-"))
        {
            options->words.push_back(name);
            continue;
        }
        if (name == "--download" || name == "--accept" || name == "--quiet" ||
            name == "--network" || name == "--no-browser")
        {
            (name == "--download"  ? options->download
             : name == "--accept"  ? options->accept
             : name == "--quiet"   ? options->quiet
             : name == "--network" ? options->network
                                   : options->no_browser) = true;
            continue;
        }
        if (name == "--help" || name == "-h" || name == "--version")
        {
            (name == "--version" ? options->version : options->help) = true;
            continue;
        }
        std::string value;
        if (const std::size_t at = name.find('='); at != std::string::npos)
        {
            value = name.substr(at + 1);
            name.resize(at);
        }
        else if (i + 1 < arguments.size())
            value = arguments[++i];
        if (value.empty())
        {
            *error = name + " needs a value";
            return false;
        }
        if (name == "--report")
            options->report = path_of(value);
        else if (name == "--program")
            options->program = path_of(value);
        else if (name == "--home" || name == "--anyps5")
        {
            // Whole paths: the converter and the app are started in folders of their own.
            std::error_code code;
            (name == "--home" ? options->home : options->engine) =
                fs::absolute(path_of(value), code).lexically_normal();
        }
        else if (name == "--from")
            options->from = path_of(value);
        else if (name == "--only")
            options->only = value;
        else if (name == "--at-once")
        {
            std::int64_t number = 0;
            if (!parse_number(value, &number) || number < 1 || number > kMostAtOnce)
            {
                *error = format("--at-once wants a number from 1 to %d", kMostAtOnce);
                return false;
            }
            options->at_once = static_cast<int>(number);
        }
        else if (name == "--hardware")
        {
            options->hardware = lower(value);
            if (!is_hardware(options->hardware))
            {
                *error = std::string("--hardware is ") + kHardwareNames;
                return false;
            }
        }
        else if (name == "--port")
        {
            std::int64_t number = 0;
            if (!parse_number(value, &number) || number < 1 || number > 65535)
            {
                *error = "--port wants a number from 1 to 65535";
                return false;
            }
            options->port = static_cast<int>(number);
        }
        else if (name == "--define")
        {
            const std::size_t at = value.find('=');
            if (at == std::string::npos || at == 0)
            {
                *error = "--define wants <name>=<value>";
                return false;
            }
            options->defines[value.substr(0, at)] = value.substr(at + 1);
        }
        else
        {
            *error = "there is no option " + name + "; \"ps5test --help\" lists them";
            return false;
        }
    }
    return true;
}

std::string time_now()
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M", &local);
    return text;
}

// Test files as given; for a folder the *.ps5test files in it, by name.
std::vector<fs::path> test_files(const fs::path &given)
{
    std::error_code code;
    if (!fs::is_directory(given, code))
        return {given};
    std::vector<fs::path> files;
    for (const fs::directory_entry &entry : fs::directory_iterator(given, code))
        if (entry.is_regular_file(code) && lower(text_of(entry.path().extension())) == ".ps5test")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    return files;
}

// Whether a run of ours has put this into a folder for results: the page, the results, or a
// test's folder, which is called "01-Name-of-the-test" and has a timeline in it.
bool from_a_run(const fs::directory_entry &entry)
{
    const std::string name = text_of(entry.path().filename());
    std::error_code code;
    if (!entry.is_directory(code))
        return name == "index.html" || name == "results.json" || name == "results.txt";
    const std::size_t digits = name.find_first_not_of("0123456789");
    return digits != std::string::npos && digits >= 2 && name[digits] == '-' &&
           fs::exists(entry.path() / "timeline.txt", code);
}

// A folder for the results. What an earlier run left there goes, and nothing else does. One
// that only has other things in it is not ours to use.
bool make_report_folder(const fs::path &folder, std::string *error)
{
    constexpr const char *kMark = "results.json";
    std::error_code code;
    if (fs::exists(folder, code) && !fs::is_empty(folder, code))
    {
        if (!fs::is_directory(folder, code) || !fs::exists(folder / kMark, code))
        {
            *error =
                text_of(folder) +
                " holds something else than an earlier report; give another folder with --report";
            return false;
        }
        std::vector<fs::path> old;
        for (const fs::directory_entry &entry : fs::directory_iterator(folder, code))
            if (from_a_run(entry))
                old.push_back(entry.path());
        for (const fs::path &path : old)
            if (!remove_tree(path, error))
                return false;
    }
    // Marked from the start: a run that is stopped half way leaves a folder we know again.
    return write_file(folder / kMark, "{\"passed\": false, \"unfinished\": true}\n", error);
}

class Command
{
  public:
    explicit Command(Options options)
        : options_(std::move(options)), home_{options_.home, options_.engine}
    {
    }

    int setup()
    {
        std::string error;
        const Release &release = anyps5_release();
        if (!options_.engine.empty())
            return complain(
                "a build of your own needs no setup: give --anyps5 to run, check or open");
        if (!options_.from.empty() || options_.download)
        {
            HomeLock lock;
            const bool done =
                lock.take(home_, &error) &&
                (options_.from.empty() ? download_engine(home_, release.address, say, &error)
                                       : install_engine(home_, options_.from, say, &error));
            return done ? kAllWell : complain(error);
        }
        if (engine_ready(home_, &error))
        {
            say(std::string("AnyPS5 ") + release.version + " is installed in " +
                text_of(home_.engine()));
            return kAllWell;
        }
        say(std::string("The tester runs apps with AnyPS5 ") + release.version +
            ", a separate program (GPL-2.0). It needs these two files:\n");
        for (const ReleaseFile &file : {release.converter, release.libraries})
            say(std::string("  ") + release.address + "/" + file.name + "  (" +
                show_size(file.size) + ")");
        say("\nps5test setup --download        fetches and installs them\n"
            "ps5test setup --from <folder>   installs them from a folder you put them in");
        return kCouldNotRun;
    }

    int ui()
    {
        std::string error;
        Desk desk({home_, options_.program, {}});
        if (!desk.open(&error))
            return complain(error);
        WebUiOptions options;
        options.port = options_.port;
        options.network = options_.network;
        options.ready = [&](const std::string &address)
        {
            say("ORION App Tester is open in your browser. If it is not, open this address:\n\n  " +
                address + "\n");
            if (options_.network)
                say("Whoever has this address can run programs on this PC with your rights, and "
                    "what goes\nover the network can be read there. Use it only in a network you "
                    "trust.\n");
            say("Leave this window open while you use it. Ctrl+C ends it.");
            if (!options_.no_browser)
                open_browser(address);
        };
        return serve_web_ui(desk, options, &error) ? kAllWell : complain(error);
    }

    int mcp()
    {
        std::string error;
        Desk desk({home_, options_.program, {}});
        if (!desk.open(&error))
            return complain(error);
        serve_agents(desk, std::cin, std::cout);
        return kAllWell;
    }

    int check()
    {
        std::string error;
        HomeLock lock;
        if (!open_package(&error) || !lock.take(home_, &error))
            return complain(error);
        if (engine_ready(home_, &error))
        {
            if (!prepare_app(home_, package_, folders(), true, say, &error))
                return complain(error);
        }
        else
            say("AnyPS5 is not installed, so the functions the app calls are not looked at.");
        const std::vector<Finding> findings = check_package(package_, folders().imports());
        bool good = true;
        for (const Finding &finding : findings)
        {
            say(std::string(name_of(finding.weight)) + ": " + finding.title + "\n    " +
                finding.detail);
            good = good && finding.weight != Weight::problem;
        }
        say(findings.empty() ? "Nothing was found."
            : good           ? "\nNo problems."
                             : "\nThis would not work on a console.");
        return good ? kAllWell : kFailed;
    }

    // For the page, which shows how far it is.
    int unpack()
    {
        std::string error;
        return open_package(&error) ? kAllWell : complain(error);
    }

    // Needs no AnyPS5 and starts nothing, so it suits apps from people one does not know.
    int safety()
    {
        std::string error;
        if (!open_package(&error))
            return complain(error);
        RunResult result;
        result.app = package_;
        result.when = time_now();
        result.only_safety = true;
        result.safety = check_safety(package_.folder);
        result.firmware = check_firmware(package_.folder);
        if (!options_.report.empty() && (!make_report_folder(options_.report, &error) ||
                                         !write_report(result, options_.report, &error)))
            return complain(error);
        say(report_text(result));
        return result.safety.risk() >= Risk::careful ? kFailed : kAllWell;
    }

    int run()
    {
        if (options_.report.empty())
            options_.report = "ps5test-report";
        const auto began = std::chrono::steady_clock::now();
        std::string error;
        const Ps5Model *const console = console_called(options_.hardware);
        if (console != nullptr && options_.at_once > 1)
        {
            say("Like a PS5 the tests run one after the other: side by side they would "
                "take each other's speed.");
            options_.at_once = 1;
        }
        // One set for each test console, with its address filled in.
        std::vector<std::vector<Test>> tests(static_cast<std::size_t>(options_.at_once));
        HomeLock lock;
        if (!open_package(&error))
            return complain(error);
        for (int number = 1; number <= options_.at_once; ++number)
            if (!open_tests(number, &tests[static_cast<std::size_t>(number) - 1], &error))
                return complain(error);
        if (lies_in(options_.report, package_.folder))
            return complain("the results cannot go into the app's own folder, where they would "
                            "become a part of it; give another folder with --report");
        if (!lock.take(home_, &error) || !make_ready(&error) ||
            !make_report_folder(options_.report, &error))
            return complain(error);
        RunResult result;
        result.app = package_;
        result.when = time_now();
        result.planned = tests.front().size();
        result.at_once = options_.at_once =
            std::min(options_.at_once, static_cast<int>(result.planned));
        result.engine = options_.program.empty() ? home_.engine_name() : "";
        result.findings = check_package(package_, folders().imports());
        result.safety = check_safety(package_.folder);
        result.firmware = check_firmware(package_.folder);
        result.hardware = hardware_ = hardware_for(options_.settings, options_.hardware);
        if (console != nullptr)
            say(std::string("Like a ") + console->name + ": " + profile_text(hardware_));
        std::vector<Place> places;
        for (const Test &test : tests.back())
            places.push_back(place_of(test));
        std::mutex mutex;                 // the result, the report and what is said about them
        std::vector<std::size_t> numbers; // of the tests in the result
        bool written = true;
        const auto work = [&](std::size_t number, int console)
        {
            const Test &test = tests[static_cast<std::size_t>(console) - 1][number];
            // Told as it happens, unless that would be several stories mixed up.
            const bool live = !options_.quiet && options_.at_once == 1;
            if (live)
                say(format("\nTest %zu of %zu: ", number + 1, places.size()) + test.name);
            RunOptions options = run_options();
            options.console = console;
            TestResult done = run_test(
                test, options, format("%02zu-", number + 1) + file_name_for(test.name), live);

            const std::lock_guard one_at_a_time(mutex);
            if (live)
                say(done.passed ? "Passed" : "Failed: " + done.why);
            else if (!options_.quiet)
                say(format("%4zu of %zu", numbers.size() + 1, places.size()) + result_text(done));
            if (result.pc.empty())
                result.pc = done.pc;
            // In their order in the files, whichever ends first.
            const auto at = std::lower_bound(numbers.begin(), numbers.end(), number);
            result.tests.insert(result.tests.begin() + (at - numbers.begin()), std::move(done));
            numbers.insert(at, number);
            result.took = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - began)
                              .count();
            // After each test, so that a run that is stopped still leaves what it knows.
            written = write_report(result, options_.report, &error) && written;
            return written;
        };
        if (options_.at_once > 1 && !options_.quiet)
            say(format("\n%zu tests, %d at once", places.size(), options_.at_once));
        spread(places, options_.at_once, work);
        if (!written)
            return complain(error);
        std::error_code code;
        say("\n" + report_text(result) +
            "Report: " + text_of(fs::absolute(options_.report / "index.html", code)));
        return result.passed() ? kAllWell : kFailed;
    }

    int open()
    {
        std::string error;
        std::vector<Test> tests;
        HomeLock lock;
        if (!open_package(&error) ||
            (options_.words.size() > 2 && !open_tests(1, &tests, &error)) ||
            !lock.take(home_, &error) || !make_ready(&error))
            return complain(error);
        const fs::path logs = folders().root / "logs";
        if (!remove_tree(logs, &error))
            return complain(error);
        hardware_ = hardware_for(options_.settings, options_.hardware);
        RunOptions options = run_options();
        options.report = folders().root;
        if (!open_app(tests.empty() ? Test() : tests.front(), options, "logs", &error))
            return complain(error);
        say("What the app and its helpers printed is in " + text_of(logs));
        return kAllWell;
    }

  private:
    AppFolders folders() const
    {
        return AppFolders(home_.app(package_.title_id));
    }

    bool open_package(std::string *error)
    {
        if (options_.words.size() >= 2)
        {
            fs::path folder = path_of(options_.words[1]);
            return (!is_zip(folder) || unpack_app(home_, folder, say, &folder, error)) &&
                   read_package(folder, &package_, error);
        }
        *error = "which app? Write \"ps5test " + options_.words[0] + " <app folder>\"";
        return false;
    }

    // The tests as they are for one of the test consoles.
    bool open_tests(int console, std::vector<Test> *tests, std::string *error) const
    {
        std::vector<std::string> wrong;
        std::set<std::string> used;
        Defines defines = options_.defines;
        defines.try_emplace("app", text_of(package_.folder));
        if (!package_.version.empty())
            defines.try_emplace("version", package_.version);
        defines.try_emplace("address", show_address(address_of(console)));
        for (std::size_t i = 2; i < options_.words.size(); ++i)
        {
            const std::vector<fs::path> files = test_files(path_of(options_.words[i]));
            if (files.empty())
                wrong.push_back("there are no *.ps5test files in " + options_.words[i]);
            for (const fs::path &file : files)
                read_tests(file, defines, tests, &wrong, &used);
        }
        if (options_.words.size() == 2 && options_.words[0] == "run")
            parse_tests(quick_tests(), "quick tests", defines, tests, &wrong, &used);
        for (const auto &[name, value] : options_.defines)
            if (wrong.empty() && !used.contains(name))
                wrong.push_back("nothing in them has ${" + name + "}: --define " + name + "=" +
                                value + " changes nothing");
        if (!wrong.empty())
        {
            *error = "the tests have mistakes in them; nothing was run";
            for (const std::string &each : wrong)
                *error += "\n  " + each;
            return false;
        }
        std::erase_if(*tests, [&](const Test &test)
                      { return !contains(lower(test.name), lower(options_.only)); });
        if (!tests->empty())
            return true;
        *error = "no test has \"" + options_.only + "\" in its name";
        return false;
    }

    bool make_ready(std::string *error) const
    {
        const bool convert = options_.program.empty();
        if ((convert && !engine_ready(home_, error)) ||
            !prepare_app(home_, package_, folders(), convert, say, error))
            return false;
        // A new test console gets the shaders the first one has. Without them the app would be
        // slow in the first test there.
        const fs::path shaders = folders().shaders;
        std::error_code code;
        for (int console = 2; console <= options_.at_once && fs::exists(shaders, code); ++console)
        {
            const AppFolders other(folders().root, console);
            if (!fs::exists(other.shaders, code) &&
                !copy_tree(shaders, other.shaders, nullptr, error))
                return false;
        }
        return true;
    }

    RunOptions run_options() const
    {
        RunOptions options;
        options.home = home_;
        options.package = package_;
        options.program = options_.program;
        options.report = options_.report;
        options.accept = options_.accept;
        options.hardware = hardware_;
        return options;
    }

    Options options_;
    Home home_;
    Package package_;
    Hardware hardware_;
};

// Whether somebody has double-clicked the program: then its window is its own, and there is
// nobody who could read how to use it before that window goes.
bool opened_by_a_click()
{
#ifdef _WIN32
    DWORD others[2];
    // A script or an agent that starts us without a window takes what we print.
    return GetConsoleProcessList(others, 2) == 1 &&
           GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_CHAR;
#else
    return false;
#endif
}

int run_verb(Options options)
{
    std::string error;
    const std::string verb = options.words[0];
    if (!load_settings({options.home, {}}, &options.settings, &error))
        return complain(error);
    if (options.engine.empty() && verb != "setup")
        options.engine = options.settings.engine;
    if (options.hardware.empty())
        options.hardware = options.settings.hardware;
    if (options.at_once == 0)
        options.at_once = options.settings.at_once;
    Command command(std::move(options));
    if (verb == "run")
        return command.run();
    if (verb == "ui")
        return command.ui();
    if (verb == "mcp")
        return command.mcp();
    if (verb == "check")
        return command.check();
    if (verb == "unpack")
        return command.unpack();
    if (verb == "safety")
        return command.safety();
    if (verb == "open")
        return command.open();
    if (verb == "setup")
        return command.setup();
    return complain("there is no \"" + verb + "\"; \"ps5test --help\" lists what there is");
}

int run_words(const std::vector<std::string> &arguments)
{
    Options options;
    std::string error;
    if (!read_options(arguments, &options, &error))
        return complain(error);
    if (options.version)
    {
        say(std::string("ps5test ") + PS5TEST_VERSION + ", for AnyPS5 " + anyps5_release().version);
        return kAllWell;
    }
    if (options.words.empty() && !options.help && opened_by_a_click())
    {
        options.words = {"ui"};
        const int code = run_verb(std::move(options));
        if (code != kAllWell) // the window would take the reason with it
        {
            say("\nPress Enter to close this window.");
            std::getline(std::cin, error);
        }
        return code;
    }
    if (options.help || options.words.empty())
    {
        std::printf("%s", kUsage);
        return options.help ? kAllWell : kCouldNotRun;
    }
    return run_verb(std::move(options));
}

} // namespace

int run_command(const std::vector<std::string> &arguments)
{
    // The PC can refuse anything at any time, a folder that was there a moment ago for one.
    try
    {
        return run_words(arguments);
    }
    catch (const std::exception &trouble)
    {
        return complain(std::string("the PC did not play along: ") + trouble.what());
    }
}

} // namespace tester
