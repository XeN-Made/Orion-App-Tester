// ORION App Tester - The tester for AI agents: a server for the Model Context Protocol (MCP).
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// JSON-RPC 2.0, a message a line, on standard input and output. Nothing else may be printed
// there. Only tools are offered: every agent program has those.

#include "service/mcp.hpp"

#include "base/picture.hpp"
#include "base/text.hpp"
#include "service/texts.hpp"

#include <algorithm>
#include <istream>
#include <ostream>

namespace tester
{
namespace
{

constexpr const char *kNewestProtocol = "2025-06-18";
constexpr const char *kProtocols[] = {"2024-11-05", "2025-03-26", kNewestProtocol};

constexpr const char *kInstructions =
    "ORION App Tester runs a PS5 homebrew app on this PC, on a stand-in for a console, presses its "
    "buttons and says what passed and what failed. Begin with `status`. To test an app: "
    "`run_tests` with its folder (with no tests it runs three quick ones). To write tests, read "
    "`test_language` first, try the steps out with `app_start`, `app_do` and `app_look`, then "
    "keep them with `write_test`. A run and a live app cannot be open at the same time. A pass "
    "here is no proof for a console, and figures for a PS5 are estimates: say so when you report "
    "them.";

// Kept as one text; line ends are taken out before it is sent.
constexpr const char *kTools = R"json([
{"name": "status", "description": "What is there: whether AnyPS5 (which the tester needs) is installed, this PC next to a PS5, the apps the tester knows with their title IDs, the settings, and the newest reports. Begin here.", "inputSchema": {"type": "object", "properties": {}}, "annotations": {"readOnlyHint": true}},
{"name": "install_anyps5", "description": "Downloads AnyPS5 (about 136 MB, a separate GPL-2.0 program) from its release page on GitHub and installs it for the tester. Only needed when `status` says it is not ready. Ask the user before you call this.", "inputSchema": {"type": "object", "properties": {}}},
{"name": "test_language", "description": "The guide to test files: every step a test can do and everything it can expect. Read it before you write a test or use app_do.", "inputSchema": {"type": "object", "properties": {}}, "annotations": {"readOnlyHint": true}},
{"name": "check_app", "description": "Looks at an app's folder for what a console would not accept (signing, param.json, icons, imports), without running it.", "inputSchema": {"type": "object", "properties": {"app": {"type": "string", "description": "Title ID of an app the tester knows, or the whole path of its folder (with eboot.bin and sce_sys) or of a ZIP file with that folder in it"}}, "required": ["app"]}},
{"name": "safety_check", "description": "Reads every program in an app's folder, without running anything, for what could harm a console or crash it (kernel memory, raw drives, system folders, restarts, installs, hidden programs, web addresses). Use it before you run an app whose maker the user does not know: a run in this tester is not a sandbox. It finds what is there to be seen and is no proof. It also says which firmwares the files were made for.", "inputSchema": {"type": "object", "properties": {"app": {"type": "string", "description": "Title ID of an app the tester knows, or the whole path of its folder or ZIP file"}}, "required": ["app"]}},
{"name": "run_tests", "description": "Runs tests and gives the results: what failed, at which line and why, how fast the app was, and the files of the report. Without tests or text it runs the app's own tests, or three quick ones when it has none. The first run of an app takes longer because it is converted. When the run is not over after `wait` seconds you get how far it is; call run_status then.", "inputSchema": {"type": "object", "properties": {"app": {"type": "string", "description": "Title ID or the whole path of the app's folder or ZIP file"}, "tests": {"type": "array", "items": {"type": "string"}, "description": "Whole paths of test files or of folders with them"}, "text": {"type": "string", "description": "Tests as text, in place of files"}, "only": {"type": "string", "description": "Only tests with this in their name"}, "hardware": {"type": "string", "enum": ["pc", "ps5", "ps5-slim", "ps5-pro"], "description": "A console (the first PS5, the Slim or the Pro): slow the processor down to its speed and estimate how the app would do on one. pc: as fast as this PC is."}, "at_once": {"type": "integer", "minimum": 1, "maximum": 16, "description": "Tests at the same time; 1 when the hardware is a console"}, "accept_pictures": {"type": "boolean", "description": "Keep this run's pictures as the ones to compare with"}, "wait": {"type": "integer", "minimum": 0, "maximum": 600, "description": "Seconds to wait for the end; 45 if not given"}}, "required": ["app"]}},
{"name": "run_status", "description": "How the run is doing, or how it went.", "inputSchema": {"type": "object", "properties": {"wait": {"type": "integer", "minimum": 0, "maximum": 600, "description": "Seconds to wait for the end; 45 if not given"}}}},
{"name": "stop_run", "description": "Ends the run that is going on.", "inputSchema": {"type": "object", "properties": {}}},
{"name": "report_file", "description": "A file of a report: a picture as a picture, a log or timeline as text (its end, when it is long). The results name the files.", "inputSchema": {"type": "object", "properties": {"report": {"type": "string", "description": "The report's ID; the last run's if not given"}, "file": {"type": "string", "description": "Such as 01-Starts/library.png or 01-Starts/app-1.log. For a folder, its files are listed."}}, "required": ["file"]}, "annotations": {"readOnlyHint": true}},
{"name": "list_tests", "description": "The app's test files with what is in them and any mistakes.", "inputSchema": {"type": "object", "properties": {"app": {"type": "string"}}, "required": ["app"]}, "annotations": {"readOnlyHint": true}},
{"name": "write_test", "description": "Writes a test file into the app's tests, in place of one with the same name. A test with mistakes in it is not written; you are told each with its line.", "inputSchema": {"type": "object", "properties": {"app": {"type": "string"}, "name": {"type": "string", "description": "A plain name, such as library"}, "text": {"type": "string"}}, "required": ["app", "name", "text"]}},
{"name": "app_start", "description": "Opens the app on a console of its own and leaves it open, for app_do and app_look. Stop it with app_stop before you run tests.", "inputSchema": {"type": "object", "properties": {"app": {"type": "string"}, "setup": {"type": "string", "description": "Lines for the console before the app starts, as in a test: write, copy, game, drive, serve, firmware"}, "hardware": {"type": "string", "enum": ["pc", "ps5", "ps5-slim", "ps5-pro"]}}, "required": ["app"]}},
{"name": "app_do", "description": "Does steps in the open app, a line each, as in a test: press down, down, cross / wait 2s / expect game PPSA90001 within 20s / expect file /data/x.txt contains y. It stops at the first that fails. Gives what came of each, and what happened meanwhile. A picture of the screen comes with it unless look is false.", "inputSchema": {"type": "object", "properties": {"steps": {"type": "string"}, "look": {"type": "boolean"}}, "required": ["steps"]}},
{"name": "app_look", "description": "A picture of the open app's screen as it is now.", "inputSchema": {"type": "object", "properties": {}}, "annotations": {"readOnlyHint": true}},
{"name": "app_log", "description": "The last lines the open app has printed.", "inputSchema": {"type": "object", "properties": {"lines": {"type": "integer", "minimum": 1, "maximum": 1000}}}, "annotations": {"readOnlyHint": true}},
{"name": "app_stop", "description": "Closes the open app and its console.", "inputSchema": {"type": "object", "properties": {}}}
])json";

constexpr std::size_t kMostText = 20000; // of a log, for an agent
constexpr std::int64_t kUsualWait = 45;  // some agent programs give up after a minute

std::string text_part(const std::string &text)
{
    return json_object({{"type", "\"text\""}, {"text", json::quote(text)}});
}

std::string picture_part(const std::string &jpeg)
{
    return json_object({{"type", "\"image\""},
                        {"data", "\"" + base64(jpeg) + "\""},
                        {"mimeType", "\"image/jpeg\""}});
}

class Agents
{
  public:
    explicit Agents(Desk &desk) : desk_(desk)
    {
    }

    // The answer to one message, or nothing when it wants none.
    std::string answer(const std::string &line)
    {
        json::Value message;
        std::string error;
        if (!json::parse(line, &message, &error))
            return failure("null", -32700, "this is no JSON: " + error);
        const json::Value &given = message["id"];
        const std::string method = message["method"].string_or("");
        if (method.empty() || (!given.is_string() && !given.is_number()))
            return ""; // a notification, or an answer to something nobody asked
        const std::string id = given.is_string() ? json::quote(given.string_or(""))
                                                 : format("%.0f", given.number_or(0));
        const json::Value &with = message["params"];
        if (method == "initialize")
        {
            const std::string wanted = with["protocolVersion"].string_or("");
            const bool known = std::find(std::begin(kProtocols), std::end(kProtocols), wanted) !=
                               std::end(kProtocols);
            return success(
                id, json_object({{"protocolVersion", json::quote(known ? wanted : kNewestProtocol)},
                                 {"capabilities", "{\"tools\": {}}"},
                                 {"serverInfo", "{\"name\": \"ps5test\", \"title\": \"PS5 App "
                                                "Tester\", \"version\": \"" PS5TEST_VERSION "\"}"},
                                 {"instructions", json::quote(kInstructions)}}));
        }
        if (method == "ping")
            return success(id, "{}");
        if (method == "tools/list")
            return success(id, "{\"tools\": " + replace_all(kTools, "\n", " ") + "}");
        if (method != "tools/call")
            return failure(id, -32601, "there is no method " + method);
        std::vector<std::string> parts;
        const std::string name = with["name"].string_or("");
        bool known = true;
        const bool good = call(name, with["arguments"], &parts, &error, &known);
        if (!known)
            return failure(id, -32602, "there is no tool " + name);
        if (!good)
            parts.push_back(text_part(error));
        return success(
            id, json_object({{"content", json_array(parts)}, {"isError", json_bool(!good)}}));
    }

  private:
    static std::string success(const std::string &id, const std::string &result)
    {
        return json_object({{"jsonrpc", "\"2.0\""}, {"id", id}, {"result", result}});
    }

    static std::string failure(const std::string &id, int code, const std::string &text)
    {
        return json_object({{"jsonrpc", "\"2.0\""},
                            {"id", id},
                            {"error", json_object({{"code", std::to_string(code)},
                                                   {"message", json::quote(text)}})}});
    }

    bool call(const std::string &name, const json::Value &with, std::vector<std::string> *parts,
              std::string *error, bool *known)
    {
        const std::string app = with["app"].string_or("");
        std::string text;
        if (name == "status")
            text = desk_.state();
        else if (name == "test_language")
            text = std::string(test_guide());
        else if (name == "install_anyps5")
        {
            if (!desk_.install(error))
                return false;
            return run_so_far(with, parts);
        }
        else if (name == "check_app")
        {
            if (!desk_.check(app, error))
                return false;
            return run_so_far(with, parts);
        }
        else if (name == "safety_check")
        {
            if (!desk_.safety(app, error))
                return false;
            return run_so_far(with, parts);
        }
        else if (name == "run_tests")
        {
            RunRequest request;
            request.app = app;
            for (const json::Value &file : with["tests"].elements())
                request.tests.push_back(file.string_or(""));
            request.text = with["text"].string_or("");
            request.only = with["only"].string_or("");
            request.hardware = with["hardware"].string_or("");
            request.at_once = static_cast<int>(
                std::clamp(with["at_once"].number_or(0), 0.0, double{kMostAtOnce}));
            request.accept = with["accept_pictures"].bool_or(false);
            if (!desk_.run(request, error))
                return false;
            return run_so_far(with, parts);
        }
        else if (name == "run_status")
            return run_so_far(with, parts);
        else if (name == "stop_run")
        {
            desk_.stop();
            desk_.wait(10000);
            text = "Nothing is running any more.";
        }
        else if (name == "report_file")
            return report_file(with, parts, error);
        else if (name == "list_tests")
        {
            if (!desk_.tests(app, &text, error))
                return false;
        }
        else if (name == "write_test")
        {
            std::string file;
            if (!desk_.write_test(app, with["name"].string_or(""), with["text"].string_or(""),
                                  false, &file, error))
                return false;
            text = "Written to " + file;
        }
        else if (name == "app_start")
        {
            if (!desk_.live_start(app, with["setup"].string_or(""), with["hardware"].string_or(""),
                                  &text, error))
                return false;
            parts->push_back(text_part(text));
            look(parts);
            return true;
        }
        else if (name == "app_do")
        {
            if (!desk_.live_do(with["steps"].string_or(""), &text, error))
                return false;
            parts->push_back(text_part(text));
            if (with["look"].bool_or(true))
                look(parts);
            return true;
        }
        else if (name == "app_look")
        {
            std::string jpeg;
            if (!desk_.live_picture(&jpeg, error))
                return false;
            parts->push_back(picture_part(jpeg));
            return true;
        }
        else if (name == "app_log")
            text = desk_.live_log(
                static_cast<std::size_t>(std::clamp(with["lines"].number_or(60), 1.0, 1000.0)));
        else if (name == "app_stop")
        {
            if (!desk_.live_stop(&text, error))
                return false;
        }
        else
        {
            *known = false;
            return false;
        }
        parts->push_back(text_part(text));
        return true;
    }

    // A picture if there is one. The app may have closed, and that is no failure of the steps.
    void look(std::vector<std::string> *parts)
    {
        std::string jpeg;
        std::string error;
        parts->push_back(desk_.live_picture(&jpeg, &error)
                             ? picture_part(jpeg)
                             : text_part("There is no picture: " + error));
    }

    bool run_so_far(const json::Value &with, std::vector<std::string> *parts)
    {
        const double wait = with["wait"].number_or(static_cast<double>(kUsualWait));
        desk_.wait(static_cast<std::int64_t>(std::clamp(wait, 0.0, 600.0) * 1000.0));
        json::Value job;
        json::parse(desk_.job(0), &job);
        parts->push_back(text_part(in_words(job)));
        return true;
    }

    // What an agent needs of a run, and not the whole of it: a long run would fill its memory.
    static std::string in_words(const json::Value &job)
    {
        if (!job.is_object())
            return "Nothing has been run yet.";
        const bool running = job["running"].bool_or(false);
        std::string out =
            job["title"].string_or("") + ": " +
            (running ? "still running; call run_status"
             : job["stopped"].bool_or(false)
                 ? "stopped"
                 : "ended with exit code " + format("%.0f", job["exitCode"].number_or(0)) +
                       (job["kind"].string_or("") == "safety"
                            ? " (0 nothing risky found, 1 something found, 2 could not look)"
                            : " (0 passed, 1 failed, 2 could not run)")) +
            "\n";
        const json::Value &results = job["results"];
        const std::size_t lines = job["lines"].size();
        if (!results.is_object() || running)
            for (std::size_t i = lines > 40 ? lines - 40 : 0; i < lines; ++i)
                out += job["lines"][i].string_or("") + "\n";
        if (const json::Value &progress = job["progress"]; progress.is_object())
            out += progress["what"].string_or("") +
                   format(": %.0f %%\n", progress["percent"].number_or(0));
        if (!results.is_object())
            return out;
        out += "Report: " + job["report"].string_or("") + "\n";
        const json::Value &safety = results["safety"];
        const bool only = results["onlySafety"].bool_or(false);
        if (safety.is_object())
            out += "On a console: " + safety["headline"].string_or("") + ". " +
                   (only ? safety["advice"].string_or("") + "\n" + safety["limits"].string_or("")
                         : std::string("safety_check says how.")) +
                   "\n";
        for (const json::Value &finding : safety["findings"].elements())
        {
            if (!only)
                break;
            out += "\n" + finding["risk"].string_or("") + ": " + finding["title"].string_or("") +
                   " - " + finding["detail"].string_or("") + "\n";
            for (const json::Value &where : finding["where"].elements())
                out += "  in " + where.string_or("") + "\n";
        }
        const json::Value &firmware = results["firmware"];
        if (firmware.is_object())
            out += "Firmware: " + firmware["headline"].string_or("") + "\n";
        if (only)
            for (const json::Value &detail : firmware["details"].elements())
                out += "  " + detail.string_or("") + "\n";
        for (const json::Value &finding : results["package"].elements())
            if (const std::string weight = finding["weight"].string_or(""); weight != "note")
                out += "Package " + weight + ": " + finding["title"].string_or("") + " - " +
                       finding["detail"].string_or("") + "\n";
        for (const json::Value &test : results["tests"].elements())
        {
            const bool passed = test["passed"].bool_or(false);
            out += std::string(passed ? "\npassed  " : "\nFAILED  ") + test["name"].string_or("") +
                   " (" + show_duration(static_cast<std::int64_t>(test["took"].number_or(0))) +
                   ")\n";
            if (!passed)
                out += "  why: " + test["file"].string_or("") + ", " + test["why"].string_or("") +
                       "\n";
            if (const json::Value &speed = test["measured"]; speed.is_object())
                out += format("  %.1f frames per second, slowest %.1f; busiest thread %.0f %% of a "
                              "core; graphics card %.0f %% busy\n",
                              speed["fps"].number_or(0), speed["slowestFps"].number_or(0),
                              speed["busiestThread"].number_or(0) * 100,
                              std::max(speed["graphics"].number_or(0), 0.0) * 100);
            if (test["onPs5"]["verdict"].string_or("unknown") != "unknown")
            {
                out += "  estimate: " + test["onPs5"]["text"].string_or("") + "\n";
                for (const json::Value &note : test["onPs5"]["notes"].elements())
                    out += "    " + note.string_or("") + "\n";
            }
            for (const json::Value &picture : test["pictures"].elements())
                out += "  picture: " + picture["file"].string_or("") + "\n";
            if (!passed)
                out += "  logs: " + test["folder"].string_or("") + "/\n";
        }
        return out;
    }

    bool report_file(const json::Value &with, std::vector<std::string> *parts, std::string *error)
    {
        std::string id = with["report"].string_or("");
        json::Value reports;
        if (id.empty() && json::parse(desk_.report_list(), &reports))
            id = reports[0]["id"].string_or("");
        std::string name = with["file"].string_or("");
        while (name.ends_with('/'))
            name.pop_back();
        const fs::path file = desk_.report_file(id, name);
        std::error_code code;
        std::string text;
        if (file.empty())
        {
            *error = "there is no " + name + " in the report " + id;
            return false;
        }
        if (fs::is_directory(file, code))
        {
            for (const fs::directory_entry &entry : fs::directory_iterator(file, code))
                text +=
                    text_of(entry.path().filename()) + (entry.is_directory(code) ? "/\n" : "\n");
            parts->push_back(text_part(text));
            return true;
        }
        if (lower(text_of(file.extension())) == ".png")
        {
            Picture picture;
            if (!load_picture(file, &picture, error))
                return false;
            parts->push_back(picture_part(jpeg_of(smaller(picture, 1280), 85)));
            return true;
        }
        if (!read_file(file, &text, error))
            return false;
        if (contains(text, std::string_view("\0", 1)))
        {
            *error = name + " is neither a picture nor text";
            return false;
        }
        if (text.size() > kMostText)
        {
            const std::size_t line = text.find('\n', text.size() - kMostText);
            text = "(the end of " + show_size(text.size()) + ")\n" +
                   text.substr(line == std::string::npos ? text.size() - kMostText : line + 1);
        }
        parts->push_back(text_part(text));
        return true;
    }

    Desk &desk_;
};

} // namespace

void serve_agents(Desk &desk, std::istream &in, std::ostream &out)
{
    Agents agents(desk);
    std::string line;
    while (std::getline(in, line))
    {
        if (trim(line).empty())
            continue;
        if (const std::string answer = agents.answer(line); !answer.empty())
            out << answer << "\n" << std::flush;
    }
}

} // namespace tester
