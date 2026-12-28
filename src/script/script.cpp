// ORION App Tester - Test files: what a test sets up, does and expects.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "script/script.hpp"

#include "anyps5/app_session.hpp"
#include "base/text.hpp"

#include <algorithm>
#include <numeric>
#include <optional>

namespace tester
{
namespace
{

constexpr std::int64_t kUsualWait = 10 * 1000;
constexpr std::int64_t kStartWait = 120 * 1000; // the first start on a PC compiles shaders
constexpr std::int64_t kReturnWait = 60 * 1000;
constexpr std::int64_t kPressMs = 80;
constexpr int kDeepestInclude = 8;

constexpr const char *kVerbs[] = {
    "test",    "include", "loader", "network", "firmware", "set",   "copy",  "write", "remove",
    "drive",   "unplug",  "game",   "send",    "start",    "wait",  "press", "hold",  "stick",
    "picture", "close",   "expect", "rest",    "listen",   "serve", "size",  "alone", "define"};
constexpr const char *kThings[] = {"file",   "helper", "message", "game",   "app",
                                   "closed", "log",    "speed",   "request"};

std::size_t distance(std::string_view a, std::string_view b)
{
    std::vector<std::size_t> row(b.size() + 1);
    std::iota(row.begin(), row.end(), std::size_t{0});
    for (std::size_t i = 1; i <= a.size(); ++i)
    {
        std::size_t diagonal = row[0];
        row[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j)
        {
            const std::size_t above = row[j];
            row[j] =
                std::min({row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diagonal = above;
        }
    }
    return row[b.size()];
}

template <std::size_t Count>
std::string suggestion(std::string_view word, const char *const (&known)[Count])
{
    const char *best = nullptr;
    std::size_t least = 3; // further off than two letters is another word
    for (const char *each : known)
        if (const std::size_t off = distance(word, each); off < least)
        {
            least = off;
            best = each;
        }
    return best != nullptr ? std::string("; did you mean \"") + best + "\"?" : std::string();
}

// Takes the first word off a line.
std::string take_word(std::string_view *rest)
{
    *rest = trim(*rest);
    const std::size_t end = rest->find_first_of(" \t");
    const std::string word(rest->substr(0, end));
    *rest = end == std::string_view::npos ? std::string_view() : trim(rest->substr(end));
    return word;
}

// Takes "<word> <time>" off the end of a line, when it is there.
bool take_time(std::string_view *rest, std::string_view word, std::int64_t *milliseconds)
{
    const std::string marked = " " + std::string(word) + " ";
    const std::string padded = " " + std::string(*rest);
    const std::size_t at = padded.rfind(marked);
    std::int64_t time = 0;
    if (at == std::string::npos || !parse_duration(padded.substr(at + marked.size()), &time))
        return false;
    *milliseconds = time;
    *rest = trim(rest->substr(0, at == 0 ? 0 : at - 1));
    return true;
}

// Takes a size off the end of a line: its last word, or its last two ("1.5 GB").
bool take_size(std::string_view *rest, std::uint64_t *bytes)
{
    std::size_t at = rest->size();
    for (int words = 0; words < 2 && at > 0; ++words)
    {
        at = rest->find_last_of(" \t", at - 1);
        if (at == std::string_view::npos)
            return false;
        if (parse_size(trim(rest->substr(at)), bytes))
        {
            *rest = trim(rest->substr(0, at));
            return true;
        }
    }
    return false;
}

// Splits "<left> <word> <right>" at the word.
bool split_at(std::string_view text, std::string_view word, std::string *left, std::string *right)
{
    const std::string marked = " " + std::string(word) + " ";
    const std::size_t at = text.find(marked);
    if (at == std::string_view::npos)
        return false;
    *left = trim(text.substr(0, at));
    *right = trim(text.substr(at + marked.size()));
    return true;
}

bool title_id(std::string_view text)
{
    return text.size() == 9 &&
           std::all_of(text.begin(), text.end(),
                       [](char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); });
}

struct Line
{
    std::string text;
    fs::path file;
    int number = 0;
};

class Parser
{
  public:
    Parser(const Defines &defines, std::vector<Test> *tests, std::vector<std::string> *errors,
           std::set<std::string> *used)
        : defines_(defines), tests_(tests), errors_(errors), used_(used)
    {
    }

    bool parse(const std::string &text, const fs::path &file)
    {
        const std::size_t before = errors_->size();
        collect(text, file, 0);
        const std::size_t first = tests_->size();
        for (at_ = 0; at_ < lines_.size();)
        {
            const Line line = lines_[at_++];
            read(line);
        }
        if (tests_->size() == first && errors_->size() == before)
            errors_->push_back(text_of(file) +
                               ": there is no test in it (a line that begins with \"test\")");
        for (std::size_t i = first; i < tests_->size(); ++i)
        {
            const Test &test = (*tests_)[i];
            if (std::none_of(test.steps.begin(), test.steps.end(), [](const Step &step)
                             { return step.act == Act::start || step.act == Act::send; }))
                errors_->push_back(
                    format("%s:%d: the test \"%s\" runs nothing: it needs a line \"start\"",
                           text_of(test.file).c_str(), test.line, test.name.c_str()));
        }
        return errors_->size() == before;
    }

  private:
    void wrong(const Line &line, const std::string &what)
    {
        errors_->push_back(format("%s:%d: ", text_of(line.file).c_str(), line.number) + what);
    }

    // The lines of a file and of those it includes, with ${names} filled in.
    void collect(const std::string &text, const fs::path &file, int depth)
    {
        int number = 0;
        for (const std::string &raw : lines_of(text))
        {
            Line line{raw, file, ++number};
            if (!fill_in(&line))
                continue;
            std::string_view rest = line.text;
            const bool continues = raw.empty() || raw[0] == ' ' || raw[0] == '\t';
            const std::string verb = continues ? std::string() : take_word(&rest);
            if (verb == "include")
                include(line, rest, depth);
            else if (verb == "define")
                define(line, rest);
            else
                lines_.push_back(line);
        }
    }

    void include(const Line &line, std::string_view name, int depth)
    {
        std::string text;
        std::string error;
        const fs::path file = line.file.parent_path() / path_of(name);
        if (depth == kDeepestInclude)
            wrong(line, "files include each other in a circle");
        else if (!read_file(file, &text, &error))
            wrong(line, error);
        else
            collect(text, file, depth + 1);
    }

    // What a name stands for in the lines that follow, unless the command line says it.
    void define(const Line &line, std::string_view rest)
    {
        const std::string name = take_word(&rest);
        if (name.empty() || name.find_first_of("={}") != std::string::npos)
            wrong(line, "write \"define <name> <value>\"");
        else if (name == "app" || name == "version" || name == "address")
            wrong(line, "what ${" + name + "} stands for is not for a test to say");
        else
            own_[name] = rest;
    }

    const std::string *value_of(const std::string &name)
    {
        if (const auto value = defines_.find(name); value != defines_.end())
        {
            if (used_ != nullptr)
                used_->insert(name);
            return &value->second;
        }
        const auto value = own_.find(name);
        return value != own_.end() ? &value->second : nullptr;
    }

    bool fill_in(Line *line)
    {
        for (std::size_t at = line->text.find("${"); at != std::string::npos;
             at = line->text.find("${", at))
        {
            const std::size_t end = line->text.find('}', at);
            const std::string name =
                line->text.substr(at + 2, end == std::string::npos ? end : end - at - 2);
            const std::string *value = value_of(name);
            if (end == std::string::npos || value == nullptr)
            {
                wrong(*line, "there is no value for ${" + name + "}; give one with --define " +
                                 name + "=...");
                return false;
            }
            line->text.replace(at, end - at + 1, *value);
            at += value->size();
        }
        return true;
    }

    void read(const Line &line)
    {
        const std::string_view whole = trim(line.text);
        if (whole.empty() || whole[0] == '#')
            return;
        if (line.text[0] == ' ' || line.text[0] == '\t')
        {
            wrong(line,
                  "an indented line continues a \"write\" or \"serve\" above it, and there is "
                  "none");
            return;
        }
        std::string_view rest = whole;
        const std::string verb = take_word(&rest);
        if (verb == "test")
        {
            if (rest.empty())
                wrong(line, "a test needs a name: test <name>");
            Test test = shared_;
            test.name = rest;
            test.file = line.file;
            test.line = line.number;
            tests_->push_back(std::move(test));
            in_test_ = true;
            started_ = false;
            return;
        }
        // Lines above the first test are for every test in the file.
        Test &test = in_test_ ? tests_->back() : shared_;
        if (setting(line, verb, rest, &test))
            return;
        Step step;
        step.line = line.number;
        step.source = whole;
        std::string error = read_step(verb, rest, &step, line);
        if (error.empty() && step.act == Act::send && !test.loader)
            error = "there is no loader to send it to: this test says \"loader off\"";
        if (!error.empty())
        {
            wrong(line, error);
            return;
        }
        started_ = started_ || step.act == Act::start || step.act == Act::send;
        test.steps.push_back(std::move(step));
    }

    bool setting(const Line &line, const std::string &verb, std::string_view rest, Test *test)
    {
        if (verb != "loader" && verb != "network" && verb != "firmware" && verb != "set" &&
            verb != "alone")
            return false;
        if (started_)
        {
            wrong(line, "\"" + verb +
                            "\" says what the console is like and belongs before the first "
                            "\"start\" or \"send\"");
            return true;
        }
        if (verb == "loader")
        {
            if (rest != "on" && rest != "off")
                wrong(line, "write \"loader on\" or \"loader off\"");
            test->loader = rest == "on";
        }
        else if (verb == "network")
        {
            if (rest != "open" && rest != "closed")
                wrong(line, "write \"network open\" or \"network closed\"");
            test->open_network = rest == "open";
        }
        else if (verb == "alone")
        {
            if (!rest.empty())
                wrong(line, "write \"alone\" with nothing behind it");
            test->alone = true;
        }
        else if (verb == "firmware")
        {
            // 9.60 is 0x09600000: each two digits as they are read.
            const std::vector<std::string> parts = split(rest, '.');
            std::int64_t major = 0;
            std::int64_t minor = 0;
            if (parts.size() != 2 || parts[1].size() != 2 || parts[0].empty() ||
                parts[0].size() > 2 || !parse_number("0x" + parts[0], &major) ||
                !parse_number("0x" + parts[1], &minor))
                wrong(line,
                      "write a firmware as the console shows it, for example \"firmware 9.60\"");
            test->firmware = static_cast<std::uint32_t>((major << 24) | (minor << 16));
        }
        else
        {
            const std::string name = take_word(&rest);
            if (name.empty() || name.find('=') != std::string::npos)
                wrong(line, "write \"set <VARIABLE> <value>\"");
            test->variables.emplace_back(name, rest);
        }
        return true;
    }

    static bool console_path(std::string_view text, std::string *path)
    {
        if (text.empty() || text[0] != '/')
            return false;
        for (const std::string &name : split(text, '/'))
            if (name == "..")
                return false;
        *path = text;
        return true;
    }

    // Everything here answers with what is wrong, or with nothing.
    std::string read_step(const std::string &verb, std::string_view rest, Step *step,
                          const Line &line)
    {
        constexpr const char *kPath = "a path on the console begins with \"/\", for example "
                                      "/data/file.txt, and has no \"..\" in it";
        const fs::path beside = line.file.parent_path();
        if (verb == "copy")
        {
            step->act = Act::copy;
            const std::size_t at = rest.rfind(" to /");
            if (at == std::string_view::npos)
                return "write \"copy <file or folder on this PC> to <path on the console>\"";
            step->pc = beside / path_of(trim(rest.substr(0, at)));
            return console_path(trim(rest.substr(at + 4)), &step->path) ? "" : kPath;
        }
        if (verb == "write")
        {
            step->act = Act::write;
            // With the text in the lines below, this line is the path and may have spaces.
            const std::string below = indented();
            const std::string path = below.empty() ? take_word(&rest) : std::string(rest);
            step->text = below.empty() && !rest.empty() ? std::string(rest) + "\n" : below;
            return console_path(path, &step->path) ? "" : kPath;
        }
        if (verb == "size")
        {
            step->act = Act::size;
            if (!take_size(&rest, &step->size))
                return "write \"size <path> <size>\", for example \"size /data/film.mkv 1.5GB\"";
            return console_path(rest, &step->path) ? "" : kPath;
        }
        if (verb == "remove" || verb == "unplug")
        {
            step->act = verb == "remove" ? Act::remove : Act::unplug;
            return console_path(rest, &step->path) && step->path.size() > 1 ? "" : kPath;
        }
        if (verb == "drive")
        {
            step->act = Act::drive;
            const std::string path = take_word(&rest);
            std::string size(rest);
            std::string available;
            if (!split_at(rest, "free", &size, &available))
                available = size;
            if (!console_path(path, &step->path) || !parse_size(size, &step->size) ||
                !parse_size(available, &step->available) || step->available > step->size)
                return "write \"drive <path> <size> [free <size>]\", for example \"drive /mnt/usb0 "
                       "64GB free 20GB\"";
            return "";
        }
        if (verb == "game")
        {
            step->act = Act::game;
            step->path = take_word(&rest);
            step->text = rest;
            return title_id(step->path) && !rest.empty() ? ""
                                                         : "write \"game <title ID> <name>\", for "
                                                           "example \"game PPSA90001 Blue Harbor\"";
        }
        if (verb == "send")
        {
            step->act = Act::send;
            if (rest.empty())
                return "write \"send <helper program>\": a path on the console, or a file beside "
                       "this test";
            if (!console_path(rest, &step->path))
                step->pc = beside / path_of(rest);
            return "";
        }
        if (verb == "listen")
        {
            step->act = Act::listen;
            std::int64_t port = 0;
            const bool good = parse_number(rest, &port) && port >= 1 && port <= 65535;
            step->number = static_cast<double>(port);
            return good ? "" : "write \"listen <port>\", for example \"listen 2121\"";
        }
        if (verb == "serve")
            return read_serve(rest, step, beside);
        if (verb == "start")
        {
            step->act = Act::start;
            step->within = kStartWait;
            take_time(&rest, "within", &step->within);
            return rest.empty() ? "" : "\"start\" takes nothing but \"within <time>\"";
        }
        if (verb == "wait" || verb == "rest")
        {
            step->act = verb == "wait" ? Act::wait : Act::rest;
            return parse_duration(rest, &step->time)
                       ? ""
                       : "write \"" + verb + " <time>\", for example \"" + verb +
                             (verb == "wait" ? " 2s\"" : " 8h\"");
        }
        if (verb == "press")
            return read_press(rest, step);
        if (verb == "hold")
        {
            step->act = Act::press;
            Hold hold;
            if (const std::string error = read_buttons(take_word(&rest), &hold); !error.empty())
                return error;
            step->holds = {hold};
            return hold_time(rest, step) ? "" : "write \"hold <button> <time>\", at most 5s";
        }
        if (verb == "stick")
            return read_stick(rest, step);
        if (verb == "picture")
        {
            step->act = Act::picture;
            step->number = 5.0;
            std::string name(rest);
            std::string like;
            if (split_at(rest, "like", &name, &like))
            {
                std::string percent;
                if (std::string file; split_at(like, "within", &file, &percent))
                {
                    std::int64_t number = 0;
                    if (!percent.ends_with('%') ||
                        !parse_number(percent.substr(0, percent.size() - 1), &number) ||
                        number < 0 || number > 100)
                        return "write \"picture <name> like <file> within <number>%\"";
                    step->number = static_cast<double>(number);
                    like = file;
                }
                step->pc = beside / path_of(like);
            }
            step->text = name;
            return name.empty() ? "a picture needs a name: picture <name>" : "";
        }
        if (verb == "close")
        {
            step->act = rest == "game" ? Act::close_game : Act::close_app;
            return rest == "game" || rest == "app" ? "" : "write \"close game\" or \"close app\"";
        }
        if (verb == "expect")
            return read_expect(rest, step);
        return "there is no step \"" + verb + "\"" + suggestion(verb, kVerbs);
    }

    // "8080 /games", for both the server and what is expected of it.
    static bool web_address(std::string_view *rest, Step *step)
    {
        std::int64_t port = 0;
        const bool good = parse_number(take_word(rest), &port) && port >= 1 && port <= 65535;
        step->number = static_cast<double>(port);
        step->path = take_word(rest);
        return good && step->path.starts_with('/');
    }

    std::string read_serve(std::string_view rest, Step *step, const fs::path &beside)
    {
        constexpr const char *kForm =
            "write \"serve <port> <address> <text>\", for example \"serve 8080 /version 1.2\"; in "
            "place of the text \"from <file>\" or \"error <code>\", and before it \"after <time>\" "
            "when the app has to wait";
        step->act = Act::serve;
        if (!web_address(&rest, step))
            return kForm;
        if (rest.starts_with("after "))
        {
            take_word(&rest);
            if (!parse_duration(take_word(&rest), &step->time))
                return kForm;
        }
        if (rest.starts_with("from "))
        {
            step->pc = beside / path_of(trim(rest.substr(5)));
            return "";
        }
        if (rest.starts_with("error "))
        {
            take_word(&rest);
            std::int64_t code = 0;
            if (!parse_number(take_word(&rest), &code) || code < 400 || code > 599)
                return "an error of a web server is a number from 400 to 599";
            step->status = static_cast<int>(code);
        }
        const std::string below = indented();
        step->text = below.empty() ? std::string(rest) : below;
        return below.empty() || rest.empty() ? "" : kForm;
    }

    static bool hold_time(std::string_view text, Step *step)
    {
        return parse_duration(text, &step->time) && step->time >= 1 &&
               step->time <= 5000; // as long as AnyPS5 holds one
    }

    // "cross", or several at once: "l1+r1".
    static std::string read_buttons(std::string_view text, Hold *hold)
    {
        for (const std::string &name : split(text, '+'))
        {
            const unsigned mask = button_mask(trim(name));
            if (mask == 0)
                return "there is no button \"" + std::string(trim(name)) + "\"; there are " +
                       button_names();
            hold->buttons |= mask;
        }
        return "";
    }

    static std::string read_stick(std::string_view rest, Step *step)
    {
        constexpr const char *kForm =
            "write \"stick <left or right> <direction> <time>\", for example \"stick left up "
            "500ms\"; the directions are "
            "up, down, left, right, and two of them together, as in up-left";
        step->act = Act::press;
        const std::string side = take_word(&rest);
        const std::string direction = take_word(&rest);
        if ((side != "left" && side != "right") || !hold_time(rest, step))
            return kForm;
        Hold hold;
        int &x = hold.sticks[side == "left" ? 0 : 2];
        int &y = hold.sticks[side == "left" ? 1 : 3];
        for (const std::string &part : split(direction, '-'))
        {
            int &axis = part == "left" || part == "right" ? x : y;
            if ((part != "up" && part != "down" && part != "left" && part != "right") ||
                axis != kCentred)
                return kForm;
            axis = part == "up" || part == "left" ? 0 : 255;
        }
        step->holds = {hold};
        return "";
    }

    static std::string read_press(std::string_view rest, Step *step)
    {
        step->act = Act::press;
        step->time = kPressMs;
        std::int64_t times = 1;
        const std::vector<std::string> parts = split(rest, ' ');
        if (parts.size() >= 3 && (parts.back() == "times" || parts.back() == "time"))
        {
            if (!parse_number(parts[parts.size() - 2], &times) || times < 1 || times > 500)
                return "write \"press <button> <number> times\", from 1 to 500";
            rest = trim(rest.substr(0, rest.rfind(parts[parts.size() - 2])));
        }
        std::vector<Hold> once;
        for (const std::string &buttons : split(rest, ','))
            if (const std::string error = read_buttons(buttons, &once.emplace_back());
                !error.empty())
                return error;
        for (std::int64_t i = 0; i < times; ++i)
            step->holds.insert(step->holds.end(), once.begin(), once.end());
        return "";
    }

    static std::string read_expect(std::string_view rest, Step *step)
    {
        step->act = Act::expect;
        const std::string_view all = rest;
        std::string word = take_word(&rest);
        if (word == "no")
        {
            step->no = true;
            word = take_word(&rest);
        }
        step->within = kUsualWait;
        const bool timed = take_time(&rest, "within", &step->within);
        const bool lasting = take_time(&rest, "for", &step->time);
        if (word == "file")
        {
            step->thing = Thing::file;
            if (lasting)
                return "\"for\" is not for files; \"within\" is";
            return read_file_match(rest, step);
        }
        if (step->no && timed)
            return "\"expect no " + word +
                   "\" says that it has not happened; to watch for a while, write \"for <time>\"";
        if (word == "helper")
        {
            step->thing = Thing::helper;
            step->text = take_word(&rest);
            if (rest.starts_with("ends"))
            {
                step->thing = Thing::helper_ends;
                step->number = 0.0;
                std::string_view tail = trim(rest.substr(4));
                std::int64_t code = 0;
                if (!tail.empty() &&
                    !(tail.starts_with("with code ") && parse_number(tail.substr(10), &code)))
                    return "write \"expect helper <name> ends\" or \"... ends with code <number>\"";
                step->number = static_cast<double>(code);
                rest = {};
            }
            return !step->text.empty() && rest.empty()
                       ? ""
                       : "write \"expect helper <file name>\", with \"ends\" to wait for its end";
        }
        if (word == "message" || word == "log")
        {
            step->thing = word == "log" ? Thing::log : Thing::message;
            step->text = rest;
            return !rest.empty() || (step->no && word == "message")
                       ? ""
                       : "write \"expect " + word + " <part of its text>\"";
        }
        if (word == "request")
        {
            step->thing = Thing::request;
            const bool good = web_address(&rest, step);
            step->once = rest == "once" && !step->no;
            return good && (rest.empty() || step->once)
                       ? ""
                       : "write \"expect request <port> <address>\", with \"once\" when it may not "
                         "be asked for again";
        }
        if (word == "game")
        {
            step->thing = Thing::game;
            step->text = take_word(&rest);
            if (rest.starts_with("with "))
            {
                step->with = trim(rest.substr(5));
                rest = {};
            }
            return rest.empty() && (step->text.empty() || title_id(step->text))
                       ? ""
                       : "write \"expect game <title ID> [with <argument>]\"";
        }
        if (word == "app" || word == "closed")
        {
            step->thing = word == "app" ? Thing::app : Thing::closed;
            if (!timed)
                step->within = kReturnWait;
            if (step->no)
                return "write \"expect closed\" when the app should have closed itself";
            return rest.empty() ? ""
                                : "\"expect " + word + "\" takes nothing but \"within <time>\"";
        }
        if (word == "speed")
        {
            step->thing = Thing::speed;
            step->time = lasting ? step->time : 5000;
            std::int64_t number = 0;
            if (step->no || !parse_number(rest, &number) || number < 1 || number > 1000)
                return "write \"expect speed <frames per second> [for <time>]\"";
            step->number = static_cast<double>(number);
            return "";
        }
        return "a test cannot expect \"" + std::string(all) + "\"" + suggestion(word, kThings);
    }

    static std::string read_file_match(std::string_view rest, Step *step)
    {
        constexpr const char *kForms =
            "write \"expect file <path>\", \"... contains <text>\", \"... is <text>\", "
            "\"... has fewer than <number> lines\" or \"... is smaller than <size>\" (or larger)";
        std::string path(rest);
        std::string value;
        if (split_at(rest, "is smaller than", &path, &value) ||
            split_at(rest, "is larger than", &path, &value))
        {
            step->match = contains(rest, " is smaller than ") ? Match::smaller : Match::larger;
            if (!parse_size(value, &step->size))
                return kForms;
        }
        else if (split_at(rest, "has fewer than", &path, &value))
        {
            step->match = Match::fewer_lines;
            std::int64_t lines = 0;
            if (!value.ends_with(" lines") ||
                !parse_number(value.substr(0, value.size() - 6), &lines))
                return kForms;
            step->number = static_cast<double>(lines);
        }
        else if (split_at(rest, "contains", &path, &value) || split_at(rest, "is", &path, &value))
        {
            step->match = split_at(rest, "contains", &path, &value) ? Match::contains : Match::is;
            if (step->match == Match::is)
                split_at(rest, "is", &path, &value);
            step->text = value;
        }
        return console_path(path, &step->path) ? "" : kForms;
    }

    // The indented lines below a "write" or "serve", without the indentation they share.
    std::string indented()
    {
        std::vector<std::string> lines;
        std::size_t shared = std::string::npos;
        while (at_ < lines_.size() && (lines_[at_].text.empty() || lines_[at_].text[0] == ' ' ||
                                       lines_[at_].text[0] == '\t'))
        {
            const std::string &text = lines_[at_++].text;
            const std::size_t start = text.find_first_not_of(" \t");
            if (start != std::string::npos)
                shared = std::min(shared, start);
            lines.push_back(start == std::string::npos ? std::string() : text);
        }
        while (!lines.empty() && lines.back().empty())
            lines.pop_back(); // the empty lines before the next step
        std::string out;
        for (const std::string &line : lines)
            out += (line.empty() ? line : line.substr(shared)) + "\n";
        return out;
    }

    const Defines &defines_;
    Defines own_; // the file's
    std::vector<Test> *tests_;
    std::vector<std::string> *errors_;
    std::set<std::string> *used_;
    std::vector<Line> lines_;
    std::size_t at_ = 0;
    Test shared_;
    bool in_test_ = false;
    bool started_ = false;
};

} // namespace

bool parse_tests(const std::string &text, const fs::path &file, const Defines &defines,
                 std::vector<Test> *tests, std::vector<std::string> *errors,
                 std::set<std::string> *used)
{
    return Parser(defines, tests, errors, used).parse(text, file);
}

bool read_tests(const fs::path &file, const Defines &defines, std::vector<Test> *tests,
                std::vector<std::string> *errors, std::set<std::string> *used)
{
    std::string text;
    std::string error;
    if (read_file(file, &text, &error))
        return parse_tests(text, file, defines, tests, errors, used);
    errors->push_back(error);
    return false;
}

} // namespace tester
