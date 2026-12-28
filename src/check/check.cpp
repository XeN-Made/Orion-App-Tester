// ORION App Tester - What can be told about an app without running it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "check/check.hpp"

#include "base/json.hpp"
#include "base/text.hpp"
#include "check/nid.hpp"
#include "elf/elf.hpp"
#include "helper/world.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace tester
{
namespace
{

struct Trap
{
    const char *function;
    const char *happens; // on a console, in an app without extra rights
};

// Functions that work here and not, or not so, on a console.
constexpr Trap kTraps[] = {
    {"readdir",
     "On a console it finds nothing. getdents lists a folder, with a buffer of at least 64 KiB."},
    {"statfs", "A console refuses it to an app in its sandbox (EPERM)."},
    {"chmod",
     "A console refuses it to an app in its sandbox. fchmod on a file the app has opened works."},
};

// The library the payload SDK ties some functions to, which an app does not load, and all it
// ties to that one alone.
constexpr const char *kNotLoaded = "libScePosixForWebKit";
constexpr const char *kTiedToIt[] = {"arc4random",
                                     "arc4random_buf",
                                     "clock_gettime_np",
                                     "fnmatch",
                                     "freeaddrinfo",
                                     "gai_strerror",
                                     "getaddrinfo",
                                     "getenv_np",
                                     "gethostbyname",
                                     "gethostbyname_r",
                                     "getnameinfo",
                                     "getservbyname",
                                     "isatty",
                                     "mkstemp",
                                     "mmap_np",
                                     "msetname",
                                     "pthread_setname_np",
                                     "pthread_setschedparam_np",
                                     "setenv_np",
                                     "strcasestr",
                                     "sysinfo"};
constexpr const char *kEnds = "exit";
constexpr const char *kEndsWell = "sceSystemServiceLoadExec";

class Checker
{
  public:
    explicit Checker(const Package &package) : package_(package)
    {
    }

    std::vector<Finding> all(const fs::path &imports)
    {
        program();
        param();
        pictures_and_sound();
        functions(imports);
        helpers();
        std::stable_sort(found_.begin(), found_.end(),
                         [](const Finding &a, const Finding &b) { return a.weight < b.weight; });
        return std::move(found_);
    }

  private:
    void add(Weight weight, std::string title, std::string detail)
    {
        found_.push_back({weight, std::move(title), std::move(detail)});
    }

    void program()
    {
        std::string bytes;
        std::string error;
        if (!read_file(package_.folder / "eboot.bin", &bytes, &error))
        {
            add(Weight::problem, "eboot.bin cannot be read", error);
            return;
        }
        std::string plain = bytes;
        if (elf::is_elf(bytes))
            add(Weight::problem, "eboot.bin is not signed",
                "It is a plain ELF file. A console starts only the signed form (fSELF); the tester "
                "runs both.");
        else if (!elf::unwrap_self(bytes, &plain, &error))
        {
            add(Weight::problem, "eboot.bin cannot be read as a PS5 program", error);
            return;
        }
        elf::File file;
        if (!file.parse(std::move(plain), &error))
        {
            add(Weight::problem, "eboot.bin has a broken program in it", error);
            return;
        }
        for (const elf::Segment &segment : file.segments)
            if (segment.type == elf::kLoad && segment.memory_size != 0 &&
                segment.offset % 0x4000 != segment.address % 0x4000)
            {
                add(Weight::problem, "eboot.bin has a part that is not where a console wants it",
                    format("The segment at address 0x%llx begins at 0x%llx in the file. Both must "
                           "leave the same rest when divided by "
                           "0x4000, or the console does not start the app (0x80aa001a).",
                           static_cast<unsigned long long>(segment.address),
                           static_cast<unsigned long long>(segment.offset)));
                break;
            }
    }

    void param()
    {
        std::string text;
        json::Value param;
        if (!read_file(package_.folder / "sce_sys" / "param.json", &text) ||
            !json::parse(text, &param))
            return; // read_package has told
        const std::string folder = text_of(package_.folder.filename());
        const bool like_an_id =
            folder.size() == 9 && std::all_of(folder.begin(), folder.begin() + 4,
                                              [](char c) { return c >= 'A' && c <= 'Z'; });
        if (like_an_id && folder != package_.title_id)
            add(Weight::warning, "The folder has another title ID than the app",
                "The folder is called " + folder + " and param.json says " + package_.title_id +
                    ".");
        const std::string content = param["contentId"].string_or("");
        if (!content.empty() && !contains(content, package_.title_id))
            add(Weight::warning, "contentId and titleId do not match",
                "param.json has the contentId " + content + " for the title " + package_.title_id +
                    ".");
        if (package_.version.empty())
            add(Weight::warning, "param.json has no contentVersion",
                "A console shows it, and updates are told apart by it.");
        if (title_name(text).empty())
            add(Weight::warning, "param.json has no name for the app",
                "The home screen shows localizedParameters, <language>, titleName.");
    }

    void pictures_and_sound()
    {
        const fs::path folder = package_.folder / "sce_sys";
        std::string icon;
        const auto number = [&](std::size_t at)
        {
            std::uint32_t value = 0;
            for (std::size_t i = 0; i < 4; ++i)
                value = (value << 8) | static_cast<unsigned char>(icon[at + i]);
            return value;
        };
        if (!read_file(folder / "icon0.png", &icon))
            add(Weight::warning, "There is no sce_sys/icon0.png",
                "The home screen shows an empty tile.");
        else if (icon.size() < 24 || !icon.starts_with("\x89PNG") || number(16) != 512 ||
                 number(20) != 512)
            add(Weight::warning, "icon0.png is not a PNG of 512 x 512",
                "The home screen wants exactly that size.");
        std::error_code code;
        if (const auto size = fs::file_size(folder / "snd0.at9", code); !code && size > (2u << 20))
            add(Weight::warning, "snd0.at9 is too large",
                "It has " + show_size(size) + "; the home screen plays music of at most 2 MiB.");
        if (fs::exists(folder / "pic0.dds", code) != fs::exists(folder / "pic1.dds", code))
            add(Weight::warning, "Only one of pic0.dds and pic1.dds is there",
                "The home screen uses both or neither.");
    }

    void functions(const fs::path &imports)
    {
        std::string text;
        json::Value list;
        if (!read_file(imports, &text) || !json::parse(text, &list))
            return;
        std::map<std::string, std::string> names; // of the functions we have something to say about
        for (const char *name : kTiedToIt)
            names[nid_of(name)] = name;
        for (const Trap &trap : kTraps)
            names[nid_of(trap.function)] = trap.function;
        for (const char *name : {kEnds, kEndsWell})
            names[nid_of(name)] = name;
        std::map<std::string, std::string> asked; // name to library
        std::set<std::string> not_loaded;
        for (std::size_t i = 0; i < list.size(); ++i)
        {
            const std::string nid = list[i]["nid"].string_or("");
            const std::string library = list[i]["library"].string_or("");
            const auto name = names.find(nid.substr(0, nid.find('#')));
            if (name != names.end())
                asked[name->second] = library;
            if (contains(library, kNotLoaded))
                not_loaded.insert(name != names.end() ? name->second
                                                      : nid.substr(0, nid.find('#')));
        }
        if (!not_loaded.empty())
        {
            std::string all;
            for (const std::string &name : not_loaded)
                all += (all.empty() ? "" : ", ") + name;
            add(Weight::problem, "The app calls functions of a library it does not load",
                all + ": they come from " + kNotLoaded +
                    ", which a console does not load for an app. The first call jumps to address "
                    "0. "
                    "Link a version of your own, or do without.");
        }
        for (const Trap &trap : kTraps)
            if (asked.contains(trap.function) && !not_loaded.contains(trap.function))
                add(Weight::note, std::string("The app contains a call of ") + trap.function,
                    trap.happens);
        if (asked.contains(kEnds) && !asked.contains(kEndsWell))
            add(Weight::note, "The app has no way to close itself that a console likes",
                std::string(
                    "exit(), and returning from main(), end in the console's crash report. ") +
                    kEndsWell + "(\"exit\", NULL) closes an app quietly.");
    }

    void helpers()
    {
        std::error_code code;
        for (const fs::directory_entry &entry :
             fs::recursive_directory_iterator(package_.folder, code))
        {
            std::string bytes;
            std::string error;
            elf::File file;
            if (!entry.is_regular_file(code) ||
                lower(text_of(entry.path().extension())) != ".elf" ||
                !read_file(entry.path(), &bytes))
                continue;
            const std::string name = text_of(entry.path().filename());
            if (!file.parse(std::move(bytes), &error))
            {
                add(Weight::warning, name + " is no usable helper program", error);
                continue;
            }
            std::string missing;
            for (const elf::Symbol &symbol : file.imports)
                if (!symbol.name.empty() && !symbol.defined && symbol.binding != elf::kWeak &&
                    helper::all_functions().find(symbol.name) == nullptr)
                    missing += (missing.empty() ? "" : ", ") + symbol.name;
            if (!missing.empty())
                add(Weight::note, name + " uses functions the tester does not have",
                    missing + ". A test that gets there fails with the function's name; this says "
                              "nothing about a console.");
            if (file.find("main") == nullptr)
                add(Weight::note, name + " cannot run in the tester",
                    "Its symbol table was removed (stripped); the tester needs it to find main().");
        }
    }

    const Package &package_;
    std::vector<Finding> found_;
};

} // namespace

const char *name_of(Weight weight)
{
    return weight == Weight::problem ? "problem" : weight == Weight::warning ? "warning" : "note";
}

std::vector<Finding> check_package(const Package &package, const fs::path &imports)
{
    return Checker(package).all(imports);
}

} // namespace tester
