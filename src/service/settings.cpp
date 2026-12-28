// ORION App Tester - What the tester remembers: its settings, and the apps it knows.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "service/settings.hpp"

#include "base/text.hpp"

namespace tester
{
namespace
{

constexpr const char *kFile = "settings.json";

} // namespace

std::string Settings::text() const
{
    std::string out = std::string("{\n  \"hardware\": \"") + hardware + "\",\n";
    out += format("  \"atOnce\": %d,\n  \"coreSpeed\": %g,\n  \"graphicsSpeed\": %g,\n"
                  "  \"keepReports\": %d,\n",
                  at_once, core_speed, graphics_speed, keep_reports);
    out += "  \"anyps5\": " + json::quote(text_of(engine)) + ",\n  \"apps\": [";
    for (std::size_t i = 0; i < apps.size(); ++i)
        out += std::string(i != 0 ? "," : "") +
               "\n    {\"folder\": " + json::quote(text_of(apps[i].folder)) +
               ", \"tests\": " + json::quote(text_of(apps[i].tests)) + "}";
    return out + (apps.empty() ? "]\n}\n" : "\n  ]\n}\n");
}

bool Settings::take(const json::Value &values, std::string *error)
{
    const std::string kind = values["hardware"].string_or(hardware);
    const double tests = values["atOnce"].number_or(at_once);
    const double core = values["coreSpeed"].number_or(core_speed);
    const double graphics = values["graphicsSpeed"].number_or(graphics_speed);
    const double keep = values["keepReports"].number_or(keep_reports);
    const fs::path build = path_of(values["anyps5"].string_or(text_of(engine)));
    if (!is_hardware(kind))
        *error = std::string("the hardware is ") + kHardwareNames;
    else if (!(tests >= 1 && tests <= kMostAtOnce))
        *error = format("from 1 to %d tests can run at once", kMostAtOnce);
    else if (!(core >= 0 && core <= 20) || !(graphics >= 0 && graphics <= 20))
        *error = "a speed next to a PS5's is a number up to 20, or 0 to find out";
    else if (!(keep >= 1 && keep <= 1000))
        *error = "from 1 to 1000 reports can be kept";
    else if (!build.empty() && !build.is_absolute())
        *error = "the AnyPS5 build needs its whole path";
    else
    {
        hardware = kind;
        at_once = static_cast<int>(tests);
        core_speed = core;
        graphics_speed = graphics;
        keep_reports = static_cast<int>(keep);
        engine = build;
        if (values["apps"].is_array())
        {
            apps.clear();
            for (const json::Value &app : values["apps"].elements())
                if (const std::string folder = app["folder"].string_or(""); !folder.empty())
                    apps.push_back({path_of(folder), path_of(app["tests"].string_or(""))});
        }
        return true;
    }
    return false;
}

bool load_settings(const Home &home, Settings *settings, std::string *error)
{
    std::error_code code;
    std::string text;
    json::Value values;
    const fs::path file = home.root / kFile;
    if (!fs::exists(file, code))
        return true;
    if (read_file(file, &text, error) && json::parse(text, &values, error) &&
        settings->take(values, error))
        return true;
    *error = text_of(file) + " cannot be used: " + *error;
    return false;
}

bool save_settings(const Home &home, const Settings &settings, std::string *error)
{
    return make_home(home, error) && write_file(home.root / kFile, settings.text(), error);
}

Hardware hardware_for(const Settings &settings, const std::string &hardware)
{
    Hardware out;
    out.console = console_called(hardware);
    out.pc = look_at_pc();
    if (settings.core_speed > 0.0)
    {
        out.pc.per_clock = settings.core_speed * kConsoles[0].gigahertz / out.pc.gigahertz;
        out.pc.cpu_known = true;
    }
    if (settings.graphics_speed > 0.0)
    {
        out.pc.gpu_speed = settings.graphics_speed;
        out.pc.gpu_set = true;
    }
    return out;
}

} // namespace tester
