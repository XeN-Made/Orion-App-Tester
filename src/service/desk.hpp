// ORION App Tester - What the web page and the agents can do: runs, reports, tests, a live app.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Runs are ps5test commands of their own, the same as somebody would type them. A run that is
// stopped is a program that is ended, and nothing of it can be left over in here.

#pragma once

#include "base/process.hpp"
#include "script/runner.hpp"
#include "service/settings.hpp"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace tester
{

// Pieces of JSON, put together.
std::string json_object(const std::vector<std::pair<std::string, std::string>> &members);
std::string json_array(const std::vector<std::string> &elements);
std::string json_bool(bool value);

struct RunRequest
{
    std::string app;                // a title ID the tester knows, or a folder
    std::vector<std::string> tests; // files or folders; empty: the app's own, or the quick tests
    std::string text;               // tests as text, in place of files
    std::string only;
    std::string hardware; // "pc", the ID of a console, or empty for what the settings say
    int at_once = 0;      // 0: what the settings say
    bool accept = false;
    bool quick = false; // the quick tests, whatever else there is
};

class Desk
{
  public:
    struct Setup
    {
        Home home;
        fs::path program;                // for the tester's own tests: the app's stand-in
        std::vector<std::string> before; // and what its own program wants before a command
    };

    explicit Desk(Setup setup);
    ~Desk();
    Desk(const Desk &) = delete;
    Desk &operator=(const Desk &) = delete;

    bool open(std::string *error); // reads the settings
    const Home &home() const
    {
        return setup_.home;
    }

    std::string state(); // everything the page shows, as JSON
    bool change_settings(const json::Value &values, std::string *error);

    // ---- Apps and their tests ----
    bool add_app(const std::string &folder, std::string *id, std::string *error);
    // Unpacks a ZIP with an app in it, as a run; the app is on the list when that has ended.
    bool add_zip(const std::string &file, std::string *id, std::string *error);
    bool forget_app(const std::string &app, std::string *error);
    bool set_tests(const std::string &app, const std::string &tests, std::string *error);
    // The app's test files with what is in them, as JSON.
    bool tests(const std::string &app, std::string *json, std::string *error);
    // Writes a file into the app's tests. Mistakes in it are told, and it is written anyway only
    // when anyway is true: a person may be half way through.
    bool write_test(const std::string &app, const std::string &name, const std::string &text,
                    bool anyway, std::string *file, std::string *error);
    // What is wrong with a test, a line each; empty when nothing is.
    static std::string mistakes(const std::string &text, const fs::path &file);
    // Folders for somebody to choose from, as JSON.
    static bool folders(const std::string &path, std::string *json, std::string *error);

    // ---- Runs: one at a time ----
    bool run(const RunRequest &request, std::string *error);
    bool check(const std::string &app, std::string *error);
    bool safety(const std::string &app, std::string *error); // leaves a report
    bool open_by_hand(const std::string &app, std::string *error);
    bool install(std::string *error);
    void stop();
    bool wait(std::int64_t milliseconds); // whether nothing runs any more
    // The run, with the lines it has printed from this one on, as JSON.
    std::string job(std::size_t from);

    // ---- Reports ----
    fs::path reports() const;
    std::string report_list(); // newest first, as JSON
    bool delete_report(const std::string &id, std::string *error);
    // A file of a report, or an empty path when it is not one.
    fs::path report_file(const std::string &id, const std::string &file) const;

    // ---- An app that is told what to do step by step ----
    // setup: lines for the console before the app starts, as in a test.
    bool live_start(const std::string &app, const std::string &setup, const std::string &hardware,
                    std::string *json, std::string *error);
    bool live_do(const std::string &steps, std::string *json, std::string *error);
    bool live_picture(std::string *jpeg, std::string *error);
    std::string live_log(std::size_t lines);
    bool live_stop(std::string *json, std::string *error);

  private:
    struct Job
    {
        int id = 0;
        std::string kind; // "run", "check", "safety", "open", "setup", "unpack"
        std::string title;
        std::string report; // its ID
        Process process;
        std::thread reader;
        std::vector<std::string> lines;
        std::string doing; // and how far it is with that; empty: it does not say
        int percent = 0;
        fs::path unpacked; // an app to put on the list at the end
        bool running = false;
        bool stopped = false;
        int exit_code = 0;
    };
    struct Live
    {
        HomeLock lock;
        std::unique_ptr<LiveTest> test;
        fs::path folder;
        Hardware hardware;
        std::string app;
    };

    bool find(const std::string &app, KnownApp *known, Package *package, std::string *error);
    fs::path tests_of(const KnownApp &app, const Package &package) const;
    bool begin(const std::string &kind, const std::string &title,
               std::vector<std::string> arguments, const std::string &report, std::string *error);
    void finish_job();
    void clear_old_reports();
    std::string live_answer(const std::vector<StepResult> &steps);
    const Hardware &pc(); // measured once

    Setup setup_;
    std::mutex mutex_;      // of all but the live app
    std::mutex live_mutex_; // of that one; steps take their time
    Settings settings_;
    std::unique_ptr<Job> job_;
    int jobs_ = 0;
    std::unique_ptr<Live> live_;
    std::unique_ptr<Hardware> pc_;
};

// What is run for an app that has no tests yet.
const char *quick_tests();

} // namespace tester
