// ORION App Tester - Runs a test: its own console, its steps, and what came of it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "script/runner.hpp"

#include "anyps5/app_session.hpp"
#include "base/json.hpp"
#include "base/picture.hpp"
#include "base/text.hpp"
#include "console/console.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <iostream>
#include <thread>

namespace tester
{
namespace
{

constexpr std::int64_t kLookEveryMs = 50;
constexpr std::int64_t kNothingMore = 6000; // with nothing in front for so long, nothing will come
constexpr std::size_t kLastLines = 40;
constexpr std::uint64_t kLargestKept = 4 << 20; // bytes of a file that is kept after a failure
constexpr std::uint64_t kMostKept = 64 << 20;   // and of all of them

void sleep_ms(std::int64_t milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

fs::path on_this_pc(const fs::path &root, const std::string &console_path)
{
    return root / path_of(std::string_view(console_path).substr(1));
}

std::string first_line(const std::string &text)
{
    const std::vector<std::string> lines = lines_of(text);
    const std::string line = lines.empty() ? std::string() : lines.front();
    return line.size() > 200 ? line.substr(0, 200) + "..." : line;
}

// Windows 11 still calls itself 10.0; its build tells which one it is.
std::string plain_name(const std::string &system)
{
    constexpr std::string_view kStart = "Windows 10.0 build ";
    std::int64_t build = 0;
    if (!system.starts_with(kStart) ||
        !parse_number(std::string_view(system).substr(kStart.size()), &build))
        return system;
    return format("Windows %d (build %d)", build >= 22000 ? 11 : 10, static_cast<int>(build));
}

// A tile for a game that does not exist: a colour of its own, with bands across.
bool make_icon(const std::string &id, const fs::path &to, std::string *error)
{
    unsigned hash = 2166136261u;
    for (const char c : id)
        hash = (hash ^ static_cast<unsigned char>(c)) * 16777619u;
    // Mixed once more: IDs that follow each other get colours that do not.
    hash = (hash ^ (hash >> 15)) * 0x85EBCA6Bu;
    hash = (hash ^ (hash >> 13)) * 0xC2B2AE35u;
    hash ^= hash >> 16;
    // Once around the colours in 1536 steps; green and blue follow red by a third each.
    const auto strength = [&](unsigned shift)
    {
        const unsigned at = (hash + shift) % 1536;
        return at < 256 || at >= 1280 ? 255u : at < 512 ? 511u - at : at < 1024 ? 0u : at - 1024u;
    };
    const unsigned colour[] = {strength(0), strength(1024), strength(512)};
    Picture icon;
    icon.width = 512;
    icon.height = 512;
    icon.rgba.resize(std::size_t{512} * 512 * 4);
    for (int y = 0; y < 512; ++y)
        for (int x = 0; x < 512; ++x)
        {
            const bool band = ((x + y) / 96) % 4 == 1;
            for (int channel = 0; channel < 4; ++channel)
            {
                const unsigned value = channel == 3
                                           ? 255u
                                           : 36u + colour[channel] * 2 / 5 +
                                                 static_cast<unsigned>(y) / 10 + (band ? 44u : 0u);
                icon.rgba[(static_cast<std::size_t>(y) * 512 + static_cast<std::size_t>(x)) * 4 +
                          static_cast<std::size_t>(channel)] = static_cast<unsigned char>(value);
            }
        }
    return save_picture(to, icon, error);
}

bool make_game(const std::string &id, const std::string &name, const fs::path &root,
               std::string *error)
{
    const fs::path folder = root / "data" / "homebrew" / path_of(id);
    const std::string param = "{\n  \"titleId\": \"" + id + "\",\n  \"contentId\": \"UP0000-" + id +
                              "_00-0000000000000000\",\n  \"contentVersion\": \"01.000.000\",\n  "
                              "\"applicationCategoryType\": 0,\n"
                              "  \"localizedParameters\": {\n    \"defaultLanguage\": \"en-US\",\n "
                              "   \"en-US\": { \"titleName\": " +
                              json::quote(name) + " }\n  }\n}\n";
    std::error_code code;
    fs::create_directories(root / "user" / "app" / path_of(id), code);
    const fs::path shown = root / "user" / "appmeta" / path_of(id);
    return write_file(folder / "eboot.bin", "A stand-in game of ORION App Tester.\n", error) &&
           write_file(folder / "sce_sys" / "param.json", param, error) &&
           write_file(shown / "param.json", param, error) &&
           make_icon(id, folder / "sce_sys" / "icon0.png", error) &&
           copy_tree(folder / "sce_sys" / "icon0.png", shown / "icon0.png", nullptr, error);
}

// A console's FTP server gives a file the time it comes, not the one it had on the PC. An app
// that looks for the newest of several files then finds the one a test copied last.
void make_new(const fs::path &path)
{
    std::error_code code;
    const auto now = fs::file_time_type::clock::now();
    if (fs::is_directory(path, code))
        for (const fs::directory_entry &each : fs::recursive_directory_iterator(path, code))
            if (std::error_code ignored; each.is_regular_file(ignored))
                fs::last_write_time(each.path(), now, ignored);
    fs::last_write_time(path, now, code);
}

// What a step does to the console's files.
bool change_console(const Step &step, const fs::path &root, std::string *error)
{
    switch (step.act)
    {
    case Act::copy:
        if (!copy_tree(step.pc, on_this_pc(root, step.path), nullptr, error))
            return false;
        make_new(on_this_pc(root, step.path));
        return true;
    case Act::write:
        return write_file(on_this_pc(root, step.path), step.text, error);
    case Act::size:
        return size_file(on_this_pc(root, step.path), step.size, error);
    case Act::remove:
        return remove_tree(on_this_pc(root, step.path), error);
    case Act::unplug:
    {
        const fs::path drive = on_this_pc(root, step.path);
        fs::path aside = root;
        aside += "-unplugged";
        if (!empty_folder(drive, aside, error) || !remove_tree(drive, error))
            return false;
        std::error_code code;
        if (is_drive_slot(step.path))
            fs::create_directories(drive, code);
        return true;
    }
    case Act::drive:
    {
        std::error_code code;
        fs::create_directories(on_this_pc(root, step.path), code);
        if (code)
            *error = "cannot make " + step.path + ": " + explain(code);
        return !code;
    }
    case Act::game:
        return make_game(step.path, step.text, root, error);
    default:
        return true;
    }
}

class Run
{
  public:
    Run(const Test &test, const RunOptions &options, std::string folder, bool by_hand)
        : test_(test), options_(options), folder_name_(std::move(folder)),
          folders_(options.home.app(options.package.title_id), options.console),
          folder_(options.report / path_of(folder_name_)),
          session_(folders_, timeline_, folder_, {test.variables, by_hand, options.hardware})
    {
    }

    TestResult go(bool show_live)
    {
        timeline_.show_live(show_live);
        TestResult result;
        result.name = test_.name;
        result.file = text_of(test_.file);
        result.line = test_.line;
        result.folder = folder_name_;
        std::string error;
        bool good = prepare(&error);
        if (!good)
            result.why = "the test console could not be made: " + error;
        for (const Step &step : test_.steps)
        {
            StepResult done;
            done.text = step.source;
            done.line = step.line;
            if (good)
            {
                done = one(step);
                good = done.outcome == Outcome::passed;
                if (!good)
                {
                    result.why = format("line %d: %s: %s", step.line, step.source.c_str(),
                                        done.message.c_str());
                    timeline_.add(Kind::test, "Failed: " + done.message);
                    picture_of_failure();
                }
            }
            result.steps.push_back(std::move(done));
        }
        result.passed = good;
        result.took = timeline_.now();
        if (console_ != nullptr)
            console_->stop(); // helpers first: one of them could start the app again
        session_.close();
        result.events = timeline_.events();
        result.pictures = std::move(pictures_);
        if (!good)
        {
            result.last_output = session_.last_output(kLastLines);
            keep_files();
        }
        for (int start = 1; start <= session_.starts(); ++start)
            read_engine_report(start, &result);
        result.measured = session_.measured();
        result.judgement = judge(result.measured, hardware_);
        hide_this_pc(&result);
        write_file(folder_ / "timeline.txt", timeline_text(result.events));
        return result;
    }

    StepResult one(const Step &step)
    {
        StepResult done;
        done.text = step.source;
        done.line = step.line;
        done.at = timeline_.now();
        bool good = take(step, &done.message);
        if (std::string crash; !nothing_crashed(&crash)) // says more than what a step noticed
        {
            good = false;
            done.message = crash;
        }
        done.took = timeline_.now() - done.at;
        done.outcome = good ? Outcome::passed : Outcome::failed;
        return done;
    }

    void end()
    {
        if (console_ != nullptr)
            console_->stop();
        session_.close();
    }

    AppSession &session()
    {
        return session_;
    }
    const Timeline &timeline() const
    {
        return timeline_;
    }
    const std::vector<PictureResult> &pictures() const
    {
        return pictures_;
    }

    void hide(std::string *text) const
    {
        *text = hide_folder(*text, options_.home.root, "<ps5test>");
        *text = hide_folder(*text, user_folder(), "~");
    }

    bool by_hand(std::string *error)
    {
        timeline_.show_live(true);
        if (!prepare(error))
            return false;
        for (const Step &step : test_.steps)
        {
            if (step.act == Act::start)
                break;
            if (!take(step, error))
            {
                *error = format("line %d: %s: ", step.line, step.source.c_str()) + *error;
                return false;
            }
        }
        if (!session_.start(error))
            return false;
        // With nothing in front, a helper may still be about to open something.
        for (std::int64_t quiet_since = timeline_.now();
             timeline_.now() - quiet_since < kNothingMore;)
        {
            session_.drawing(); // notes the first picture
            if (const std::string game = console_->game_in_front(); !game.empty())
            {
                std::printf("          %s is in front. It is only a stand-in: press Enter here to "
                            "close it.\n",
                            game.c_str());
                std::fflush(stdout);
                std::string line;
                if (!std::getline(std::cin, line))
                    break;
                console_->close_game();
                quiet_since = timeline_.now();
            }
            else if (session_.running())
                quiet_since = timeline_.now();
            sleep_ms(kLookEveryMs);
        }
        console_->stop();
        session_.close();
        return true;
    }

    bool prepare(std::string *error)
    {
        // There from the beginning: it is how a later run knows this folder as one of ours.
        if (!write_file(folder_ / "timeline.txt", "", error) ||
            !fresh_console(options_.home, options_.package, folders_, options_.program, error))
            return false;
        ConsoleSettings settings;
        settings.root = folders_.console;
        settings.logs = folder_;
        settings.app = options_.package;
        settings.app.folder = folders_.package;
        settings.firmware = test_.firmware;
        settings.loader = test_.loader;
        settings.open_network = test_.open_network;
        settings.address = address_of(options_.console);
        settings.runner = options_.runner;
        if (options_.loader_port != 0)
            settings.loader_port = options_.loader_port;
        console_ = std::make_unique<Console>(settings, session_, timeline_);
        timeline_.restart();
        return console_->start(error);
    }

  private:
    bool nothing_crashed(std::string *error)
    {
        session_.running(); // notices an end
        const std::vector<Event> events = timeline_.events();
        for (; events_seen_ < events.size(); ++events_seen_)
            if (events[events_seen_].kind == Kind::crash)
            {
                *error = events[events_seen_].text;
                return false;
            }
        return true;
    }

    // Looks again and again until it is so, or until the time is over. A crash ends the wait:
    // what it broke will not come any more.
    bool until(std::int64_t milliseconds, const std::function<bool()> &so, std::string *error)
    {
        const std::int64_t end = timeline_.now() + milliseconds;
        while (true)
        {
            if (so())
                return true;
            if (std::string crash; !nothing_crashed(&crash))
            {
                *error = crash;
                return false;
            }
            if (timeline_.now() >= end)
                return false;
            sleep_ms(kLookEveryMs);
        }
    }

    bool take(const Step &step, std::string *message)
    {
        switch (step.act)
        {
        case Act::copy:
        case Act::write:
        case Act::size:
        case Act::remove:
        case Act::game:
            return change_console(step, folders_.console, message);
        case Act::drive:
            if (!change_console(step, folders_.console, message))
                return false;
            console_->add_drive({step.path, step.size, step.available});
            return true;
        case Act::unplug:
            console_->remove_drive(step.path);
            return change_console(step, folders_.console, message);
        case Act::send:
            return console_->send(
                step.pc.empty() ? on_this_pc(folders_.console, step.path) : step.pc, message);
        case Act::listen:
            return console_->answer_on(static_cast<int>(step.number), message);
        case Act::serve:
        {
            WebAnswer answer{step.path, step.status, step.text, step.time};
            return (step.pc.empty() || read_file(step.pc, &answer.body, message)) &&
                   console_->serve(static_cast<int>(step.number), std::move(answer), message);
        }
        case Act::start:
            if (!session_.start(message))
                return false;
            return comes_up(step.within, message);
        case Act::wait:
        {
            std::string crash;
            until(step.time, [] { return false; }, &crash);
            *message = crash;
            return crash.empty();
        }
        case Act::rest:
            timeline_.add(Kind::test, "Rest mode for " + show_duration(step.time));
            console_->rest(step.time);
            return true;
        case Act::press:
            return std::all_of(step.holds.begin(), step.holds.end(), [&](const Hold &hold)
                               { return session_.press(hold, step.time, message); });
        case Act::picture:
            return take_picture(step, message);
        case Act::close_game:
            *message = "no game is in front";
            return console_->close_game() && (message->clear(), true);
        case Act::close_app:
            *message = "the app is not running";
            if (!session_.running())
                return false;
            message->clear();
            session_.close();
            return true;
        case Act::expect:
            return expect(step, message);
        }
        return false;
    }

    bool comes_up(std::int64_t within, std::string *message)
    {
        const bool up =
            until(within, [&] { return session_.running() && session_.drawing(); }, message);
        if (up || !message->empty())
            return up;
        *message =
            !session_.running()
                ? (session_.starts() == 0 ? "the app was not started" : "the app is not running")
                : "the app has shown nothing within " + show_duration(within);
        return false;
    }

    bool take_picture(const Step &step, std::string *message)
    {
        const std::string name = file_name_for(step.text) + ".png";
        const fs::path file = folder_ / path_of(name);
        if (!session_.take_picture(file, message))
            return false;
        pictures_.push_back({step.text, folder_name_ + "/" + name, timeline_.now(), false});
        Picture picture;
        if (!load_picture(file, &picture, message))
            return false;
        if (is_blank(picture))
        {
            *message = "the picture is empty: one colour from edge to edge";
            return false;
        }
        if (step.pc.empty())
            return true;
        std::error_code code;
        if (options_.accept)
        {
            *message = "kept as the picture to compare with";
            return copy_tree(file, step.pc, nullptr, message);
        }
        if (!fs::exists(step.pc, code))
        {
            *message = "there is no " + text_of(step.pc) +
                       " to compare with yet; run once with --accept to keep this picture as the "
                       "right one";
            return false;
        }
        Picture wanted;
        if (!load_picture(step.pc, &wanted, message))
            return false;
        const double off = difference(picture, wanted) * 100.0;
        const bool like = off <= step.number;
        *message = format("%.1f %% of it differs from ", off) + text_of(step.pc.filename()) +
                   (like ? std::string() : format("; up to %.0f %% is allowed", step.number));
        return like;
    }

    void picture_of_failure()
    {
        std::string error;
        // An app that hangs has none to give: not long.
        if (session_.running() && session_.drawing() &&
            session_.take_picture(folder_ / "failed.png", &error, 3000))
            pictures_.push_back(
                {"When it failed", folder_name_ + "/failed.png", timeline_.now(), true});
    }

    // ---- What a test expects ----

    bool expect(const Step &step, std::string *message)
    {
        std::function<bool()> so;
        std::string otherwise; // said when it does not come
        switch (step.thing)
        {
        case Thing::file:
            return expect_file(step, message);
        case Thing::app:
            return comes_up(step.within, message);
        case Thing::speed:
            return expect_speed(step, message);
        case Thing::closed:
            so = [&] { return session_.starts() != 0 && !session_.running(); };
            otherwise = "the app is still running after " + show_duration(step.within);
            break;
        case Thing::helper:
        case Thing::helper_ends:
            so = [&] { return helper_is(step, &otherwise); };
            break;
        case Thing::message:
            so = [&]
            {
                const std::vector<Message> all = console_->messages();
                return std::any_of(all.begin(), all.end(), [&](const Message &each)
                                   { return contains(each.text, step.text); });
            };
            otherwise = "no such message was shown";
            if (const std::vector<Message> all = console_->messages(); !all.empty())
                otherwise += "; the last one was \"" + all.back().text + "\"";
            break;
        case Thing::game:
            so = [&] { return game_is(step, &otherwise); };
            break;
        case Thing::log:
            so = [&] { return contains(session_.all_output(), step.text); };
            otherwise = "the app has not printed that";
            break;
        case Thing::request:
            so = [&]
            {
                const int asked = console_->asked(static_cast<int>(step.number), step.path);
                otherwise = asked == 0 ? std::string("nobody has asked for it")
                                       : format("it was asked for %d times", asked);
                return step.once ? asked == 1 : asked > 0;
            };
            break;
        case Thing::none:
            return false;
        }
        if (!step.no)
        {
            const bool came = until(step.within, so, message);
            if (!came && message->empty())
                *message = otherwise;
            return came;
        }
        const bool came = until(step.time, so, message);
        if (came)
            *message = "it did happen";
        return !came && message->empty();
    }

    bool helper_is(const Step &step, std::string *otherwise) const
    {
        const std::vector<HelperState> all = console_->helpers();
        *otherwise =
            all.empty() ? "no helper was sent to the loader" : "the helpers sent so far were: ";
        const HelperState *last = nullptr;
        for (const HelperState &helper : all)
        {
            *otherwise += (&helper != all.data() ? ", " : "") + helper.name;
            if (helper.name == step.text)
                last = &helper;
        }
        if (last == nullptr || step.thing == Thing::helper)
            return last != nullptr;
        *otherwise =
            last->ended ? format("it ended with code %d", last->exit_code) : "it is still running";
        return last->ended && last->exit_code == static_cast<int>(step.number);
    }

    bool game_is(const Step &step, std::string *otherwise) const
    {
        const std::string game = console_->game_in_front();
        *otherwise = game.empty() ? "no game is in front" : game + " is in front";
        if (const std::vector<TitleStart> starts = console_->title_starts();
            game.empty() && !starts.empty() && !starts.back().accepted)
            *otherwise += "; the console refused to start " + starts.back().title;
        if (game.empty() || (!step.text.empty() && game != step.text))
            return false;
        if (step.with.empty())
            return true;
        const std::vector<TitleStart> starts = console_->title_starts();
        const std::vector<std::string> &given = starts.back().arguments;
        *otherwise = "it was started ";
        *otherwise += given.empty() ? "without arguments" : "with";
        for (const std::string &argument : given)
            *otherwise += " " + argument;
        return std::any_of(given.begin(), given.end(), [&](const std::string &argument)
                           { return contains(argument, step.with); });
    }

    bool expect_file(const Step &step, std::string *message)
    {
        const fs::path file = on_this_pc(folders_.console, step.path);
        std::string otherwise;
        const auto so = [&]
        {
            std::error_code code;
            if (!fs::exists(file, code))
            {
                otherwise = "it is not there";
                return false;
            }
            if (step.match == Match::there)
                return true;
            std::string text;
            if (!read_file(file, &text, &otherwise))
                return false;
            const std::size_t lines = lines_of(text).size();
            switch (step.match)
            {
            case Match::contains:
                otherwise = "it does not have that in it; it begins with: " + first_line(text);
                return contains(plain_blanks(text), plain_blanks(step.text));
            case Match::is:
                otherwise = "it is: " + first_line(text);
                return plain_blanks(trim(text)) == plain_blanks(trim(step.text));
            case Match::fewer_lines:
                otherwise = format("it has %zu lines", lines);
                return static_cast<double>(lines) < step.number;
            case Match::smaller:
                otherwise = "it has " + show_size(text.size());
                return text.size() < step.size;
            case Match::larger:
                otherwise = "it has " + show_size(text.size());
                return text.size() > step.size;
            case Match::there:
                break;
            }
            return true;
        };
        const bool came = until(step.within, [&] { return so() != step.no; }, message);
        if (!came && message->empty())
            *message = step.no
                           ? (step.match == Match::there ? "it is still there" : "it still is so")
                           : otherwise;
        return came;
    }

    bool expect_speed(const Step &step, std::string *message)
    {
        if (!comes_up(0, message))
            return false;
        until(step.time, [] { return false; }, message);
        if (!message->empty())
            return false;
        const double speed = session_.speed(step.time);
        *message = speed < 0.0 ? std::string("too few pictures were shown to tell")
                               : format("%.1f frames per second", speed);
        return speed >= step.number;
    }

    // ---- After the test ----

    // What a failed test left on its console: the next test starts with an empty one. Games,
    // the app's own files and everything large stay out.
    void keep_files() const
    {
        const fs::path &root = folders_.console;
        std::uint64_t kept = 0;
        std::error_code code;
        for (auto entry = fs::recursive_directory_iterator(root, code);
             !code && entry != fs::recursive_directory_iterator(); entry.increment(code))
        {
            const std::string name = text_of(entry->path().lexically_relative(root));
            if (is_link(entry->path()) || name == "app0" || name == "libs" ||
                name == "data/homebrew" || name == "user/app" || name == "user/appmeta")
            {
                entry.disable_recursion_pending();
                continue;
            }
            std::error_code none;
            const std::uint64_t size =
                entry->is_regular_file(none) ? entry->file_size(none) : kLargestKept;
            if (none || size >= kLargestKept || kept + size > kMostKept ||
                entry->path().parent_path() == root)
                continue;
            kept += size;
            copy_tree(entry->path(), folder_ / "console" / path_of(name), nullptr, nullptr);
        }
    }

    static std::string timeline_text(const std::vector<Event> &events)
    {
        std::string out;
        for (const Event &event : events)
            out += format("%9.3f  %-8s ", static_cast<double>(event.at) / 1000.0,
                          name_of(event.kind)) +
                   event.text + "\n";
        return out;
    }

    // A report is there to be passed on, and a path on this PC often has a person's name in it.
    // AnyPS5 prints such paths with every file the app does not find.
    void hide_this_pc(TestResult *result) const
    {
        std::vector<fs::path> files;
        std::error_code code;
        for (const fs::directory_entry &entry : fs::directory_iterator(folder_, code))
            if (entry.path().extension() == ".log" || entry.path().extension() == ".json")
                files.push_back(entry.path());
        for (const fs::path &file : files)
        {
            std::string text;
            if (!read_file(file, &text))
                continue;
            const std::string before = text;
            hide(&text);
            if (text != before)
                write_file(file, text);
        }
        hide(&result->why);
        hide(&result->last_output);
        for (StepResult &step : result->steps)
        {
            hide(&step.text);
            hide(&step.message);
        }
        for (Event &event : result->events)
            hide(&event.text);
    }

    void read_engine_report(int start, TestResult *result)
    {
        std::string text;
        json::Value report;
        if (!read_file(folder_ / format("app-%d-anyps5.json", start), &text) ||
            !json::parse(text, &report))
            return; // it was closed from outside
        const json::Value &functions = report["missing"]["functions"];
        for (std::size_t i = 0; i < functions.size(); ++i)
        {
            const json::Value &function = functions[i];
            const std::string name =
                function.string_or(function["name"].string_or(function["nid"].string_or("")));
            if (!name.empty() && std::find(result->missing.begin(), result->missing.end(), name) ==
                                     result->missing.end())
                result->missing.push_back(name);
        }
        const json::Value &system = report["system"];
        // It knows which of several graphics cards it took.
        if (const std::string card = system["gpu"]["name"].string_or("");
            !hardware_.pc.gpu_set && !card.empty() && card != hardware_.pc.gpu)
        {
            hardware_.pc.gpu = card;
            hardware_.pc.gpu_speed = graphics_speed(card);
        }
        result->pc.clear();
        for (const std::string &part :
             {plain_name(system["osVersion"].string_or("")), system["cpu"].string_or(""),
              system["gpu"]["name"].string_or("")})
            if (!part.empty())
                result->pc += (result->pc.empty() ? "" : ", ") + part;
    }

    const Test &test_;
    const RunOptions &options_;
    std::string folder_name_;
    AppFolders folders_;
    fs::path folder_;
    Timeline timeline_;
    AppSession session_;
    std::unique_ptr<Console> console_;
    std::vector<PictureResult> pictures_;
    std::size_t events_seen_ = 0;
    Hardware hardware_ = options_.hardware;
};

} // namespace

TestResult run_test(const Test &test, const RunOptions &options, const std::string &folder,
                    bool show_live)
{
    return Run(test, options, folder, false).go(show_live);
}

bool open_app(const Test &setup, const RunOptions &options, const std::string &folder,
              std::string *error)
{
    return Run(setup, options, folder, true).by_hand(error);
}

class LiveTest::State
{
  public:
    State(Test setup, RunOptions options, std::string folder)
        : setup_(std::move(setup)), options_(std::move(options)),
          run(setup_, options_, std::move(folder), false)
    {
    }

  private:
    Test setup_; // the run looks at these two
    RunOptions options_;

  public:
    Run run;
    std::size_t told = 0; // events
};

LiveTest::LiveTest(Test setup, RunOptions options, std::string folder)
    : state_(std::make_unique<State>(std::move(setup), std::move(options), std::move(folder)))
{
}

LiveTest::~LiveTest() = default;

bool LiveTest::begin(std::string *error)
{
    return state_->run.prepare(error);
}

StepResult LiveTest::take(const Step &step)
{
    StepResult done = state_->run.one(step);
    state_->run.hide(&done.text);
    state_->run.hide(&done.message);
    return done;
}

std::vector<Event> LiveTest::new_events()
{
    state_->run.session().running(); // notes an end
    std::vector<Event> all = state_->run.timeline().events();
    all.erase(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(state_->told));
    state_->told += all.size();
    for (Event &event : all)
        state_->run.hide(&event.text);
    return all;
}

std::string LiveTest::last_output(std::size_t lines) const
{
    std::string text = state_->run.session().last_output(lines);
    state_->run.hide(&text);
    return text;
}

Measured LiveTest::measured()
{
    return state_->run.session().measured();
}

bool LiveTest::app_runs()
{
    return state_->run.session().running();
}

const std::vector<PictureResult> &LiveTest::pictures() const
{
    return state_->run.pictures();
}

void LiveTest::end()
{
    state_->run.end();
}

} // namespace tester
