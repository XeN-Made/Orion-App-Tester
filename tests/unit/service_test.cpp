// ORION App Tester - Tests: the web page's server, the agents' server, and what both share.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fixture.hpp"

#include "base/net.hpp"
#include "base/text.hpp"
#include "service/desk.hpp"
#include "service/mcp.hpp"
#include "service/texts.hpp"
#include "service/web_ui.hpp"

#include <future>
#include <sstream>
#include <thread>

namespace tester::testing
{
namespace
{

// "loader off": the real port may be in use, by another test at the least.
constexpr const char *kGood = "loader off\ntest Counts up\nstart\nwait 1500ms\npress right\n"
                              "expect log number 2 within 5s\npicture two\n";
constexpr const char *kBad = "loader off\ntest Counts up\nstart\nexpect log nothing within 1s\n";

struct Office
{
    TempFolder temp;
    Package package = make_app(temp / "TEST00001");
    Desk desk{{{temp / "home", {}}, own_program(), {"command"}}};
    std::string error;

    Office()
    {
        check(desk.open(&error), __FILE__, __LINE__, error);
    }

    json::Value job()
    {
        json::Value value;
        json::parse(desk.job(0), &value);
        return value;
    }

    json::Value state()
    {
        json::Value value;
        check(json::parse(desk.state(), &value, &error), __FILE__, __LINE__, error);
        return value;
    }
};

// An agent's side of the conversation.
struct Agent : Office
{
    json::Value ask(const std::string &message)
    {
        std::istringstream in(message + "\n");
        std::ostringstream out;
        serve_agents(desk, in, out);
        json::Value value;
        const std::string text = out.str();
        check(text.empty() || text.find('\n') == text.size() - 1, __FILE__, __LINE__,
              "an answer is one line: " + text.substr(0, 300));
        if (!text.empty())
            check(json::parse(text, &value, &error), __FILE__, __LINE__, error + ": " + text);
        return value;
    }

    json::Value call(const std::string &tool, const std::string &with = "{}")
    {
        return ask("{\"jsonrpc\": \"2.0\", \"id\": 1, \"method\": \"tools/call\", \"params\": "
                   "{\"name\": \"" +
                   tool + "\", \"arguments\": " + with + "}}")["result"];
    }

    // What it says, and "error: " before it when it went wrong.
    std::string say(const std::string &tool, const std::string &with = "{}")
    {
        const json::Value result = call(tool, with);
        return (result["isError"].bool_or(true) ? "error: " : "") +
               result["content"][0]["text"].string_or("");
    }
};

struct Page : Office
{
    std::promise<std::string> address;
    std::thread server;
    std::string base; // "/<key>/"
    int port = 0;

    Page()
    {
        std::future<std::string> opened = address.get_future();
        server = std::thread(
            [this]
            {
                WebUiOptions options;
                options.port = free_port();
                options.ready = [this](const std::string &at) { address.set_value(at); };
                std::string trouble;
                if (!serve_web_ui(desk, options, &trouble))
                    address.set_value("");
            });
        const std::string at = opened.get(); // http://127.0.0.1:1234/key/
        const std::size_t colon = at.rfind(':');
        port = std::atoi(at.c_str() + colon + 1);
        base = at.substr(at.find('/', colon));
    }
    ~Page()
    {
        ask("POST", base + "api/quit");
        server.join();
    }

    // The whole answer, with its head.
    std::string ask(const std::string &method, const std::string &path,
                    const std::string &body = "") const
    {
        Socket socket;
        std::string trouble;
        if (!check(socket.connect(port, &trouble), __FILE__, __LINE__, trouble))
            return "";
        socket.send_all(method + " " + path + " HTTP/1.1\r\nHost: here\r\nContent-Length: " +
                        std::to_string(body.size()) + "\r\n\r\n" + body);
        std::string out;
        char buffer[4096];
        for (int got = 0; (got = socket.receive(buffer, sizeof(buffer))) > 0;)
            out.append(buffer, static_cast<std::size_t>(got));
        return out;
    }
};

} // namespace

TEST(keeps_its_settings)
{
    TempFolder temp;
    const Home home{temp / "home", {}};
    Settings settings;
    std::string error;
    CHECK(load_settings(home, &settings, &error)); // none yet
    settings.hardware = "ps5-pro";
    settings.at_once = 3;
    settings.core_speed = 1.25;
    settings.apps.push_back({path_of("/apps/\xC3\xBC \"x\""), path_of("/tests")});
    REQUIRE_MESSAGE(save_settings(home, settings, &error), error);
    Settings again;
    REQUIRE_MESSAGE(load_settings(home, &again, &error), error);
    CHECK_EQUAL(again.text(), settings.text());
    HomeLock lock; // the folder is still known as ours
    CHECK(lock.take(home, &error));
    for (const char *wrong : {R"({"hardware": "ps6"})", R"({"atOnce": 0})", R"({"coreSpeed": -1})",
                              R"({"keepReports": 0})", R"({"anyps5": "here"})"})
    {
        json::Value values;
        json::parse(wrong, &values);
        CHECK(!again.take(values, &error));
    }
    CHECK_EQUAL(again.text(), settings.text());
    write_file(home.root / "settings.json", "{oops");
    CHECK(!load_settings(home, &again, &error));
    CHECK_CONTAINS(error, "settings.json cannot be used");
}

TEST(runs_tests_for_the_page_and_keeps_the_report)
{
    Office office;
    Desk &desk = office.desk;
    RunRequest request;
    request.app = text_of(office.package.folder);
    request.text = kGood;
    REQUIRE_MESSAGE(desk.run(request, &office.error), office.error);
    CHECK(!desk.run(request, &office.error));
    CHECK_CONTAINS(office.error, "already running (Test App)");
    REQUIRE(desk.wait(60000));
    const json::Value job = office.job();
    CHECK_EQUAL(job["exitCode"].number_or(-1), 0.0);
    CHECK(job["results"]["passed"].bool_or(false));
    CHECK(job["results"]["tests"][0]["measured"].is_object());
    const std::string id = job["report"].string_or("");
    CHECK(!desk.report_file(id, "").empty());
    CHECK(!desk.report_file(id, "01-Counts-up/two.png").empty());
    for (const char *outside : {"../settings.json", "../../home/settings.json", "/etc/passwd",
                                "C:/Windows/win.ini", "..\\..\\settings.json", "none.txt"})
        CHECK(desk.report_file(id, outside).empty());
    CHECK(desk.report_file("..", "settings.json").empty());
    CHECK(desk.report_file("", "").empty());
    // The app is known from now on, by its ID as well.
    const json::Value state = office.state();
    CHECK_EQUAL(state["apps"].size(), std::size_t{1});
    CHECK_EQUAL(state["reports"].size(), std::size_t{1});
    CHECK_EQUAL(state["reports"][0]["good"].number_or(0), 1.0);
    request.app = "TEST00001";
    request.text = "test One\nstrat\n";
    CHECK(!desk.run(request, &office.error));
    CHECK_CONTAINS(office.error, "nothing was run");
    CHECK(desk.delete_report(id, &office.error));
    CHECK(!desk.delete_report(id, &office.error));
    CHECK(!desk.delete_report("..", &office.error));
}

TEST(stops_a_run)
{
    Office office;
    RunRequest request;
    request.app = text_of(office.package.folder);
    request.text = "loader off\ntest Long\nstart\nwait 60s\n";
    REQUIRE_MESSAGE(office.desk.run(request, &office.error), office.error);
    CHECK(!office.desk.wait(1000));
    office.desk.stop();
    CHECK(office.desk.wait(15000));
    CHECK(office.job()["stopped"].bool_or(false));
}

TEST(looks_after_apps_and_their_tests)
{
    Office office;
    Desk &desk = office.desk;
    std::string id;
    CHECK(!desk.add_app("TEST00001", &id, &office.error));
    CHECK_CONTAINS(office.error, "whole path");
    CHECK(!desk.add_app(text_of(office.temp / "nothing"), &id, &office.error));
    REQUIRE_MESSAGE(desk.add_app(text_of(office.package.folder), &id, &office.error), office.error);
    CHECK_EQUAL(id, "TEST00001");
    std::string file;
    CHECK(!desk.write_test(id, "../out", kGood, false, &file, &office.error));
    CHECK(!desk.write_test(id, "", kGood, false, &file, &office.error));
    CHECK(!desk.write_test(id, "wrong", "test One\nstrat\n", false, &file, &office.error));
    CHECK_CONTAINS(office.error, "wrong.ps5test:2");
    CHECK(desk.write_test(id, "wrong", "test One\nstrat\n", true, &file, &office.error));
    CHECK(desk.write_test(id, "counts.ps5test", kGood, false, &file, &office.error));
    std::string text;
    REQUIRE(desk.tests(id, &text, &office.error));
    json::Value tests;
    REQUIRE(json::parse(text, &tests));
    CHECK_EQUAL(tests["files"].size(), std::size_t{2});
    CHECK_EQUAL(tests["files"][0]["name"].string_or(""), "counts.ps5test");
    CHECK_EQUAL(tests["files"][0]["mistakes"].string_or("?"), "");
    CHECK(!tests["files"][1]["mistakes"].string_or("").empty());
    // Folders to choose from: the app's is marked as one.
    REQUIRE(Desk::folders(text_of(office.temp.path()), &text, &office.error));
    json::Value folders;
    REQUIRE(json::parse(text, &folders));
    bool found = false;
    for (const json::Value &entry : folders["entries"].elements())
        found =
            found || (entry["name"].string_or("") == "TEST00001" && entry["app"].bool_or(false));
    CHECK(found);
    CHECK(!Desk::folders("here", &text, &office.error));
    CHECK(!desk.set_tests(id, text_of(office.temp / "nothing"), &office.error));
    CHECK(desk.set_tests(id, text_of(office.temp.path()), &office.error));
    CHECK(desk.forget_app(id, &office.error));
    CHECK_EQUAL(office.state()["apps"].size(), std::size_t{0});
}

TEST(the_quick_tests_are_well_written)
{
    CHECK_EQUAL(Desk::mistakes(quick_tests(), "quick"), "");
    CHECK_CONTAINS(web_page(), "</html>");
    CHECK_CONTAINS(test_guide(), "# Writing tests");
}

TEST(does_steps_in_a_live_app)
{
    Office office;
    Desk &desk = office.desk;
    std::string text;
    CHECK(!desk.live_do("press right", &text, &office.error));
    CHECK_CONTAINS(office.error, "no app is open");
    const std::string app = text_of(office.package.folder);
    CHECK(!desk.live_start(app, "gaem PPSA90001 x", "", &text, &office.error));
    REQUIRE_MESSAGE(
        desk.live_start(app, "loader off\nwrite /data/a.txt hello", "", &text, &office.error),
        office.error);
    json::Value answer;
    REQUIRE(json::parse(text, &answer));
    CHECK(answer["running"].bool_or(false));
    CHECK(!desk.live_start(app, "", "", &text, &office.error));
    REQUIRE_MESSAGE(desk.live_do("press right\nexpect file /data/a.txt is hello\nexpect log never "
                                 "within 1s\npress left",
                                 &text, &office.error),
                    office.error);
    REQUIRE(json::parse(text, &answer));
    REQUIRE(answer["steps"].size() == 3); // the third fails, and the fourth is not done
    CHECK(answer["steps"][1]["ok"].bool_or(false));
    CHECK(!answer["steps"][2]["ok"].bool_or(true));
    CHECK(!desk.live_do("firmware 9.60", &text, &office.error));
    CHECK(!desk.live_do("jump", &text, &office.error));
    std::string jpeg;
    REQUIRE_MESSAGE(desk.live_picture(&jpeg, &office.error), office.error);
    CHECK(jpeg.starts_with("\xFF\xD8"));
    CHECK_CONTAINS(desk.live_log(50), "number 2");
    // The console belongs to it now.
    RunRequest request;
    request.app = app;
    request.text = kGood;
    REQUIRE(desk.run(request, &office.error));
    CHECK(desk.wait(30000));
    CHECK_EQUAL(office.job()["exitCode"].number_or(0), 2.0);
    CHECK(desk.live_stop(&text, &office.error));
    CHECK(!desk.live_stop(&text, &office.error));
}

TEST(talks_to_agents)
{
    Agent agent;
    const json::Value hello = agent.ask(
        R"({"jsonrpc":"2.0","id":"a","method":"initialize","params":{"protocolVersion":"2025-03-26"}})");
    CHECK_EQUAL(hello["id"].string_or(""), "a");
    CHECK_EQUAL(hello["result"]["protocolVersion"].string_or(""), "2025-03-26");
    CHECK_EQUAL(hello["result"]["serverInfo"]["name"].string_or(""), "ps5test");
    const json::Value newer = agent.ask(
        R"({"jsonrpc":"2.0","id":2,"method":"initialize","params":{"protocolVersion":"2099-01-01"}})");
    CHECK_EQUAL(newer["result"]["protocolVersion"].string_or(""), "2025-06-18");
    CHECK(!agent.ask(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").is_object());
    CHECK(agent.ask(R"({"jsonrpc":"2.0","id":3,"method":"ping"})")["result"].is_object());
    CHECK_EQUAL(
        agent.ask(R"({"jsonrpc":"2.0","id":4,"method":"jump"})")["error"]["code"].number_or(0),
        -32601.0);
    CHECK_EQUAL(agent.ask("{oops")["error"]["code"].number_or(0), -32700.0);
    const json::Value tools =
        agent.ask(R"({"jsonrpc":"2.0","id":5,"method":"tools/list"})")["result"]["tools"];
    CHECK(tools.size() >= 15);
    for (const json::Value &tool : tools.elements())
    {
        CHECK(!tool["description"].string_or("").empty());
        CHECK_EQUAL(tool["inputSchema"]["type"].string_or(""), "object");
        // Every tool in the list is one: without what it needs it says so, but is not unknown.
        const std::string name = tool["name"].string_or("");
        if (name != "install_anyps5" && name != "stop_run" && name != "run_status")
            CHECK(agent.call(name).is_object());
    }
    CHECK_EQUAL(
        agent
            .ask(
                R"({"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"no"}})")["error"]
                                                                                           ["code"]
            .number_or(0),
        -32602.0);
}

TEST(lets_an_agent_test_an_app)
{
    Agent agent;
    const std::string app = json::quote(text_of(agent.package.folder));
    CHECK_CONTAINS(agent.say("run_status"), "Nothing has been run yet");
    const std::string failed =
        agent.say("run_tests", "{\"app\": " + app + ", \"text\": " + json::quote(kBad) + "}");
    CHECK_CONTAINS(failed, "FAILED  Counts up");
    CHECK_CONTAINS(failed, "line 4: expect log nothing within 1s: the app has not printed that");
    CHECK_CONTAINS(failed, "picture: 01-Counts-up/failed.png");
    CHECK_CONTAINS(agent.say("report_file", R"({"file": "01-Counts-up/app-1.log"})"),
                   "The stand-in app starts");
    CHECK_CONTAINS(agent.say("report_file", R"({"file": "01-Counts-up/"})"), "timeline.txt");
    CHECK_CONTAINS(agent.say("report_file", R"({"file": "../../settings.json"})"), "error: ");
    const json::Value picture = agent.call("report_file", R"({"file": "01-Counts-up/failed.png"})");
    CHECK_EQUAL(picture["content"][0]["mimeType"].string_or(""), "image/jpeg");
    CHECK(picture["content"][0]["data"].string_or("").starts_with("/9j/"));
    CHECK_CONTAINS(agent.say("write_test", R"({"app": "TEST00001", "name": "a", "text": "strat"})"),
                   "error: the test has mistakes");
    CHECK_CONTAINS(agent.say("write_test", "{\"app\": \"TEST00001\", \"name\": \"a\", \"text\": " +
                                               json::quote(kGood) + "}"),
                   "Written to ");
    // Now it has tests of its own, and these are what is run.
    CHECK_CONTAINS(agent.say("run_tests", R"({"app": "TEST00001"})"), "passed  Counts up");
    CHECK_CONTAINS(agent.say("check_app", R"({"app": "TEST00001"})"), "Test App");
    CHECK_CONTAINS(agent.say("safety_check", R"({"app": "TEST00001"})"),
                   "On a console: Nothing risky was found");
}

TEST(lets_an_agent_use_an_app)
{
    Agent agent;
    const std::string app = json::quote(text_of(agent.package.folder));
    const json::Value started =
        agent.call("app_start", "{\"app\": " + app + ", \"setup\": \"loader off\"}");
    CHECK(!started["isError"].bool_or(true));
    CHECK_EQUAL(started["content"][1]["type"].string_or(""), "image");
    const json::Value pressed = agent.call("app_do", R"({"steps": "press right"})");
    CHECK_CONTAINS(pressed["content"][0]["text"].string_or(""), "\"ok\": true");
    CHECK_EQUAL(pressed["content"].size(), std::size_t{2});
    CHECK_EQUAL(agent.call("app_look")["content"][0]["type"].string_or(""), "image");
    CHECK_CONTAINS(agent.say("app_log"), "number 2");
    // An app that closes has no picture left, and that is no mistake.
    const json::Value closed = agent.call("app_do", R"({"steps": "press circle\nexpect closed"})");
    CHECK(!closed["isError"].bool_or(true));
    CHECK_CONTAINS(closed["content"][1]["text"].string_or(""), "There is no picture");
    CHECK(!agent.call("app_stop")["isError"].bool_or(true));
}

TEST(serves_the_page_only_to_who_has_the_key)
{
    Page page;
    CHECK(page.base.size() == 34);
    for (const std::string path : {"/", "/api/state", "/0123456789abcdef0123456789abcdef/"})
    {
        const std::string answer = page.ask("GET", path);
        CHECK_CONTAINS(answer, "HTTP/1.1 404");
        CHECK(!contains(answer, "Test App") && !contains(answer, page.base));
    }
    CHECK_CONTAINS(page.ask("GET", page.base), "<title>ORION App Tester</title>");
    CHECK_CONTAINS(page.ask("GET", page.base), "frame-ancestors 'none'");
    CHECK_CONTAINS(page.ask("GET", page.base + "fonts/Inter-Regular.ttf"), "font/ttf");
    CHECK_CONTAINS(page.ask("GET", page.base + "fonts/none.ttf"), "HTTP/1.1 404");
    CHECK_CONTAINS(page.ask("GET", page.base + "guide"), "# Writing tests");
    CHECK_CONTAINS(page.ask("GET", page.base + "api/state"), "\"version\"");
    CHECK_CONTAINS(page.ask("GET", page.base + "api/none"), "HTTP/1.1 404");
    CHECK_CONTAINS(page.ask("PUT", page.base + "api/state"), "HTTP/1.1 405");
}

TEST(does_what_the_page_asks)
{
    Page page;
    CHECK_CONTAINS(page.ask("POST", page.base + "api/settings", R"({"atOnce": 99})"),
                   "HTTP/1.1 400");
    CHECK_CONTAINS(page.ask("POST", page.base + "api/settings", R"({"atOnce": 2})"),
                   "HTTP/1.1 200");
    CHECK_CONTAINS(page.ask("POST", page.base + "api/settings", "{oops"), "this is no JSON");
    const std::string folder = json::quote(text_of(page.package.folder));
    CHECK_CONTAINS(page.ask("POST", page.base + "api/apps/add", "{\"folder\": " + folder + "}"),
                   "TEST00001");
    CHECK_CONTAINS(page.ask("POST", page.base + "api/run",
                            "{\"app\": \"TEST00001\", \"text\": " + json::quote(kBad) + "}"),
                   "HTTP/1.1 200");
    REQUIRE(page.desk.wait(60000));
    const std::string id = page.job()["report"].string_or("");
    const std::string report = page.ask("GET", page.base + "reports/" + id + "/");
    CHECK_CONTAINS(report, "Test App");
    // What an app printed may be anything, and none of it runs in the browser.
    CHECK(!contains(report.substr(0, report.find("\r\n\r\n")), "script-src"));
    CHECK_CONTAINS(page.ask("GET", page.base + "reports/" + id + "/01-Counts-up/failed.png"),
                   "image/png");
    CHECK_CONTAINS(page.ask("GET", page.base + "reports/" + id + "/01-Counts-up/"), "app-1.log");
    CHECK_CONTAINS(page.ask("GET", page.base + "reports/" + id + "/%2e%2e/%2e%2e/settings.json"),
                   "HTTP/1.1 404");
    CHECK_CONTAINS(page.ask("GET", page.base + "api/live/picture"), "no app is open");
}

} // namespace tester::testing
