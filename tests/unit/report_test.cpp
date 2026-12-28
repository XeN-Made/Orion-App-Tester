// ORION App Tester - Tests: the results as a page, as JSON and as text.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test.hpp"

#include "base/json.hpp"
#include "report/report.hpp"

namespace tester::testing
{
namespace
{

RunResult example()
{
    RunResult run;
    run.app.name = "Tom & Jerry's <App>";
    run.app.title_id = "TEST00001";
    run.app.version = "01.020.000";
    run.when = "2026-12-25 18:04";
    run.took = 65000;
    run.pc = "Windows 11, Some CPU, Some GPU";
    run.engine = "v0.1.6";
    TestResult good;
    good.name = "Works well";
    good.file = "tests/a.ps5test";
    good.line = 3;
    good.passed = true;
    good.took = 4200;
    good.folder = "01-Works-well";
    good.steps = {{"start", 4, Outcome::passed, 100, 3600, ""},
                  {"picture Library", 5, Outcome::passed, 3700, 200, ""}};
    good.pictures = {{"Library", "01-Works-well/Library.png", 3900, false}};
    TestResult bad;
    bad.name = "Falls over";
    bad.file = "C:/Users/me/tests/a.ps5test";
    bad.line = 9;
    bad.took = 1000;
    bad.folder = "02-Falls-over";
    bad.why = "line 11: press cross: The app ended with an error (code 0x86)";
    bad.steps = {
        {"start", 10, Outcome::passed, 0, 900, ""},
        {"press cross", 11, Outcome::failed, 900, 100, "The app ended with an error (code 0x86)"},
        {"wait 1s", 12, Outcome::skipped, 0, 0, ""}};
    bad.events = {{0, Kind::app, "The app starts"},
                  {1000, Kind::crash, "The app ended with an error (code 0x86)"}};
    bad.missing = {"sceVideoOutOpen"};
    bad.last_output = "terminate called: \"<oops>\"\n";
    run.tests = {good, bad};
    return run;
}

} // namespace

TEST(writes_a_page_a_person_can_read)
{
    TempFolder temp;
    std::string error;
    std::string page;
    REQUIRE_MESSAGE(write_report(example(), temp / "report", &error), error);
    REQUIRE(read_file(temp / "report/index.html", &page));
    CHECK_CONTAINS(page, "<title>Tom &amp; Jerry&#39;s &lt;App&gt;: failed</title>");
    CHECK(page.find("<App>") == std::string::npos && page.find("<oops>") == std::string::npos);
    CHECK_CONTAINS(page, "1 of 2 tests passed");
    CHECK(page.find("Falls over") < page.find("Works well")); // what needs a look comes first
    CHECK_CONTAINS(page, "src=\"01-Works-well/Library.png\"");
    CHECK_CONTAINS(page, "sceVideoOutOpen");
    CHECK_CONTAINS(page, "What this does not tell you");
    CHECK(page.find("C:/Users/me") ==
          std::string::npos); // no folders of ours in what may be shown to others
}

TEST(writes_results_other_programs_can_read)
{
    TempFolder temp;
    std::string error;
    std::string text;
    json::Value results;
    REQUIRE(write_report(example(), temp / "report", &error) &&
            read_file(temp / "report/results.json", &text));
    REQUIRE_MESSAGE(json::parse(text, &results, &error), error);
    CHECK(!results["passed"].bool_or(true));
    CHECK_EQUAL(results["name"].string_or(""), "Tom & Jerry's <App>");
    CHECK_EQUAL(results["titleId"].string_or(""), "TEST00001");
    CHECK_EQUAL(results["anyps5"].string_or(""), "v0.1.6");
    REQUIRE(results["tests"].size() == 2);
    const json::Value &bad = results["tests"][1];
    CHECK(!bad["passed"].bool_or(true));
    CHECK_EQUAL(bad["file"].string_or(""), "a.ps5test"); // without the folder here too
    CHECK_EQUAL(bad["line"].number_or(0), 9.0);
    CHECK_EQUAL(bad["steps"][1]["outcome"].string_or(""), "failed");
    CHECK_EQUAL(bad["steps"][2]["outcome"].string_or(""), "skipped");
    CHECK_EQUAL(bad["events"][1]["kind"].string_or(""), "crash");
    CHECK_EQUAL(bad["missing"][0].string_or(""), "sceVideoOutOpen");
    CHECK_EQUAL(results["tests"][0]["pictures"][0]["file"].string_or(""),
                "01-Works-well/Library.png");
}

TEST(says_it_in_a_few_lines)
{
    RunResult run = example();
    CHECK_EQUAL(report_text(run),
                "  passed  Works well (4.2 s)\n"
                "  FAILED  Falls over (1.0 s)\n"
                "          line 11: press cross: The app ended with an error (code 0x86)\n"
                "\n"
                "Failed: 1 of 2 tests passed\n");
    run.tests.pop_back();
    CHECK(run.passed());
    CHECK_CONTAINS(report_text(run), "Passed: 1 of 1 test passed\n");
    // Stopped half way, it has not passed, whatever its tests say until then.
    run.planned = 3;
    CHECK(!run.passed());
    CHECK_CONTAINS(report_text(run), "Not finished: 1 of 3 tests passed; 2 did not run\n");
    run.planned = 1;
    // Nor with a package that a console would not take.
    run.findings = {{Weight::note, "A note", "of no weight"},
                    {Weight::problem, "eboot.bin is not signed", "It is a plain ELF file."}};
    CHECK(!run.passed());
    CHECK_CONTAINS(report_text(run), "problem eboot.bin is not signed");
    CHECK_CONTAINS(report_text(run), "Failed: 1 of 1 test passed; 1 problem in the package\n");
    CHECK(report_text(run).find("A note") == std::string::npos);
}

} // namespace tester::testing
