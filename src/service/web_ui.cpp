// ORION App Tester - The tester in a browser: a small web server with one page.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/web_ui.hpp"

#include "anyps5/zipped_app.hpp"
#include "base/net.hpp"
#include "base/text.hpp"
#include "console/web.hpp"
#include "service/picker.hpp"
#include "service/texts.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <random>
#include <thread>

#ifdef _WIN32
#include <windows.h>
// After windows.h, which it needs.
#include <shellapi.h>
#endif

namespace tester
{
namespace
{

constexpr int kUsualPort = 8505;
constexpr std::uint32_t kEverywhere = 0;

struct Answer
{
    int status = 200;
    std::string type = "application/json";
    std::string body = "{}";
};

Answer refuse(const std::string &why, int status = 400)
{
    return {status, "application/json", json_object({{"error", json::quote(why)}})};
}

std::string new_key()
{
    std::random_device random; // the system's own, good enough for keys on Windows and Linux
    std::string key;
    for (int i = 0; i < 4; ++i)
        key += format("%08x", static_cast<unsigned>(random()));
    return key;
}

std::string decode(std::string_view text)
{
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const auto digit = [](char c)
        {
            return c >= '0' && c <= '9'   ? c - '0'
                   : c >= 'a' && c <= 'f' ? c - 'a' + 10
                   : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                          : -1;
        };
        if (text[i] == '%' && i + 2 < text.size() && digit(text[i + 1]) >= 0 &&
            digit(text[i + 2]) >= 0)
        {
            out += static_cast<char>(digit(text[i + 1]) * 16 + digit(text[i + 2]));
            i += 2;
        }
        else
            out += text[i] == '+' ? ' ' : text[i];
    }
    return out;
}

std::map<std::string, std::string> query_of(std::string_view text)
{
    std::map<std::string, std::string> out;
    for (const std::string &part : split(text, '&'))
        if (const std::size_t equals = part.find('='); equals != std::string::npos)
            out[part.substr(0, equals)] = decode(std::string_view(part).substr(equals + 1));
    return out;
}

const char *type_of(const fs::path &file)
{
    const std::string kind = lower(text_of(file.extension()));
    return kind == ".html"                    ? "text/html; charset=utf-8"
           : kind == ".png"                   ? "image/png"
           : kind == ".json"                  ? "application/json"
           : kind == ".txt" || kind == ".log" ? "text/plain; charset=utf-8"
                                              : "application/octet-stream";
}

// The files in a folder of a report, for the links the report has to them.
std::string listing(const fs::path &folder)
{
    std::vector<std::string> names;
    std::error_code code;
    for (const fs::directory_entry &entry : fs::directory_iterator(folder, code))
        names.push_back(text_of(entry.path().filename()) + (entry.is_directory(code) ? "/" : ""));
    std::sort(names.begin(), names.end());
    std::string out = "<!DOCTYPE html><meta charset=\"utf-8\"><title>Files</title><style>body{font:"
                      "16px/1.8 system-ui,sans-serif;margin:40px;color-scheme:light dark}</style>"
                      "<h1>Files of this test</h1><a href=\"../\">Up</a><br>";
    for (const std::string &name : names)
        out += "<a href=\"" + html_escape(name) + "\">" + html_escape(name) + "</a><br>";
    return out;
}

class Server
{
  public:
    Server(Desk &desk, const WebUiOptions &options) : desk_(desk), options_(options)
    {
    }

    bool serve(std::string *error)
    {
        Socket listener;
        const std::uint32_t address = options_.network ? kEverywhere : kThisPc;
        const int port = options_.port != 0 ? options_.port : kUsualPort;
        if (!listener.listen(port, error, address) &&
            (options_.port != 0 || !listener.listen(0, error, address)))
            return false;
        const std::string place = show_address(options_.network ? own_address() : kThisPc) +
                                  format(":%d", listener.port());
        if (options_.ready)
            options_.ready("http://" + place + "/" + key_ + "/");
        while (!ending_)
        {
            if (!listener.readable(200))
                continue;
            Socket peer = listener.accept();
            if (!peer.valid())
                continue;
            {
                const std::lock_guard lock(mutex_);
                ++open_;
            }
            std::thread(
                [this, connection = std::move(peer)]() mutable
                {
                    talk(connection);
                    connection.close();
                    const std::lock_guard lock(mutex_);
                    --open_;
                    done_.notify_all();
                })
                .detach();
        }
        std::unique_lock lock(mutex_);
        done_.wait(lock, [this] { return open_ == 0; });
        return true;
    }

  private:
    void talk(Socket &peer)
    {
        WebRequest request;
        if (!read_web_request(peer, ending_, &request))
            return;
        Answer answer;
        const std::string start = "/" + key_ + "/";
        // The answer to a wrong key says nothing about what is here.
        if (!request.address.starts_with(start))
            answer = {404, "text/plain; charset=utf-8",
                      "Open the address that ps5test printed when it was started.\n"};
        else
        {
            const std::size_t question = request.address.find('?');
            const std::string path = decode(
                std::string_view(request.address)
                    .substr(start.size(), question == std::string::npos ? std::string::npos
                                                                        : question - start.size()));
            const auto query =
                query_of(question == std::string::npos
                             ? std::string_view()
                             : std::string_view(request.address).substr(question + 1));
            answer = request.method == "GET"    ? get(path, query)
                     : request.method == "POST" ? post(path, request.body)
                                                : refuse("only GET and POST", 405);
        }
        // Reports show what an app printed. Whatever that is, it runs no script here.
        const bool page = answer.body.data() != nullptr && answer.status == 200 &&
                          request.address.substr(0, request.address.find('?')) == start;
        peer.send_all(format("HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                             "Connection: close\r\nCache-Control: no-store\r\n"
                             "Referrer-Policy: no-referrer\r\nX-Content-Type-Options: nosniff\r\n"
                             "Content-Security-Policy: default-src 'none'; img-src 'self' blob:; "
                             "font-src 'self'; "
                             "style-src 'unsafe-inline'; frame-ancestors 'none'%s\r\n\r\n",
                             answer.status, answer.status == 200 ? "OK" : "Error",
                             answer.type.c_str(), answer.body.size(),
                             page ? "; script-src 'unsafe-inline'; connect-src 'self'" : "") +
                      answer.body);
    }

    static std::string of(const std::map<std::string, std::string> &query, const std::string &name)
    {
        const auto found = query.find(name);
        return found != query.end() ? found->second : std::string();
    }

    Answer get(const std::string &path, const std::map<std::string, std::string> &query)
    {
        Answer answer;
        std::string error;
        if (path.empty())
            return {200, "text/html; charset=utf-8", std::string(web_page())};
        if (path.starts_with("fonts/"))
            if (const std::string_view font = web_font(path.substr(6)); !font.empty())
                return {200, "font/ttf", std::string(font)};
        if (path == "guide")
            return {200, "text/plain; charset=utf-8", std::string(test_guide())};
        if (path == "api/state")
            // Somebody at another computer would not see a window that opens on this one.
            answer.body = "{\"picker\": " + json_bool(!options_.network && can_pick()) + ", " +
                          desk_.state().substr(1);
        else if (path == "api/job")
        {
            std::int64_t from = 0;
            parse_number(of(query, "from"), &from);
            answer.body = desk_.job(static_cast<std::size_t>(std::max<std::int64_t>(from, 0)));
        }
        else if (path == "api/tests")
            return desk_.tests(of(query, "app"), &answer.body, &error) ? answer : refuse(error);
        else if (path == "api/folders")
            return Desk::folders(of(query, "path"), &answer.body, &error) ? answer : refuse(error);
        else if (path == "api/live/picture")
        {
            answer.type = "image/jpeg";
            return desk_.live_picture(&answer.body, &error) ? answer : refuse(error);
        }
        else if (path == "api/live/log")
            answer.body = json_object({{"text", json::quote(desk_.live_log(200))}});
        else if (path.starts_with("reports/"))
            return report(path.substr(8));
        else
            return refuse("there is nothing here", 404);
        return answer;
    }

    Answer report(const std::string &path) const
    {
        const std::size_t slash = path.find('/');
        const std::string id = path.substr(0, slash);
        std::string file = slash == std::string::npos ? std::string() : path.substr(slash + 1);
        while (file.ends_with('/'))
            file.pop_back();
        const fs::path where = desk_.report_file(id, file.empty() ? "index.html" : file);
        std::error_code code;
        Answer answer;
        if (where.empty())
            return refuse("there is no such report", 404);
        if (fs::is_directory(where, code))
            return {200, "text/html; charset=utf-8", listing(where)};
        answer.type = type_of(where);
        std::string error;
        return read_file(where, &answer.body, &error) ? answer : refuse(error, 404);
    }

    Answer post(const std::string &path, const std::string &body)
    {
        json::Value given;
        std::string error;
        if (!body.empty() && !json::parse(body, &given, &error))
            return refuse("this is no JSON: " + error);
        const auto text = [&](const char *name) { return given[name].string_or(""); };
        Answer answer;
        bool good = true;
        if (path == "api/settings")
            good = desk_.change_settings(given, &error);
        else if (path == "api/apps/add")
        {
            std::string id;
            const bool zip = is_zip(path_of(text("folder")));
            good = zip ? desk_.add_zip(text("folder"), &id, &error)
                       : desk_.add_app(text("folder"), &id, &error);
            answer.body = json_object({{"id", json::quote(id)}, {"unpacking", json_bool(zip)}});
        }
        else if (path == "api/pick" && !options_.network)
        {
            std::string chosen;
            good = pick(text("what"), text("title"), text("from"), &chosen, &error);
            answer.body = json_object({{"path", json::quote(chosen)}});
        }
        else if (path == "api/apps/forget")
            good = desk_.forget_app(text("app"), &error);
        else if (path == "api/apps/tests")
            good = desk_.set_tests(text("app"), text("tests"), &error);
        else if (path == "api/tests/write")
        {
            std::string file;
            good = desk_.write_test(text("app"), text("name"), text("text"),
                                    given["anyway"].bool_or(false), &file, &error);
            answer.body = json_object({{"file", json::quote(file)}});
        }
        else if (path == "api/tests/check")
            answer.body = json_object(
                {{"mistakes", json::quote(Desk::mistakes(text("text"), path_of(text("name"))))}});
        else if (path == "api/run")
        {
            RunRequest request;
            request.app = text("app");
            for (const json::Value &file : given["tests"].elements())
                request.tests.push_back(file.string_or(""));
            request.text = text("text");
            request.only = text("only");
            request.hardware = text("hardware");
            request.at_once = static_cast<int>(
                std::clamp(given["atOnce"].number_or(0), 0.0, double{kMostAtOnce}));
            request.accept = given["accept"].bool_or(false);
            request.quick = given["quick"].bool_or(false);
            good = desk_.run(request, &error);
        }
        else if (path == "api/check")
            good = desk_.check(text("app"), &error);
        else if (path == "api/safety")
            good = desk_.safety(text("app"), &error);
        else if (path == "api/open")
            good = desk_.open_by_hand(text("app"), &error);
        else if (path == "api/setup")
            good = desk_.install(&error);
        else if (path == "api/stop")
            desk_.stop();
        else if (path == "api/reports/delete")
            good = desk_.delete_report(text("id"), &error);
        else if (path == "api/live/start")
            good = desk_.live_start(text("app"), text("setup"), text("hardware"), &answer.body,
                                    &error);
        else if (path == "api/live/do")
            good = desk_.live_do(text("steps"), &answer.body, &error);
        else if (path == "api/live/stop")
            good = desk_.live_stop(&answer.body, &error);
        else if (path == "api/quit")
            ending_ = true;
        else
            return refuse("there is nothing here", 404);
        return good ? answer : refuse(error);
    }

    Desk &desk_;
    const WebUiOptions &options_;
    const std::string key_ = new_key();
    std::atomic<bool> ending_{false};
    std::mutex mutex_;
    std::condition_variable done_;
    int open_ = 0;
};

} // namespace

bool serve_web_ui(Desk &desk, const WebUiOptions &options, std::string *error)
{
    return Server(desk, options).serve(error);
}

void open_browser(const std::string &address)
{
#ifdef _WIN32
    ShellExecuteW(nullptr, L"open", path_of(address).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    const fs::path opener = find_program("xdg-open");
    if (opener.empty())
        return;
    ProcessOptions options;
    options.program = opener;
    options.arguments = {address};
    std::string ignored;
    // It hands the address on and ends; a browser it starts itself must outlive it.
    static Process process;
    process.start(options, &ignored);
#endif
}

} // namespace tester
