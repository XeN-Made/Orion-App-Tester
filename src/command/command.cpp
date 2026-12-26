// PS5 App Tester - The ps5test command: what it is asked to do, and its exit code.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "command/command.hpp"

#include "anyps5/app_files.hpp"
#include "anyps5/home.hpp"
#include "base/text.hpp"
#include "check/check.hpp"
#include "report/report.hpp"
#include "script/runner.hpp"
#include "script/script.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <exception>

namespace tester
{
namespace
{

constexpr const char *kUsage = R"(ps5test - tests a PS5 homebrew app on this PC

  ps5test run <app folder> <tests>...     run tests: files, or folders of *.ps5test files
  ps5test check <app folder>              look at the package without running it
  ps5test open <app folder> [test file]   try the app by hand, set up as the file's first test
  ps5test setup --from <folder>           install AnyPS5 from its two release files
  ps5test setup --download                fetch these two files from AnyPS5's own page first

The app folder is the one that goes to /data/homebrew on a console: eboot.bin, sce_sys, ...

  --report <folder>        where the results go (ps5test-report)
  --only <text>            only the tests with this in their name
  --define <name>=<value>  the value of ${name} in the tests; ${app} is the app folder
  --accept                 keep the pictures of this run as the ones to compare with
  --anyps5 <folder>        use this AnyPS5 build (its relinker and libs), not the release
  --home <folder>          the tester's own folder
  --quiet                  print only the results

Exit code: 0 all passed, 1 something failed, 2 the tests could not run.
)";

struct Options
{
    std::vector<std::string> words; // everything that is no option
    fs::path home = usual_home();
    fs::path report = "ps5test-report";
    fs::path program; // for the tester's own tests: a PC program to use as the app
    fs::path engine;
    fs::path from;
    std::string only;
    Defines defines;
    bool download = false;
    bool accept = false;
    bool quiet = false;
    bool help = false;
    bool version = false;
};

void say(const std::string &text)
{
    std::printf("%s\n", text.c_str());
    std::fflush(stdout);
}

int complain(const std::string &text)
{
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
        if (name == "--download" || name == "--accept" || name == "--quiet")
        {
            (name == "--download" ? options->download
             : name == "--accept" ? options->accept
                                  : options->quiet) = true;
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

    int run()
    {
        const auto began = std::chrono::steady_clock::now();
        std::string error;
        std::vector<Test> tests;
        HomeLock lock;
        if (!open_package(&error) || !open_tests(&tests, &error))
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
        result.planned = tests.size();
        result.engine = options_.program.empty() ? home_.engine_name() : "";
        result.findings = check_package(package_, folders().imports());
        const RunOptions options = run_options();
        for (std::size_t i = 0; i < tests.size(); ++i)
        {
            if (!options_.quiet)
                say(format("\nTest %zu of %zu: ", i + 1, tests.size()) + tests[i].name);
            result.tests.push_back(run_test(tests[i], options,
                                            format("%02zu-", i + 1) + file_name_for(tests[i].name),
                                            !options_.quiet));
            const TestResult &test = result.tests.back();
            if (!options_.quiet)
                say(test.passed ? "Passed" : "Failed: " + test.why);
            if (result.pc.empty())
                result.pc = test.pc;
            result.took = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - began)
                              .count();
            // After each test, so that a run that is stopped still leaves what it knows.
            if (!write_report(result, options_.report, &error))
                return complain(error);
        }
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
        if (!open_package(&error) || (options_.words.size() > 2 && !open_tests(&tests, &error)) ||
            !lock.take(home_, &error) || !make_ready(&error))
            return complain(error);
        const fs::path logs = folders().root / "logs";
        if (!remove_tree(logs, &error))
            return complain(error);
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
            return read_package(path_of(options_.words[1]), &package_, error);
        *error = "which app? Write \"ps5test " + options_.words[0] + " <app folder>\"";
        return false;
    }

    bool open_tests(std::vector<Test> *tests, std::string *error)
    {
        std::vector<std::string> wrong;
        options_.defines.try_emplace("app", text_of(package_.folder));
        for (std::size_t i = 2; i < options_.words.size(); ++i)
        {
            const std::vector<fs::path> files = test_files(path_of(options_.words[i]));
            if (files.empty())
                wrong.push_back("there are no *.ps5test files in " + options_.words[i]);
            for (const fs::path &file : files)
                read_tests(file, options_.defines, tests, &wrong);
        }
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
        *error = options_.words.size() < 3
                     ? std::string("which tests? Write \"ps5test run <app folder> <test file>\"")
                     : "no test has \"" + options_.only + "\" in its name";
        return false;
    }

    bool make_ready(std::string *error) const
    {
        const bool convert = options_.program.empty();
        return (!convert || engine_ready(home_, error)) &&
               prepare_app(home_, package_, folders(), convert, say, error);
    }

    RunOptions run_options() const
    {
        RunOptions options;
        options.home = home_;
        options.package = package_;
        options.program = options_.program;
        options.report = options_.report;
        options.accept = options_.accept;
        return options;
    }

    Options options_;
    Home home_;
    Package package_;
};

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
    if (options.help || options.words.empty())
    {
        std::printf("%s", kUsage);
        return options.help ? kAllWell : kCouldNotRun;
    }
    const std::string verb = options.words[0];
    Command command(std::move(options));
    if (verb == "run")
        return command.run();
    if (verb == "check")
        return command.check();
    if (verb == "open")
        return command.open();
    if (verb == "setup")
        return command.setup();
    return complain("there is no \"" + verb + "\"; \"ps5test --help\" lists what there is");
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
