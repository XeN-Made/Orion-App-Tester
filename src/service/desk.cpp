// ORION App Tester - What the web page and the agents can do: runs, reports, tests, a live app.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/desk.hpp"

#include "anyps5/zipped_app.hpp"
#include "base/picture.hpp"
#include "base/progress.hpp"
#include "base/text.hpp"
#include "check/check.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>

#ifdef _WIN32
#include <windows.h>
#endif

namespace tester
{
namespace
{

constexpr int kPictureWidth = 1280; // for a page and for agents

std::string stamp()
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[32];
    std::strftime(text, sizeof(text), "%Y-%m-%d-%H%M%S", &local);
    return text;
}

bool is_app(const fs::path &folder)
{
    std::error_code code;
    return fs::exists(folder / "eboot.bin", code) &&
           fs::exists(folder / "sce_sys" / "param.json", code);
}

std::vector<fs::path> test_files(const fs::path &where)
{
    std::error_code code;
    if (fs::is_regular_file(where, code))
        return {where};
    std::vector<fs::path> files;
    for (const fs::directory_entry &entry : fs::directory_iterator(where, code))
        if (lower(text_of(entry.path().extension())) == ".ps5test")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    return files;
}

std::string measured_json(const Measured &measured, const Hardware &hardware)
{
    if (!measured.any())
        return "null";
    const Judgement judgement = judge(measured, hardware);
    return json_object({{"fps", format("%.1f", measured.speed())},
                        {"slowestFps", format("%.1f", measured.slowest)},
                        {"busiestThread", format("%.2f", measured.busiest)},
                        {"cores", format("%.2f", measured.cores)},
                        {"graphics", format("%.2f", measured.graphics)},
                        {"memory", std::to_string(measured.memory)},
                        {"verdict", json::quote(name_of(judgement.kind))},
                        {"onPs5", json::quote(judgement.text)}});
}

} // namespace

std::string json_object(const std::vector<std::pair<std::string, std::string>> &members)
{
    std::string out = "{";
    for (const auto &[name, value] : members)
        out += (out.size() > 1 ? ", " : "") + json::quote(name) + ": " + value;
    return out + "}";
}

std::string json_array(const std::vector<std::string> &elements)
{
    std::string out = "[";
    for (const std::string &element : elements)
        out += (out.size() > 1 ? ", " : "") + element;
    return out + "]";
}

std::string json_bool(bool value)
{
    return value ? "true" : "false";
}

const char *quick_tests()
{
    return "# The quick tests: good for any app, and a place to start from.\n"
           "test Starts and shows something\n"
           "start\n"
           "wait 3s\n"
           "picture after the start\n"
           "\n"
           "test Keeps running\n"
           "start\n"
           "wait 20s\n"
           "expect app\n"
           "picture after 20 seconds\n"
           "\n"
           "test Reads the controller\n"
           "start\n"
           "wait 2s\n"
           "press down, up, right, left\n"
           "wait 1s\n"
           "picture after some buttons\n";
}

Desk::Desk(Setup setup) : setup_(std::move(setup))
{
}

Desk::~Desk()
{
    stop();
    const std::lock_guard lock(mutex_);
    finish_job();
}

bool Desk::open(std::string *error)
{
    const std::lock_guard lock(mutex_);
    if (!load_settings(setup_.home, &settings_, error))
        return false;
    if (setup_.home.own_engine.empty())
        setup_.home.own_engine = settings_.engine;
    return make_home(setup_.home, error);
}

const Hardware &Desk::pc()
{
    if (pc_ == nullptr)
        pc_ = std::make_unique<Hardware>(hardware_for(settings_, "pc"));
    return *pc_;
}

std::string Desk::state()
{
    const std::string reports = report_list();
    const std::lock_guard lock(mutex_);
    std::string why;
    const bool ready = !setup_.program.empty() || engine_ready(setup_.home, &why);
    const Release &release = anyps5_release();
    std::vector<std::string> apps;
    for (const KnownApp &app : settings_.apps)
    {
        Package package;
        std::string error;
        const bool there = read_package(app.folder, &package, &error);
        const fs::path tests = there ? tests_of(app, package) : app.tests;
        apps.push_back(json_object(
            {{"folder", json::quote(text_of(app.folder))},
             {"id", json::quote(there ? package.title_id : text_of(app.folder))},
             {"name", json::quote(there ? package.name : text_of(app.folder.filename()))},
             {"version", json::quote(package.version)},
             {"error", json::quote(error)},
             {"tests", json::quote(text_of(tests))},
             {"testFiles", std::to_string(test_files(tests).size())}}));
    }
    const Pc &mine = pc().pc;
    std::vector<std::string> consoles;
    for (const Ps5Model &console : kConsoles)
    {
        Hardware beside;
        beside.console = &console;
        beside.pc = mine;
        consoles.push_back(
            json_object({{"id", json::quote(console.id)},
                         {"name", json::quote(console.name)},
                         {"about", json::quote(console.about)},
                         {"gigahertz", format("%g", console.gigahertz)},
                         {"graphics", format("%g", console.graphics)},
                         {"coreSpeed", format("%.2f", beside.core_speed())},
                         {"graphicsSpeed", format("%.2f", beside.graphics_speed())}}));
    }
    return json_object(
        {{"version", json::quote(PS5TEST_VERSION)},
         {"home", json::quote(text_of(setup_.home.root))},
         {"program", json::quote(text_of(own_program()))},
         {"engine",
          json_object({{"ready", json_bool(ready)},
                       {"name", json::quote(setup_.home.engine_name())},
                       {"why", json::quote(why)},
                       {"address", json::quote(release.address)},
                       {"size", std::to_string(release.converter.size + release.libraries.size)}})},
         {"pc", json_object({{"system", json::quote(mine.system)},
                             {"cpu", json::quote(mine.cpu)},
                             {"cores", std::to_string(mine.cores)},
                             {"threads", std::to_string(mine.threads)},
                             {"gigahertz", format("%.2f", mine.gigahertz)},
                             {"coreSpeed", format("%.2f", mine.core_speed())},
                             {"cpuKnown", json_bool(mine.cpu_known)},
                             {"gpu", json::quote(mine.gpu)},
                             {"graphicsSpeed", format("%.2f", mine.gpu_speed)},
                             {"memory", std::to_string(mine.memory)}})},
         {"consoles", json_array(consoles)},
         {"settings", settings_.text()},
         {"apps", json_array(apps)},
         {"busy", json_bool(job_ != nullptr && job_->running)},
         {"reports", reports}});
}

bool Desk::change_settings(const json::Value &values, std::string *error)
{
    const std::lock_guard lock(mutex_);
    Settings changed = settings_;
    if (!changed.take(values, error))
        return false;
    changed.apps = settings_.apps; // these have calls of their own
    if (!save_settings(setup_.home, changed, error))
        return false;
    settings_ = changed;
    setup_.home.own_engine = changed.engine;
    pc_.reset();
    return true;
}

// ---- Apps and their tests ----

bool Desk::add_app(const std::string &folder, std::string *id, std::string *error)
{
    const std::lock_guard lock(mutex_);
    KnownApp app;
    Package package;
    if (!find(folder, &app, &package, error))
        return false;
    *id = package.title_id;
    return true;
}

bool Desk::add_zip(const std::string &file, std::string *id, std::string *error)
{
    const std::lock_guard lock(mutex_);
    const fs::path zip = path_of(file).lexically_normal();
    fs::path folder;
    if (!place_for_zip(setup_.home, zip, &folder, error) ||
        !begin("unpack", text_of(zip.filename()), {"unpack", text_of(zip)}, "", error))
        return false;
    job_->unpacked = folder;
    *id = text_of(folder.filename());
    return true;
}

// By title ID, folder or ZIP file. A folder that is new is kept from now on.
bool Desk::find(const std::string &app, KnownApp *known, Package *package, std::string *error)
{
    for (const KnownApp &each : settings_.apps)
        if (std::string ignored; read_package(each.folder, package, &ignored) &&
                                 (package->title_id == app || text_of(each.folder) == app))
        {
            *known = each;
            return true;
        }
    fs::path folder = path_of(app).lexically_normal();
    if (app.empty() || !folder.is_absolute())
    {
        *error = app.empty() ? "which app?"
                             : "the tester does not know the app \"" + app +
                                   "\"; give the whole path of its folder or ZIP file";
        return false;
    }
    if (is_zip(folder) &&
        !unpack_app(setup_.home, folder, [](const std::string &) {}, &folder, error))
        return false;
    if (!read_package(folder, package, error))
        return false;
    // The same app from another folder takes the place of the old one, and keeps its tests.
    for (KnownApp &each : settings_.apps)
        if (Package other;
            read_package(each.folder, &other, error) && other.title_id == package->title_id)
        {
            each.folder = folder;
            *known = each;
            return save_settings(setup_.home, settings_, error);
        }
    *known = {folder, {}};
    settings_.apps.push_back(*known);
    return save_settings(setup_.home, settings_, error);
}

bool Desk::forget_app(const std::string &app, std::string *error)
{
    const std::lock_guard lock(mutex_);
    const auto meant = [&](const KnownApp &each)
    {
        Package package;
        std::string ignored;
        return text_of(each.folder) == app ||
               (read_package(each.folder, &package, &ignored) && package.title_id == app);
    };
    const auto found = std::find_if(settings_.apps.begin(), settings_.apps.end(), meant);
    if (found == settings_.apps.end())
        return true;
    if (!forget_unpacked(setup_.home, found->folder, error))
        return false;
    settings_.apps.erase(found);
    return save_settings(setup_.home, settings_, error);
}

bool Desk::set_tests(const std::string &app, const std::string &tests, std::string *error)
{
    const std::lock_guard lock(mutex_);
    KnownApp known;
    Package package;
    std::error_code code;
    const fs::path where = path_of(tests).lexically_normal();
    if (!find(app, &known, &package, error))
        return false;
    if (!tests.empty() && (!where.is_absolute() || !fs::exists(where, code)))
    {
        *error = "there is no " + tests;
        return false;
    }
    for (KnownApp &each : settings_.apps)
        if (each.folder == known.folder)
            each.tests = tests.empty() ? fs::path() : where;
    return save_settings(setup_.home, settings_, error);
}

fs::path Desk::tests_of(const KnownApp &app, const Package &package) const
{
    return app.tests.empty() ? setup_.home.root / "tests" / path_of(package.title_id) : app.tests;
}

bool Desk::tests(const std::string &app, std::string *json, std::string *error)
{
    const std::lock_guard lock(mutex_);
    KnownApp known;
    Package package;
    if (!find(app, &known, &package, error))
        return false;
    const fs::path where = tests_of(known, package);
    std::vector<std::string> files;
    for (const fs::path &file : test_files(where))
    {
        std::string text;
        read_file(file, &text);
        files.push_back(json_object({{"name", json::quote(text_of(file.filename()))},
                                     {"file", json::quote(text_of(file))},
                                     {"text", json::quote(text)},
                                     {"mistakes", json::quote(mistakes(text, file))}}));
    }
    *json = json_object({{"folder", json::quote(text_of(where))}, {"files", json_array(files)}});
    return true;
}

std::string Desk::mistakes(const std::string &text, const fs::path &file)
{
    std::vector<Test> tests;
    std::vector<std::string> wrong;
    // Values the command line gives are not known here; any will do.
    Defines defines = {{"app", "/app"}, {"version", "01.000.000"}, {"address", "127.0.0.1"}};
    parse_tests(text, file, defines, &tests, &wrong);
    std::string out;
    for (const std::string &each : wrong)
        out += (out.empty() ? "" : "\n") + each;
    return out;
}

bool Desk::write_test(const std::string &app, const std::string &name, const std::string &text,
                      bool anyway, std::string *file, std::string *error)
{
    const std::lock_guard lock(mutex_);
    KnownApp known;
    Package package;
    if (!find(app, &known, &package, error))
        return false;
    fs::path folder = tests_of(known, package);
    std::error_code code;
    if (fs::is_regular_file(folder, code))
        folder = folder.parent_path();
    std::string plain = name;
    if (lower(plain).ends_with(".ps5test"))
        plain.resize(plain.size() - 8);
    if (trim(plain).empty() || path_of(plain).filename() != path_of(plain) || plain.front() == '.')
    {
        *error = "a test file needs a plain name, such as \"library\"";
        return false;
    }
    const fs::path where = folder / path_of(plain + ".ps5test");
    if (!anyway)
        if (const std::string wrong = mistakes(text, where); !wrong.empty())
        {
            *error = "the test has mistakes in it and was not written:\n" + wrong;
            return false;
        }
    *file = text_of(where);
    return make_home(setup_.home, error) && write_file(where, text, error);
}

bool Desk::folders(const std::string &path, std::string *json, std::string *error)
{
    std::vector<std::string> entries;
    const auto add = [&](const std::string &name, const fs::path &folder)
    {
        entries.push_back(json_object({{"name", json::quote(name)},
                                       {"path", json::quote(text_of(folder))},
                                       {"app", json_bool(is_app(folder))},
                                       {"zip", json_bool(is_zip(folder))}}));
    };
    fs::path here = path.empty() ? user_folder() : path_of(path).lexically_normal();
    std::error_code code;
#ifdef _WIN32
    if (path == "/")
    {
        for (int i = 0; i < 26; ++i)
            if (((GetLogicalDrives() >> i) & 1) != 0)
                add(std::string(1, static_cast<char>('A' + i)) + ":",
                    path_of(std::string(1, static_cast<char>('A' + i)) + ":/"));
        *json = json_object(
            {{"path", "\"\""}, {"up", "\"\""}, {"app", "false"}, {"entries", json_array(entries)}});
        return true;
    }
#endif
    if (!here.is_absolute() || !fs::is_directory(here, code))
    {
        *error = "there is no folder " + text_of(here);
        return false;
    }
    std::vector<fs::path> all;
    for (auto entry =
             fs::directory_iterator(here, fs::directory_options::skip_permission_denied, code);
         !code && entry != fs::directory_iterator(); entry.increment(code))
    {
        std::error_code none;
        const std::string name = text_of(entry->path().filename());
        if ((entry->is_directory(none) || is_zip(entry->path())) && !name.starts_with('.') &&
            !name.starts_with('$'))
            all.push_back(entry->path());
    }
    std::sort(all.begin(), all.end(), [](const fs::path &a, const fs::path &b)
              { return lower(text_of(a.filename())) < lower(text_of(b.filename())); });
    for (const fs::path &folder : all)
        add(text_of(folder.filename()), folder);
    const bool top = here == here.root_path();
#ifdef _WIN32
    const std::string up = top ? "/" : text_of(here.parent_path());
#else
    const std::string up = top ? "" : text_of(here.parent_path());
#endif
    *json = json_object({{"path", json::quote(text_of(here))},
                         {"up", json::quote(up)},
                         {"app", json_bool(is_app(here))},
                         {"entries", json_array(entries)}});
    return true;
}

// ---- Runs ----

void Desk::finish_job()
{
    if (job_ != nullptr && job_->reader.joinable())
        job_->reader.join();
}

bool Desk::begin(const std::string &kind, const std::string &title,
                 std::vector<std::string> arguments, const std::string &report, std::string *error)
{
    if (job_ != nullptr && job_->running)
    {
        *error = "something is already running (" + job_->title + "); wait for it or stop it";
        return false;
    }
    finish_job();
    auto job = std::make_unique<Job>();
    job->id = ++jobs_;
    job->kind = kind;
    job->title = title;
    job->report = report;
    ProcessOptions options;
    options.program = own_program();
    options.arguments = setup_.before;
    options.arguments.insert(options.arguments.end(), arguments.begin(), arguments.end());
    options.arguments.insert(options.arguments.end(), {"--home", text_of(setup_.home.root)});
    if (!setup_.home.own_engine.empty() && kind != "setup")
        options.arguments.insert(options.arguments.end(),
                                 {"--anyps5", text_of(setup_.home.own_engine)});
    if (!setup_.program.empty() && kind != "check" && kind != "safety")
        options.arguments.insert(options.arguments.end(), {"--program", text_of(setup_.program)});
    options.folder = setup_.home.root;
    options.pipe = true;
    if (!job->process.start(options, error))
        return false;
    job->running = true;
    job_ = std::move(job);
    job_->reader = std::thread(
        [this, now = job_.get()]
        {
            std::string rest;
            char buffer[4096];
            const auto line = [&](std::string text)
            {
                while (text.ends_with('\r'))
                    text.pop_back();
                const std::lock_guard lock(mutex_);
                if (read_progress(text, &now->doing, &now->percent))
                    return;
                now->doing.clear();
                now->lines.push_back(std::move(text));
            };
            while (const std::size_t got = now->process.read(buffer, sizeof(buffer)))
            {
                rest.append(buffer, got);
                for (std::size_t end = 0; (end = rest.find('\n')) != std::string::npos;)
                {
                    line(rest.substr(0, end));
                    rest.erase(0, end + 1);
                }
            }
            if (!rest.empty())
                line(rest);
            while (!now->process.wait(100))
                continue;
            const std::lock_guard lock(mutex_);
            now->exit_code = now->process.exit_code();
            now->doing.clear();
            if (KnownApp app; now->exit_code == 0 && !now->stopped && !now->unpacked.empty())
                if (Package package; !find(text_of(now->unpacked), &app, &package, &rest))
                    now->lines.push_back(rest);
            now->running = false;
        });
    return true;
}

bool Desk::run(const RunRequest &request, std::string *error)
{
    const std::lock_guard lock(mutex_);
    KnownApp known;
    Package package;
    if (!find(request.app, &known, &package, error))
        return false;
    if (!request.hardware.empty() && !is_hardware(request.hardware))
    {
        *error = std::string("the hardware is ") + kHardwareNames;
        return false;
    }
    if (job_ != nullptr && job_->running)
        return begin("run", "", {}, "", error); // which says why not
    std::vector<std::string> arguments = {"run", text_of(package.folder)};
    if (!request.text.empty())
    {
        const fs::path file = setup_.home.root / "given.ps5test";
        if (const std::string wrong = mistakes(request.text, file); !wrong.empty())
        {
            *error = "the tests have mistakes in them; nothing was run\n" + wrong;
            return false;
        }
        if (!write_file(file, request.text, error))
            return false;
        arguments.push_back(text_of(file));
    }
    else if (!request.tests.empty())
        arguments.insert(arguments.end(), request.tests.begin(), request.tests.end());
    else if (const fs::path own = tests_of(known, package);
             !request.quick && !test_files(own).empty())
        arguments.push_back(text_of(own));
    // With no test at all the command runs the quick ones.
    const std::string report = stamp() + "-" + package.title_id;
    const std::string hardware = request.hardware.empty() ? settings_.hardware : request.hardware;
    const int at_once = request.at_once > 0 ? request.at_once : settings_.at_once;
    arguments.insert(arguments.end(),
                     {"--report", text_of(reports() / path_of(report)), "--hardware", hardware,
                      "--at-once", std::to_string(at_once)});
    if (!request.only.empty())
        arguments.push_back("--only=" + request.only);
    if (request.accept)
        arguments.emplace_back("--accept");
    clear_old_reports();
    return begin("run", package.name, std::move(arguments), report, error);
}

bool Desk::check(const std::string &app, std::string *error)
{
    const std::lock_guard lock(mutex_);
    KnownApp known;
    Package package;
    return find(app, &known, &package, error) &&
           begin("check", package.name, {"check", text_of(package.folder)}, "", error);
}

bool Desk::safety(const std::string &app, std::string *error)
{
    const std::lock_guard lock(mutex_);
    KnownApp known;
    Package package;
    if (!find(app, &known, &package, error))
        return false;
    if (job_ != nullptr && job_->running)
        return begin("safety", "", {}, "", error); // which says why not
    const std::string report = stamp() + "-" + package.title_id;
    clear_old_reports();
    return begin(
        "safety", package.name,
        {"safety", text_of(package.folder), "--report", text_of(reports() / path_of(report))},
        report, error);
}

bool Desk::open_by_hand(const std::string &app, std::string *error)
{
    const std::lock_guard lock(mutex_);
    KnownApp known;
    Package package;
    return find(app, &known, &package, error) &&
           begin("open", package.name,
                 {"open", text_of(package.folder), "--hardware", settings_.hardware}, "", error);
}

bool Desk::install(std::string *error)
{
    const std::lock_guard lock(mutex_);
    return begin("setup", "AnyPS5", {"setup", "--download"}, "", error);
}

void Desk::stop()
{
    const std::lock_guard lock(mutex_);
    if (job_ == nullptr || !job_->running)
        return;
    job_->stopped = true;
    job_->process.kill();
}

bool Desk::wait(std::int64_t milliseconds)
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    while (true)
    {
        {
            const std::lock_guard lock(mutex_);
            if (job_ == nullptr || !job_->running)
                return true;
        }
        if (std::chrono::steady_clock::now() >= until)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}

std::string Desk::job(std::size_t from)
{
    const std::lock_guard lock(mutex_);
    if (job_ == nullptr)
        return "null";
    std::vector<std::string> lines;
    for (std::size_t i = from; i < job_->lines.size(); ++i)
        lines.push_back(json::quote(job_->lines[i]));
    std::string results = "null";
    if (std::string text; !job_->report.empty() &&
                          read_file(reports() / path_of(job_->report) / "results.json", &text))
        if (json::Value value; json::parse(text, &value) && value["tests"].is_array())
            results = text;
    return json_object(
        {{"id", std::to_string(job_->id)},
         {"kind", json::quote(job_->kind)},
         {"title", json::quote(job_->title)},
         {"running", json_bool(job_->running)},
         {"stopped", json_bool(job_->stopped)},
         {"exitCode", std::to_string(job_->exit_code)},
         {"report", json::quote(job_->report)},
         {"lines", json_array(lines)},
         {"progress", job_->doing.empty()
                          ? "null"
                          : json_object({{"what", json::quote(job_->doing)},
                                         {"percent", std::to_string(job_->percent)}})},
         {"next", std::to_string(job_->lines.size())},
         {"results", results}});
}

// ---- Reports ----

fs::path Desk::reports() const
{
    return setup_.home.root / "reports";
}

std::string Desk::report_list()
{
    std::vector<std::string> ids;
    std::error_code code;
    for (const fs::directory_entry &entry : fs::directory_iterator(reports(), code))
        if (fs::exists(entry.path() / "index.html", code))
            ids.push_back(text_of(entry.path().filename()));
    std::sort(ids.rbegin(), ids.rend());
    std::vector<std::string> out;
    for (const std::string &id : ids)
    {
        std::string text;
        json::Value results;
        if (!read_file(reports() / path_of(id) / "results.json", &text) ||
            !json::parse(text, &results))
            continue;
        std::size_t passed = 0;
        for (const json::Value &test : results["tests"].elements())
            passed += test["passed"].bool_or(false) ? 1 : 0;
        out.push_back(
            json_object({{"id", json::quote(id)},
                         {"name", json::quote(results["name"].string_or(""))},
                         {"version", json::quote(results["version"].string_or(""))},
                         {"when", json::quote(results["when"].string_or(""))},
                         {"hardware", json::quote(results["hardware"].string_or("pc"))},
                         {"passed", json_bool(results["passed"].bool_or(false))},
                         {"unfinished", json_bool(results["unfinished"].bool_or(false))},
                         {"onlySafety", json_bool(results["onlySafety"].bool_or(false))},
                         {"risk", json::quote(results["safety"]["risk"].string_or(""))},
                         {"headline", json::quote(results["safety"]["headline"].string_or(""))},
                         {"good", std::to_string(passed)},
                         {"tests", std::to_string(results["tests"].size())}}));
    }
    return json_array(out);
}

fs::path Desk::report_file(const std::string &id, const std::string &file) const
{
    // Nothing outside the report, however it is asked for.
    const auto plain = [](const std::string &text)
    {
        return !contains(text, "..") && !contains(text, "\\") && !contains(text, ":") &&
               !text.starts_with('/');
    };
    if (id.empty() || contains(id, "/") || !plain(id) || !plain(file))
        return {};
    const fs::path folder = reports() / path_of(id);
    const fs::path path = file.empty() ? folder : folder / path_of(file);
    std::error_code code;
    return fs::exists(folder / "results.json", code) && fs::exists(path, code) ? path : fs::path();
}

bool Desk::delete_report(const std::string &id, std::string *error)
{
    const std::lock_guard lock(mutex_);
    const fs::path folder = report_file(id, "");
    if (folder.empty() || (job_ != nullptr && job_->running && job_->report == id))
    {
        *error = folder.empty() ? "there is no such report" : "this run has not ended yet";
        return false;
    }
    return remove_tree(folder, error);
}

void Desk::clear_old_reports()
{
    std::vector<fs::path> all;
    std::error_code code;
    for (const fs::directory_entry &entry : fs::directory_iterator(reports(), code))
        if (fs::exists(entry.path() / "results.json", code))
            all.push_back(entry.path());
    std::sort(all.begin(), all.end());
    const auto keep = static_cast<std::size_t>(settings_.keep_reports);
    for (std::size_t i = 0; i + keep <= all.size(); ++i) // room for the new one as well
        remove_tree(all[i]);
}

// ---- A live app ----

std::string Desk::live_answer(const std::vector<StepResult> &steps)
{
    std::vector<std::string> done;
    for (const StepResult &step : steps)
        done.push_back(json_object({{"step", json::quote(step.text)},
                                    {"ok", json_bool(step.outcome == Outcome::passed)},
                                    {"took", std::to_string(step.took)},
                                    {"message", json::quote(step.message)}}));
    std::vector<std::string> events;
    for (const Event &event : live_->test->new_events())
        events.push_back(json_object({{"at", std::to_string(event.at)},
                                      {"kind", json::quote(name_of(event.kind))},
                                      {"text", json::quote(event.text)}}));
    return json_object({{"app", json::quote(live_->app)},
                        {"running", json_bool(live_->test->app_runs())},
                        {"steps", json_array(done)},
                        {"events", json_array(events)},
                        {"measured", measured_json(live_->test->measured(), live_->hardware)}});
}

bool Desk::live_start(const std::string &app, const std::string &setup, const std::string &hardware,
                      std::string *json, std::string *error)
{
    const std::lock_guard live_lock(live_mutex_);
    if (live_ != nullptr)
    {
        *error = live_->app + " is already open; stop it first";
        return false;
    }
    auto live = std::make_unique<Live>();
    KnownApp known;
    RunOptions options;
    {
        const std::lock_guard lock(mutex_);
        if (!find(app, &known, &options.package, error))
            return false;
        options.home = setup_.home;
        options.program = setup_.program;
        const std::string kind = hardware.empty() ? settings_.hardware : hardware;
        if (!is_hardware(kind))
        {
            *error = std::string("the hardware is ") + kHardwareNames;
            return false;
        }
        options.hardware = pc();
        options.hardware.console = console_called(kind);
    }
    std::vector<Test> tests;
    std::vector<std::string> wrong;
    const Defines defines = {{"app", text_of(options.package.folder)},
                             {"version", options.package.version},
                             {"address", show_address(kThisPc)}};
    if (!parse_tests("test Live\n" + setup + "\nstart\n", known.folder / "live.ps5test", defines,
                     &tests, &wrong))
    {
        *error = "the setup has mistakes in it:";
        for (const std::string &each : wrong)
            *error += "\n" + each;
        return false;
    }
    const AppFolders folders(options.home.app(options.package.title_id));
    const bool convert = options.program.empty();
    if (!live->lock.take(options.home, error) || (convert && !engine_ready(options.home, error)) ||
        !prepare_app(
            options.home, options.package, folders, convert, [](const std::string &) {}, error))
        return false;
    options.report = options.home.root / "live";
    if (!remove_tree(options.report, error))
        return false;
    live->folder = options.report;
    live->app = options.package.name;
    live->hardware = options.hardware;
    const std::vector<Step> steps = tests.front().steps;
    tests.front().steps.clear();
    live->test = std::make_unique<LiveTest>(tests.front(), options, "app");
    if (!live->test->begin(error))
        return false;
    live_ = std::move(live);
    std::vector<StepResult> done;
    for (const Step &step : steps)
    {
        done.push_back(live_->test->take(step));
        if (done.back().outcome != Outcome::passed)
            break;
    }
    *json = live_answer(done);
    return true;
}

bool Desk::live_do(const std::string &steps, std::string *json, std::string *error)
{
    const std::lock_guard live_lock(live_mutex_);
    if (live_ == nullptr)
    {
        *error = "no app is open; start one first";
        return false;
    }
    std::vector<Test> tests;
    std::vector<std::string> wrong;
    // As if the app had been started in the same test: what the console is like is settled.
    const Defines defines = {{"address", show_address(kThisPc)}};
    if (!parse_tests("test Live\nstart\n" + steps + "\n", live_->folder / "live.ps5test", defines,
                     &tests, &wrong) ||
        tests.size() != 1)
    {
        *error = wrong.empty() ? "these are to be steps, not tests" : "nothing was done:";
        for (const std::string &each : wrong)
            *error +=
                "\n" + each.substr(each.find(": ") == std::string::npos ? 0 : each.find(": ") + 2);
        return false;
    }
    std::vector<StepResult> done;
    for (std::size_t i = 1; i < tests.front().steps.size(); ++i)
    {
        done.push_back(live_->test->take(tests.front().steps[i]));
        if (done.back().outcome != Outcome::passed)
            break;
    }
    *json = live_answer(done);
    return true;
}

bool Desk::live_picture(std::string *jpeg, std::string *error)
{
    const std::lock_guard live_lock(live_mutex_);
    if (live_ == nullptr)
    {
        *error = "no app is open; start one first";
        return false;
    }
    Step step;
    step.act = Act::picture;
    step.source = "picture now";
    step.text = "now";
    const StepResult done = live_->test->take(step);
    Picture picture;
    // One that is a single colour fails the step, and is still what there is to see.
    if (done.outcome != Outcome::passed && !contains(done.message, "one colour"))
    {
        *error = done.message;
        return false;
    }
    if (!load_picture(live_->folder / "app" / "now.png", &picture, error))
        return false;
    *jpeg = jpeg_of(smaller(picture, kPictureWidth), 85);
    return true;
}

std::string Desk::live_log(std::size_t lines)
{
    const std::lock_guard live_lock(live_mutex_);
    return live_ == nullptr ? std::string() : live_->test->last_output(lines);
}

bool Desk::live_stop(std::string *json, std::string *error)
{
    const std::lock_guard live_lock(live_mutex_);
    if (live_ == nullptr)
    {
        *error = "no app is open";
        return false;
    }
    live_->test->end();
    *json = live_answer({});
    live_.reset();
    return true;
}

} // namespace tester
