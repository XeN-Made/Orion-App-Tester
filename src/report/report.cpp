// ORION App Tester - The results of a run: a page to read, and a file for other programs.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "report/report.hpp"

#include "base/json.hpp"
#include "base/text.hpp"

#include <algorithm>

namespace tester
{
namespace
{

constexpr const char *kStyle = R"css(
:root {
  color-scheme: light dark;
  --page: #f6f7f9; --card: #ffffff; --line: #dfe3e8; --text: #171b21; --soft: #5a6472;
  --good: #14743c; --good-back: #e3f4e9; --bad: #b3261e; --bad-back: #fce9e7; --warn: #8a5300; --warn-back: #fdf0da;
}
@media (prefers-color-scheme: dark) {
  :root {
    --page: #101318; --card: #191d24; --line: #2c323c; --text: #e8ebf0; --soft: #9aa5b4;
    --good: #6fd598; --good-back: #14301f; --bad: #ff9a91; --bad-back: #3b1a18; --warn: #f3c06b; --warn-back: #35270f;
  }
}
* { box-sizing: border-box; }
body { margin: 0; background: var(--page); color: var(--text); font: 16px/1.5 system-ui, "Segoe UI", Roboto, sans-serif; }
main { max-width: 1040px; margin: 0 auto; padding: 40px 24px 80px; }
h1 { font-size: 28px; line-height: 1.2; margin: 0 0 4px; }
h2 { font-size: 20px; margin: 44px 0 12px; }
h3 { font-size: 15px; margin: 24px 0 8px; }
p { margin: 0 0 12px; max-width: 72ch; }
a { color: inherit; }
.soft { color: var(--soft); }
.verdict { display: flex; gap: 16px 28px; align-items: baseline; flex-wrap: wrap; margin: 28px 0 0; padding: 20px 24px; border-radius: 12px; }
.verdict strong { font-size: 24px; }
.verdict.good { background: var(--good-back); color: var(--good); }
.verdict.bad { background: var(--bad-back); color: var(--bad); }
.card { background: var(--card); border: 1px solid var(--line); border-radius: 12px; margin: 0 0 12px; overflow: hidden; }
.card > summary { display: flex; gap: 14px; align-items: baseline; padding: 14px 18px; cursor: pointer; list-style: none; }
.card > summary::-webkit-details-marker { display: none; }
.card > summary:hover .name { text-decoration: underline; }
.card > summary .name { font-weight: 600; flex: 1; }
.card > div { border-top: 1px solid var(--line); padding: 16px 18px 20px; }
.tag { font-size: 13px; font-weight: 600; padding: 2px 10px; border-radius: 99px; white-space: nowrap; }
.tag.passed { background: var(--good-back); color: var(--good); }
.tag.failed, .tag.problem { background: var(--bad-back); color: var(--bad); }
.tag.warning, .tag.careful { background: var(--warn-back); color: var(--warn); }
.tag.danger { background: var(--bad-back); color: var(--bad); }
.verdict.careful { background: var(--warn-back); color: var(--warn); }
.tag.skipped, .tag.note { background: var(--page); color: var(--soft); }
.why { background: var(--bad-back); color: var(--bad); border-radius: 8px; padding: 10px 14px; margin: 0 0 16px; overflow-wrap: anywhere; }
table { border-collapse: collapse; width: 100%; font-size: 14px; }
td { padding: 6px 12px 6px 0; vertical-align: top; border-top: 1px solid var(--line); overflow-wrap: anywhere; }
tr:first-child td { border-top: 0; }
td.time { white-space: nowrap; color: var(--soft); font-variant-numeric: tabular-nums; width: 1%; }
td.kind { white-space: nowrap; width: 1%; }
td code { font: 13px/1.5 ui-monospace, "Cascadia Mono", Consolas, monospace; }
tr.failed td { color: var(--bad); }
tr.skipped td { color: var(--soft); }
.pictures { display: grid; grid-template-columns: repeat(auto-fill, minmax(290px, 1fr)); gap: 14px; }
.pictures figure { margin: 0; }
.pictures img { width: 100%; height: auto; display: block; border-radius: 8px; border: 1px solid var(--line); }
.pictures figcaption { font-size: 13px; color: var(--soft); margin-top: 4px; }
.finding { padding: 14px 18px; border-top: 1px solid var(--line); display: flex; gap: 14px; align-items: baseline; }
.finding:first-child { border-top: 0; }
.finding p { margin: 2px 0 0; font-size: 14px; }
pre { margin: 10px 0 0; padding: 12px 14px; border-radius: 8px; background: var(--page); font: 12.5px/1.5 ui-monospace, "Cascadia Mono", Consolas, monospace; white-space: pre-wrap; overflow-wrap: anywhere; }
details.more { margin-top: 18px; }
details.more > summary { cursor: pointer; font-size: 14px; font-weight: 600; }
ul { margin: 0; padding-left: 20px; }
li { margin: 4px 0; max-width: 72ch; }
)css";

const char *name_of_outcome(Outcome outcome)
{
    return outcome == Outcome::passed   ? "passed"
           : outcome == Outcome::failed ? "failed"
                                        : "skipped";
}

std::string seconds(std::int64_t milliseconds)
{
    return format("%.1f s", static_cast<double>(milliseconds) / 1000.0);
}

std::string places_of(const SafetyFinding &finding)
{
    constexpr std::size_t kMost = 12;
    std::string out;
    for (std::size_t i = 0; i < finding.where.size() && i < kMost; ++i)
        out += (out.empty() ? "" : ", ") + finding.where[i];
    return finding.where.size() > kMost
               ? out + format(" and %zu more", finding.where.size() - kMost)
               : out;
}

std::string tag(const std::string &name)
{
    return "<span class=\"tag " + name + "\">" + name + "</span>";
}

std::size_t passed_tests(const RunResult &run)
{
    return static_cast<std::size_t>(std::count_if(
        run.tests.begin(), run.tests.end(), [](const TestResult &test) { return test.passed; }));
}

std::size_t problems(const RunResult &run)
{
    return static_cast<std::size_t>(std::count_if(run.findings.begin(), run.findings.end(),
                                                  [](const Finding &finding)
                                                  { return finding.weight == Weight::problem; }));
}

std::string word_for(const RunResult &run)
{
    return run.passed() ? "Passed" : run.finished() ? "Failed" : "Not finished";
}

std::string verdict(const RunResult &run)
{
    const std::size_t all = std::max(run.planned, run.tests.size());
    std::string text =
        format("%zu of %zu test%s passed", passed_tests(run), all, all == 1 ? "" : "s");
    if (!run.finished())
        text += format("; %zu did not run", all - run.tests.size());
    if (const std::size_t count = problems(run); count != 0)
        text += format("; %zu problem%s in the package", count, count == 1 ? "" : "s");
    return text;
}

// Only the file's name: a report may be shown to others, whom our folders do not concern.
std::string file_of(const TestResult &test)
{
    return text_of(path_of(test.file).filename());
}

std::string percent(double part)
{
    return format("%.0f %%", part * 100.0);
}

// The figures in words, for the page and for a terminal.
std::vector<std::pair<std::string, std::string>> figures(const Measured &measured)
{
    std::vector<std::pair<std::string, std::string>> out;
    if (!measured.any())
        return out;
    out.emplace_back("Pictures", format("%.1f a second", measured.speed()) +
                                     (measured.slowest > 0.0
                                          ? format("; %.1f in the slowest second", measured.slowest)
                                          : std::string()));
    if (measured.cores > 0.0)
        out.emplace_back("Processor",
                         "the busiest thread " + percent(measured.busiest) +
                             format(" of a core, all together %.1f cores", measured.cores));
    if (measured.graphics >= 0.0)
        out.emplace_back("Graphics", percent(measured.graphics) + " busy");
    if (measured.memory != 0)
        out.emplace_back("Memory", show_size(measured.memory) +
                                       (measured.graphics_memory != 0
                                            ? " and " + show_size(measured.graphics_memory) +
                                                  " on the graphics card"
                                            : std::string()) +
                                       ", with AnyPS5's own");
    if (measured.ran < 0.999)
        out.emplace_back("Slowed", "it ran " + percent(measured.ran) +
                                       " of the time, to be as fast as on a PS5's processor");
    return out;
}

std::string speed_page(const TestResult &test)
{
    const auto rows = figures(test.measured);
    if (rows.empty())
        return "";
    std::string out = "<h3>Speed and load</h3>\n";
    if (test.judgement.kind != Judgement::Kind::unknown)
        out += "<p><strong>" + html_escape(test.judgement.text) + "</strong></p>\n";
    out += "<table>\n";
    for (const auto &[name, text] : rows)
        out += "<tr><td class=\"kind\">" + name + "</td><td>" + html_escape(text) + "</td></tr>\n";
    out += "</table>\n";
    for (const std::string &note : test.judgement.notes)
        out += "<p class=\"soft\" style=\"margin:8px 0 0\">" + html_escape(note) + "</p>\n";
    return out;
}

std::string test_page(const TestResult &test)
{
    std::string out =
        std::string("<details class=\"card\"") + (test.passed ? "" : " open") + "><summary>" +
        tag(test.passed ? "passed" : "failed") + "<span class=\"name\">" + html_escape(test.name) +
        "</span><span class=\"soft\">" + seconds(test.took) + "</span></summary><div>\n";
    if (!test.passed)
        out += "<p class=\"why\">" + html_escape(test.why) + "</p>\n";
    out += "<table>\n";
    for (const StepResult &step : test.steps)
    {
        const std::string outcome = name_of_outcome(step.outcome);
        out += "<tr class=\"" + outcome + "\"><td class=\"time\">" +
               (step.outcome == Outcome::skipped ? "" : seconds(step.at)) +
               "</td><td class=\"kind\">" + outcome + "</td><td><code>" + html_escape(step.text) +
               "</code>" + (step.message.empty() ? "" : "<br>" + html_escape(step.message)) +
               "</td></tr>\n";
    }
    out += "</table>\n";
    if (!test.pictures.empty())
    {
        out += "<h3>Pictures</h3><div class=\"pictures\">\n";
        for (const PictureResult &picture : test.pictures)
            out += "<figure><a href=\"" + html_escape(picture.file) +
                   "\"><img loading=\"lazy\" src=\"" + html_escape(picture.file) + "\" alt=\"" +
                   html_escape(picture.name) + "\"></a><figcaption>" + html_escape(picture.name) +
                   ", after " + seconds(picture.at) + "</figcaption></figure>\n";
        out += "</div>\n";
    }
    out += speed_page(test);
    if (!test.missing.empty())
    {
        out += "<h3>Functions the app called and AnyPS5 does not have</h3><p>";
        for (std::size_t i = 0; i < test.missing.size(); ++i)
            out += (i != 0 ? ", " : "") + html_escape(test.missing[i]);
        out += "</p>\n";
    }
    if (!test.last_output.empty())
        out += "<details class=\"more\"><summary>The last lines the app printed</summary><pre>" +
               html_escape(test.last_output) + "</pre></details>\n";
    out += "<details class=\"more\"><summary>Everything that happened</summary><table>\n";
    for (const Event &event : test.events)
        out += "<tr" + std::string(event.kind == Kind::crash ? " class=\"failed\"" : "") +
               "><td class=\"time\">" + seconds(event.at) + "</td><td class=\"kind\">" +
               name_of(event.kind) + "</td><td>" + html_escape(event.text) + "</td></tr>\n";
    out += "</table></details>\n<p class=\"soft\" style=\"margin-top:16px\">" +
           html_escape(file_of(test)) + format(", line %d. ", test.line) + "<a href=\"" +
           html_escape(test.folder) + "/\">" +
           (test.passed ? "Logs and pictures of this test"
                        : "Logs, pictures and the console's files after this test") +
           "</a></p></div></details>\n";
    return out;
}

// What the app could do to a console, in words of its own: it can pass and be dangerous.
std::string safety_page(const RunResult &run)
{
    if (!run.safety.looked)
        return {};
    const Risk risk = run.safety.risk();
    std::string out = run.only_safety ? "" : "<h2>What it could do to a console</h2>\n";
    out += std::string("<div class=\"verdict ") +
           (risk == Risk::danger    ? "bad"
            : risk == Risk::careful ? "careful"
                                    : "good") +
           "\" style=\"margin:0 0 14px\"><strong>" + run.safety.headline() + "</strong><span>" +
           run.safety.advice() + "</span></div>\n";
    if (!run.safety.findings.empty())
    {
        out += "<div class=\"card\">\n";
        for (const SafetyFinding &finding : run.safety.findings)
        {
            out += "<div class=\"finding\">" + tag(name_of(finding.risk)) + "<div><strong>" +
                   html_escape(finding.title) + "</strong><p class=\"soft\">" +
                   html_escape(finding.detail) + "</p>";
            if (!finding.where.empty())
                out += "<p class=\"soft\" style=\"overflow-wrap:anywhere\">Where: " +
                       html_escape(places_of(finding)) + "</p>";
            out += "</div></div>\n";
        }
        out += "</div>\n";
    }
    return out + "<p class=\"soft\">" + html_escape(safety_limits()) + "</p>\n";
}

std::string firmware_page(const Firmware &firmware)
{
    if (!firmware.looked)
        return {};
    std::string out = "<h2>Firmware</h2>\n<div class=\"card\"><strong>" +
                      html_escape(firmware.headline()) + "</strong>\n";
    for (const std::string &detail : firmware.details())
        out +=
            "<p class=\"soft\" style=\"overflow-wrap:anywhere\">" + html_escape(detail) + "</p>\n";
    return out + "</div>\n";
}

std::string page(const RunResult &run)
{
    const std::string name = html_escape(run.app.name);
    std::string out = "<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"><meta "
                      "name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                      "<title>" +
                      name + ": " + lower(run.only_safety ? "is it safe?" : word_for(run)) +
                      "</title><style>" + kStyle + "</style></head><body><main>\n";
    out += "<h1>" + name + "</h1><p class=\"soft\">" + html_escape(run.app.title_id) +
           (run.app.version.empty() ? "" : ", version " + html_escape(run.app.version)) +
           (run.only_safety ? ". Read, not run, " : ". Tested ") + html_escape(run.when) +
           (run.pc.empty() ? "" : " on " + html_escape(run.pc)) + ".</p>\n";
    if (run.hardware.console != nullptr)
        out += "<p class=\"soft\">Like a " + std::string(run.hardware.console->name) + ": " +
               html_escape(profile_text(run.hardware)) + "</p>\n";
    if (run.only_safety)
        return out + safety_page(run) + firmware_page(run.firmware) +
               "<p class=\"soft\" style=\"margin-top:40px\">ORION App Tester " PS5TEST_VERSION
               ".</p></main></body></html>\n";
    out += std::string("<div class=\"verdict ") + (run.passed() ? "good" : "bad") + "\"><strong>" +
           word_for(run) + "</strong><span>" + html_escape(verdict(run)) + "</span><span>" +
           show_duration(run.took) +
           (run.at_once > 1 ? format(", %d tests at once", run.at_once) : std::string()) +
           "</span></div>\n";
    if (!run.tests.empty())
        out += "<h2>Tests</h2>\n";
    for (const bool good : {false, true}) // what needs a look comes first
        for (const TestResult &test : run.tests)
            if (test.passed == good)
                out += test_page(test);
    if (!run.findings.empty())
    {
        out += "<h2>The package, looked at without running it</h2><div class=\"card\">\n";
        for (const Finding &finding : run.findings)
            out += "<div class=\"finding\">" + tag(name_of(finding.weight)) + "<div><strong>" +
                   html_escape(finding.title) + "</strong><p class=\"soft\">" +
                   html_escape(finding.detail) + "</p></div></div>\n";
        out += "</div>\n";
    }
    out += safety_page(run) + firmware_page(run.firmware);
    out += "<h2>What this does not tell you</h2><p>These tests ran on a PC, not on a console. A "
           "pass here means that the app does what its tests say "
           "with stand-ins for the console. Still to be checked on a real one:</p><ul>"
           "<li>" +
           std::string(
               run.hardware.console != nullptr
                   ? "Its real speed. The app ran as on a PS5's processor and the rest was "
                     "worked out, which is an estimate: a console's memory, graphics and drive "
                     "work differently, and AnyPS5 takes time that a console does not."
                   : "Its speed and its memory use. These figures are from this PC at its own "
                     "speed; the PS5 profile comes closer.") +
           "</li>"
           "<li>What a console refuses an app: its sandbox, its rights, its limits. The tester "
           "knows some of these rules, listed above when they apply.</li>"
           "<li>Installing packages, and starting real games: the games in these tests are "
           "stand-ins.</li>"
           "<li>Sound by ear, vibration, and how the controller feels.</li></ul>\n";
    out += std::string("<p class=\"soft\" style=\"margin-top:40px\">ORION App Tester ") +
           PS5TEST_VERSION +
           (run.engine.empty() ? "" : ", with AnyPS5 " + html_escape(run.engine)) +
           ".</p></main></body></html>\n";
    return out;
}

std::string measured_json(const Measured &measured)
{
    if (!measured.any())
        return "null";
    return format("{\"fps\": %.2f, \"slowestFps\": %.2f, \"seconds\": %.1f, "
                  "\"busiestThread\": %.3f, \"cores\": %.2f, \"graphics\": %.3f, "
                  "\"memory\": %llu, \"graphicsMemory\": %llu, \"ran\": %.3f}",
                  measured.speed(), measured.slowest, measured.seconds, measured.busiest,
                  measured.cores, measured.graphics,
                  static_cast<unsigned long long>(measured.memory),
                  static_cast<unsigned long long>(measured.graphics_memory), measured.ran);
}

std::string json_list(const std::vector<std::string> &items, const char *indent)
{
    std::string out = "[";
    for (std::size_t i = 0; i < items.size(); ++i)
        out += (i != 0 ? ",\n" : "\n") + std::string(indent) + "  " + items[i];
    return out + (items.empty() ? "]" : "\n" + std::string(indent) + "]");
}

std::string json_text(const RunResult &run)
{
    const auto text = [](const std::string &value) { return json::quote(value); };
    const auto number = [](std::int64_t value) { return std::to_string(value); };
    const auto yes = [](bool value) { return std::string(value ? "true" : "false"); };
    std::vector<std::string> tests;
    for (const TestResult &test : run.tests)
    {
        std::vector<std::string> steps;
        for (const StepResult &step : test.steps)
            steps.push_back("{\"line\": " + number(step.line) + ", \"step\": " + text(step.text) +
                            ", \"outcome\": \"" + name_of_outcome(step.outcome) +
                            "\", \"at\": " + number(step.at) + ", \"took\": " + number(step.took) +
                            ", \"message\": " + text(step.message) + "}");
        std::vector<std::string> events;
        for (const Event &event : test.events)
            events.push_back("{\"at\": " + number(event.at) + ", \"kind\": \"" +
                             name_of(event.kind) + "\", \"text\": " + text(event.text) + "}");
        std::vector<std::string> pictures;
        for (const PictureResult &picture : test.pictures)
            pictures.push_back("{\"name\": " + text(picture.name) + ", \"file\": " +
                               text(picture.file) + ", \"at\": " + number(picture.at) + "}");
        std::vector<std::string> missing;
        for (const std::string &name : test.missing)
            missing.push_back(text(name));
        std::vector<std::string> notes;
        for (const std::string &note : test.judgement.notes)
            notes.push_back(text(note));
        tests.push_back(
            "{\n      \"name\": " + text(test.name) + ",\n      \"file\": " + text(file_of(test)) +
            ",\n      \"line\": " + number(test.line) + ",\n      \"passed\": " + yes(test.passed) +
            ",\n      \"took\": " + number(test.took) + ",\n      \"why\": " + text(test.why) +
            ",\n      \"folder\": " + text(test.folder) + ",\n      \"steps\": " +
            json_list(steps, "      ") + ",\n      \"pictures\": " + json_list(pictures, "      ") +
            ",\n      \"missing\": " + json_list(missing, "      ") + ",\n      \"measured\": " +
            measured_json(test.measured) + ",\n      \"onPs5\": {\"verdict\": \"" +
            name_of(test.judgement.kind) + "\", \"text\": " + text(test.judgement.text) +
            ", \"notes\": " + json_list(notes, "      ") + "}" +
            ",\n      \"events\": " + json_list(events, "      ") + "\n    }");
    }
    std::vector<std::string> findings;
    for (const Finding &finding : run.findings)
        findings.push_back("{\"weight\": \"" + std::string(name_of(finding.weight)) +
                           "\", \"title\": " + text(finding.title) +
                           ", \"detail\": " + text(finding.detail) + "}");
    std::vector<std::string> risks;
    for (const SafetyFinding &finding : run.safety.findings)
    {
        std::vector<std::string> where;
        for (const std::string &place : finding.where)
            where.push_back(text(place));
        risks.push_back("{\"risk\": \"" + std::string(name_of(finding.risk)) + "\", \"title\": " +
                        text(finding.title) + ", \"detail\": " + text(finding.detail) +
                        ", \"where\": " + json_list(where, "    ") + "}");
    }
    const std::string safety = run.safety.looked
                                   ? "{\"risk\": \"" + std::string(name_of(run.safety.risk())) +
                                         "\", \"headline\": " + text(run.safety.headline()) +
                                         ", \"advice\": " + text(run.safety.advice()) +
                                         ", \"limits\": " + text(safety_limits()) +
                                         ", \"findings\": " + json_list(risks, "  ") + "}"
                                   : "null";
    std::vector<std::string> firmware;
    for (const std::string &detail : run.firmware.details())
        firmware.push_back(text(detail));
    const auto version = [&](std::uint32_t one)
    { return text(one == 0 ? "" : show_firmware(one)); };
    const std::string made_for = run.firmware.looked
                                     ? "{\"headline\": " + text(run.firmware.headline()) +
                                           ", \"lowest\": " + version(run.firmware.lowest()) +
                                           ", \"highest\": " + version(run.firmware.highest()) +
                                           ", \"details\": " + json_list(firmware, "  ") + "}"
                                     : "null";
    return "{\n  \"tester\": \"" PS5TEST_VERSION "\",\n  \"anyps5\": " + text(run.engine) +
           ",\n  \"titleId\": " + text(run.app.title_id) + ",\n  \"name\": " + text(run.app.name) +
           ",\n  \"version\": " + text(run.app.version) + ",\n  \"when\": " + text(run.when) +
           ",\n  \"pc\": " + text(run.pc) + ",\n  \"took\": " + number(run.took) +
           ",\n  \"hardware\": \"" + run.hardware.id() + "\"" +
           ",\n  \"atOnce\": " + number(run.at_once) + ",\n  \"passed\": " + yes(run.passed()) +
           ",\n  \"unfinished\": " + yes(!run.finished()) +
           ",\n  \"onlySafety\": " + yes(run.only_safety) + ",\n  \"safety\": " + safety +
           ",\n  \"firmware\": " + made_for + ",\n  \"package\": " + json_list(findings, "  ") +
           ",\n  \"tests\": " + json_list(tests, "  ") + "\n}\n";
}

} // namespace

bool RunResult::finished() const
{
    return tests.size() >= planned;
}

bool RunResult::passed() const
{
    return finished() && problems(*this) == 0 && passed_tests(*this) == tests.size();
}

std::string profile_text(const Hardware &hardware)
{
    if (hardware.console == nullptr)
        return "all this PC has.";
    const std::string name = std::string("a ") + hardware.console->name;
    const double speed = hardware.core_speed();
    const double graphics = hardware.graphics_speed();
    std::string out = format("%d cores at the speed of ", kConsoleCores) + name + "'s";
    if (hardware.pc.cores < kConsoleCores)
        out = format("this PC has only %d cores, ", hardware.pc.cores) + name +
              format(" has %d", kConsoleCores);
    if (speed < 0.95)
        out += format(". One of this PC's cores does only %.0f %% of what ", speed * 100) + name +
               "'s does";
    else if (speed > 1.0)
        out += format(" (this PC's are %.1f times as fast and were slowed down)", speed);
    return out + (graphics > 0.0
                      ? format(". Its graphics are about %.1f times as fast as ", graphics) + name +
                            "'s, by an estimate."
                      : ". How fast its graphics are next to " + name + "'s is not known.");
}

std::string result_text(const TestResult &test)
{
    const std::string out = std::string(test.passed ? "  passed  " : "  FAILED  ") + test.name +
                            " (" + show_duration(test.took) + ")";
    std::string more = test.passed ? "" : test.why;
    if (test.judgement.kind != Judgement::Kind::unknown)
        more += (more.empty() ? "" : "\n") + test.judgement.text;
    return more.empty() ? out : out + "\n          " + replace_all(more, "\n", "\n          ");
}

std::string safety_text(const Safety &safety)
{
    std::string out = safety.headline() + ". " + safety.advice() + "\n";
    for (const SafetyFinding &finding : safety.findings)
        out += "\n" + std::string(name_of(finding.risk)) + ": " + finding.title + "\n    " +
               finding.detail + "\n" +
               (finding.where.empty() ? "" : "    Where: " + places_of(finding) + "\n");
    return out + "\n" + safety_limits() + "\n";
}

std::string report_text(const RunResult &run)
{
    if (run.only_safety)
    {
        std::string text = safety_text(run.safety) + "\n" + run.firmware.headline() + "\n";
        for (const std::string &detail : run.firmware.details())
            text += "    " + detail + "\n";
        return text;
    }
    std::string out;
    for (const TestResult &test : run.tests)
        out += result_text(test) + "\n";
    for (const Finding &finding : run.findings)
        if (finding.weight != Weight::note)
            out += "  " + std::string(name_of(finding.weight)) + " " + finding.title +
                   "\n          " + finding.detail + "\n";
    if (run.safety.risk() >= Risk::careful)
        out += "  On a console: " + lower(run.safety.headline().substr(0, 1)) +
               run.safety.headline().substr(1) + ". The report says how.\n";
    return out + "\n" + word_for(run) + ": " + verdict(run) + "\n";
}

bool write_report(const RunResult &run, const fs::path &folder, std::string *error)
{
    return write_file(folder / "index.html", page(run), error) &&
           write_file(folder / "results.json", json_text(run), error) &&
           write_file(folder / "results.txt",
                      run.app.name + " (" + run.app.title_id + "), " + run.when + "\n\n" +
                          report_text(run),
                      error);
}

} // namespace tester
