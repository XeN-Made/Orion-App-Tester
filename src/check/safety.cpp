// ORION App Tester - What an app could do to a console, told without running it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "check/safety.hpp"

#include "base/files.hpp"
#include "base/text.hpp"
#include "check/nid.hpp"
#include "elf/code.hpp"
#include "elf/elf.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string_view>

namespace tester
{
namespace
{

// ---- What there is to look for ----

enum class About : unsigned char
{
    kernel_write,
    kernel_read,
    code_memory,
    rights,
    kernel_module,
    mount,
    restart,
    other_programs,
    packages,
    settings,
    network,
    starts_apps,
    by_name, // finds functions by their names while it runs
};

struct Watched
{
    const char *function;
    About about;
};

constexpr Watched kWatched[] = {
    {"kernel_mprotect", About::code_memory},
    {"kernel_overlap_sockets", About::kernel_write},
    {"kldload", About::kernel_module},
    {"kldunload", About::kernel_module},
    {"mount", About::mount},
    {"nmount", About::mount},
    {"unmount", About::mount},
    {"reboot", About::restart},
    {"sceSystemStateMgrReboot", About::restart},
    {"sceSystemStateMgrTurnOff", About::restart},
    {"sceSystemStateMgrEnterStandby", About::restart},
    {"ptrace", About::other_programs},
    {"sceAppInstUtilAppInstallPkg", About::packages},
    {"sceAppInstUtilAppInstallAll", About::packages},
    {"sceAppInstUtilAppInstallTitleDir", About::packages},
    {"sceAppInstUtilInstallByPackage", About::packages},
    {"sceAppInstUtilAppUnInstall", About::packages},
    {"sceRegMgrSetInt", About::settings},
    {"sceRegMgrSetStr", About::settings},
    {"sceRegMgrSetBin", About::settings},
    {"connect", About::network},
    {"listen", About::network},
    {"sceNetConnect", About::network},
    {"sceNetListen", About::network},
    {"sceHttpSendRequest", About::network},
    {"sceHttp2SendRequest", About::network},
    {"sceSystemServiceLaunchApp", About::starts_apps},
    {"sceLncUtilLaunchApp", About::starts_apps},
    {"dlsym", About::by_name},
    {"sceKernelDlsym", About::by_name},
};

// What a function of this name is about; false when it is none we look for.
bool about(std::string_view name, About *what)
{
    for (const Watched &watched : kWatched)
        if (name == watched.function)
        {
            *what = watched.about;
            return true;
        }
    // The payload SDK's own, by their pattern.
    if (name == "kernel_dynlib_dlsym" || name == "kernel_dynlib_resolve")
        *what = About::by_name;
    else if (name.starts_with("mdbg_"))
        *what = About::other_programs;
    else if (name.starts_with("kernel_set_ucred") || name.starts_with("kernel_set_proc") ||
             name == "kernel_set_vmem_protection")
        *what = About::rights;
    else if (name == "kernel_copyin" || name.starts_with("kernel_set") ||
             name.starts_with("kernel_iommu_") || name.starts_with("kernel_proc_set") ||
             name == "kernel_proc_copyin")
        *what = About::kernel_write;
    else if (name == "kernel_get_fw_version")
        return false; // every helper asks for it
    else if (name.starts_with("kernel_"))
        *what = About::kernel_read;
    else
        return false;
    return true;
}

// The same by the number of a system call, for programs that go to the kernel themselves.
bool about(std::uint32_t call, About *what)
{
    switch (call)
    {
    case 21:
    case 22:
    case 378:
        *what = About::mount;
        return true;
    case 26:
        *what = About::other_programs;
        return true;
    case 55:
        *what = About::restart;
        return true;
    case 304:
    case 305:
        *what = About::kernel_module;
        return true;
    default:
        return false;
    }
}

struct Saying
{
    About about;
    Risk risk;
    const char *title;
    const char *detail;
};

constexpr Saying kSayings[] = {
    {About::kernel_module, Risk::danger, "Loads code into the console's kernel",
     "Such code can do anything, and nothing here can tell what."},
    {About::kernel_write, Risk::careful, "Writes into the kernel's memory",
     "One wrong address, for example on a firmware it was not made for, is a kernel panic: the "
     "console crashes and has to restart."},
    {About::rights, Risk::careful, "Gives itself more rights",
     "It changes what the kernel lets a program do. Many helper programs need this. Afterwards it "
     "can reach files that apps are kept from, and on a firmware it was not made for the change "
     "itself can be a kernel panic."},
    {About::kernel_read, Risk::careful, "Reads the kernel's memory",
     "Reading changes nothing, but reading at a wrong address can be a kernel panic."},
    {About::code_memory, Risk::note, "Can make memory for code",
     "The payload SDK's mmap() and mprotect() can do this through the kernel, so many helpers have "
     "it. They only do it when a program asks for memory that code can run in."},
    {About::mount, Risk::careful, "Mounts or unmounts drives",
     "Pulling a drive away from under the system, or mounting the wrong one, can crash the console "
     "or lose what was being written."},
    {About::restart, Risk::careful, "Can restart the console or turn it off",
     "Whatever is being written at that moment may be lost."},
    {About::other_programs, Risk::careful, "Reaches into other running programs",
     "It can read and change them while they run, the system's own too. Debuggers and cheat tools "
     "do this."},
    {About::packages, Risk::careful, "Installs or deletes apps and games",
     "Look at what it installs, and from where."},
    {About::settings, Risk::careful, "Changes the console's settings store",
     "A wrong value there can keep the console from starting as it should."},
    {About::starts_apps, Risk::note, "Starts other apps", "A launcher has to."},
    {About::network, Risk::note, "Uses the network",
     "It can send and fetch things. What and where is not told by this."},
};

struct Place
{
    const char *text;
    bool number; // only with a number, or room for one, after it
    Risk risk;   // Risk::none: the system's own folders, which depends on mounting
    const char *title;
    const char *detail;
};

constexpr const char *kDrive = "Names the console's internal storage as a device";
constexpr const char *kDriveDetail =
    "A backup tool reads it, which does no harm. Writing there can leave the console unable to "
    "start, for good. This look cannot tell the two apart.";
constexpr const char *kPrivate = "Names places where the console keeps licences or saves";
constexpr const char *kPrivateDetail =
    "Save managers and launchers read there. Changing it can lose saves or make the console want "
    "to be set up anew, and together with the network it could be sent away.";
constexpr const char *kData = "Names the system's own data";
constexpr const char *kDataDetail =
    "The home screen's database and the console's accounts are among it. Reading does no harm. "
    "Changing it can make the console want to be repaired or set up anew.";
constexpr const char *kSystem = "Names the system software's own folders";

constexpr Place kPlaces[] = {
    {"/dev/sflash", false, Risk::danger, kDrive, kDriveDetail},
    {"/dev/ssd", true, Risk::danger, kDrive, kDriveDetail},
    {"/dev/nvd", true, Risk::danger, kDrive, kDriveDetail},
    {"/dev/nvme", true, Risk::danger, kDrive, kDriveDetail},
    {"/dev/da", true, Risk::careful, "Names a USB drive as a device",
     "Writing to it past the file system can destroy everything on that drive."},
    {"/dev/kmem", false, Risk::careful, "Names the kernel's memory as a file",
     "Writing a wrong value there is a kernel panic."},
    {"/dev/icc", false, Risk::careful, "Names the chip for power and fan",
     "Wrong values there can turn the console off or let it get too warm."},
    {"PS5UPDATE", false, Risk::careful, "Names system updates",
     "It may start or block one. An update can take the jailbreak away."},
    {"/system_data/priv/", false, Risk::careful, kData, kDataDetail},
    {"/user/license", false, Risk::careful, kPrivate, kPrivateDetail},
    {"/user/home", false, Risk::careful, kPrivate, kPrivateDetail},
    {"/preinst", false, Risk::none, kSystem, ""},
    {"/system/", false, Risk::none, kSystem, ""},
    {"/system_ex", false, Risk::none, kSystem, ""},
};

// ---- What a program uses ----

struct Uses
{
    std::set<About> about;
    std::set<std::string> system_folders;
    std::set<std::string> addresses; // on the web
    struct Named
    {
        const Place *place;
        std::set<std::string> texts;
    };
    std::map<std::string_view, Named> places; // by title
    bool followed = false; // the calls from main() on; otherwise all that is in it
};

class Reader
{
  public:
    explicit Reader(const elf::File &file) : file_(file)
    {
    }

    Uses read()
    {
        const elf::Symbol *const main = file_.find("main");
        for (const elf::Relocation &each : file_.relocations)
            slots_[each.address] = &each;
        if (main != nullptr)
        {
            uses_.followed = true;
            sort_symbols();
            reach(main->value);
            pointers(file_.init_array, file_.init_array_size); // run before main()
            pointers(file_.fini_array, file_.fini_array_size);
            while (!waiting_.empty())
            {
                const elf::Symbol *const next = waiting_.back();
                waiting_.pop_back();
                if (next->type == elf::kFunction)
                    code(next->value, next->size);
                else
                    pointers(next->value, next->size);
            }
        }
        else
            everything();
        texts();
        return std::move(uses_);
    }

  private:
    static const std::map<std::string, std::string> &hashed()
    {
        static const std::map<std::string, std::string> names = []
        {
            std::map<std::string, std::string> all;
            for (const Watched &watched : kWatched)
                all[nid_of(watched.function)] = watched.function;
            return all;
        }();
        return names;
    }

    bool name(std::string text)
    {
        // An app asks for "gQX+4GDQjpM#A#B", a helper for "malloc".
        if (const auto known = hashed().find(text.substr(0, text.find('#')));
            known != hashed().end())
            text = known->second;
        About what{};
        if (!about(text, &what))
            return false;
        uses_.about.insert(what);
        return true;
    }

    void sort_symbols()
    {
        for (const elf::Symbol &symbol : file_.symbols)
            if (symbol.size != 0 && (symbol.type == elf::kFunction || symbol.type == elf::kObject))
                sorted_.push_back(&symbol);
        std::stable_sort(sorted_.begin(), sorted_.end(),
                         [](const elf::Symbol *a, const elf::Symbol *b)
                         { return a->value < b->value; });
    }

    const elf::Symbol *symbol_at(std::uint64_t address) const
    {
        const auto after = std::upper_bound(sorted_.begin(), sorted_.end(), address,
                                            [](std::uint64_t at, const elf::Symbol *symbol)
                                            { return at < symbol->value; });
        if (after == sorted_.begin())
            return nullptr;
        const elf::Symbol *const found = *(after - 1);
        return address - found->value < found->size ? found : nullptr;
    }

    // The bytes at an address, as many as are in the file up to size.
    std::string_view bytes_at(std::uint64_t address, std::uint64_t size) const
    {
        for (const elf::Segment &segment : file_.segments)
            if (segment.type == elf::kLoad && address >= segment.address &&
                address - segment.address < segment.file_size)
            {
                const std::uint64_t skip = address - segment.address;
                return std::string_view(file_.bytes)
                    .substr(segment.offset + skip, std::min(size, segment.file_size - skip));
            }
        return {};
    }

    // Something that is used refers to this address.
    void reach(std::uint64_t address)
    {
        // First, as a table can begin with a place that is filled in, and all of it counts.
        if (const elf::Symbol *const symbol = symbol_at(address); symbol != nullptr)
        {
            if (!seen_.insert(symbol->value).second)
                return;
            // Told by its name, and what it needs for that itself says nothing more.
            if (symbol->type != elf::kFunction || !name(symbol->name))
                waiting_.push_back(symbol);
            return;
        }
        if (slot(address))
            return;
        // The small jumps to functions of libraries have no names.
        const std::string_view stub = bytes_at(address, 16);
        const std::size_t at = stub.starts_with("\xF3\x0F\x1E\xFA") ? 4 : 0;
        if (stub.size() >= at + 6 && stub.substr(at, 2) == "\xFF\x25" &&
            seen_.insert(address).second)
            slot(address + at + 6 + distance(stub.data() + at + 2));
    }

    // A place that is filled in with an address when the program is loaded.
    bool slot(std::uint64_t address)
    {
        const auto found = slots_.find(address);
        if (found == slots_.end())
            return false;
        if (!used_slots_.insert(address).second)
            return true;
        const elf::Relocation &relocation = *found->second;
        if (relocation.symbol != 0 && relocation.symbol < file_.imports.size())
        {
            const elf::Symbol &symbol = file_.imports[relocation.symbol];
            if (!name(symbol.name) && symbol.defined)
                reach(symbol.value);
        }
        else if (relocation.addend > 0)
            reach(static_cast<std::uint64_t>(relocation.addend));
        return true;
    }

    // A table, or anything else with addresses in it.
    void pointers(std::uint64_t address, std::uint64_t size)
    {
        for (auto it = slots_.lower_bound(address);
             it != slots_.end() && it->first - address < size; ++it)
            slot(it->first);
    }

    static std::uint64_t distance(const char *bytes)
    {
        std::int32_t value = 0;
        std::memcpy(&value, bytes, sizeof(value));
        return static_cast<std::uint64_t>(std::int64_t{value});
    }

    void code(std::uint64_t address, std::uint64_t size)
    {
        const std::string_view bytes = bytes_at(address, size);
        const auto *const start = reinterpret_cast<const std::uint8_t *>(bytes.data());
        std::uint32_t call = 0; // what is in eax, which says what a system call does
        for (std::size_t at = 0; at < bytes.size();)
        {
            const elf::Instruction one = elf::read_instruction(start + at, bytes.size() - at);
            if (one.length == 0)
            {
                ++at;
                continue;
            }
            const std::uint8_t *const op = start + at + one.opcode;
            const std::size_t rest = one.length - one.opcode;
            const char *const end = bytes.data() + at + one.length;
            const std::uint64_t next = address + at + one.length;
            const bool two = op[0] == 0x0F && rest >= 2;
            if ((op[0] == 0xB8 && rest == 5) || (op[0] == 0xC7 && rest == 6 && op[1] == 0xC0))
                call = static_cast<std::uint32_t>(distance(end - 4));
            if (two && op[1] == 0x05)
            {
                if (About what{}; about(call, &what))
                    uses_.about.insert(what);
            }
            else if (uses_.followed)
            {
                if (((op[0] == 0xE8 || op[0] == 0xE9) && rest == 5) ||
                    (two && (op[1] & 0xF0) == 0x80 && rest == 6))
                    reach(next + distance(end - 4));
                // An operand somewhere else in the program: 00 xxx 101 and how far it is.
                const std::size_t operand = two ? 2 : 1;
                if (rest >= operand + 5 && (op[operand] & 0xC7) == 0x05)
                    reach(next + distance(reinterpret_cast<const char *>(op) + operand + 1));
            }
            at += one.length;
        }
    }

    // Without the names of its functions, or a main(), nothing says where to begin.
    void everything()
    {
        for (const elf::Symbol &symbol : file_.imports)
            name(symbol.name);
        for (const elf::Symbol &symbol : file_.symbols)
            name(symbol.name);
        for (const elf::Segment &segment : file_.segments)
            if (segment.type == elf::kLoad && (segment.flags & elf::kExecute) != 0)
                code(segment.address, segment.file_size);
    }

    // ---- The texts in it ----

    static bool in_a_name(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '_' || c == '-' || c == '.' || c == '/' || c == '%';
    }

    static std::string text_at(std::string_view bytes, std::size_t at)
    {
        std::size_t end = at;
        while (end < bytes.size() && end - at < 80 && in_a_name(bytes[end]))
            ++end;
        return std::string(bytes.substr(at, end - at));
    }

    void texts()
    {
        const bool by_name = uses_.about.contains(About::by_name);
        for (const elf::Segment &segment : file_.segments)
        {
            if (segment.type != elf::kLoad)
                continue;
            const std::string_view bytes =
                std::string_view(file_.bytes).substr(segment.offset, segment.file_size);
            for (const Place &place : kPlaces)
                find_place(bytes, place);
            for (const std::string_view begin : {"https://", "http://"})
                for (std::size_t at = bytes.find(begin); at != std::string_view::npos;
                     at = bytes.find(begin, at + 1))
                {
                    std::string host = text_at(bytes, at + begin.size());
                    host.resize(std::min(host.size(), host.find('/')));
                    if (host.size() > 3 && contains(host, ".") && !contains(host, "%") &&
                        !host.starts_with(".") && !host.ends_with("."))
                        uses_.addresses.insert(lower(host));
                }
            // A name to look a function up by is a text of its own, between two zeros. Those in
            // the list of imports are texts like that too and say nothing.
            if (by_name)
                for (const Watched &watched : kWatched)
                {
                    const std::string text = std::string(1, '\0') + watched.function + '\0';
                    for (std::size_t at = bytes.find(text); at != std::string_view::npos;
                         at = bytes.find(text, at + 1))
                        if (const std::size_t in_file = segment.offset + at;
                            in_file < file_.names_offset ||
                            in_file >= file_.names_offset + file_.names_size)
                            uses_.about.insert(watched.about);
                }
        }
    }

    void find_place(std::string_view bytes, const Place &place)
    {
        const std::size_t length = std::strlen(place.text);
        for (std::size_t at = bytes.find(place.text); at != std::string_view::npos;
             at = bytes.find(place.text, at + 1))
        {
            const char after = at + length < bytes.size() ? bytes[at + length] : '\0';
            if ((at > 0 && in_a_name(bytes[at - 1])) ||
                (place.number && after != '%' && (after < '0' || after > '9')))
                continue;
            std::string text = text_at(bytes, at);
            // The SDK looks for the system's libraries there, in every helper.
            if (contains(text, "/lib/"))
                continue;
            if (place.risk == Risk::none)
                uses_.system_folders.insert(std::move(text));
            else
            {
                Uses::Named &named = uses_.places[place.title];
                named.place = &place;
                named.texts.insert(std::move(text));
            }
        }
    }

    const elf::File &file_;
    Uses uses_;
    std::vector<const elf::Symbol *> sorted_;
    std::vector<const elf::Symbol *> waiting_;
    std::set<std::uint64_t> seen_;
    std::map<std::uint64_t, const elf::Relocation *> slots_;
    std::set<std::uint64_t> used_slots_;
};

// ---- The folder ----

std::string some_of(const std::set<std::string> &texts, std::size_t most)
{
    std::string out;
    std::size_t count = 0;
    for (const std::string &text : texts)
    {
        if (count++ == most)
            return out + format(" and %zu more", texts.size() - most);
        out += (out.empty() ? "" : ", ") + text;
    }
    return out;
}

class Look
{
  public:
    Safety all(const fs::path &folder)
    {
        std::error_code code;
        for (fs::recursive_directory_iterator it(folder, code), end; !code && it != end;
             it.increment(code))
        {
            std::error_code ignored;
            if (it->is_symlink(ignored))
                add(Risk::careful, "Has links in place of files",
                    "A link can point anywhere. What is behind it was not looked at.",
                    text_of(it->path().lexically_relative(folder)));
            else if (it->is_regular_file(ignored))
                file(it->path(),
                     replace_all(text_of(it->path().lexically_relative(folder)), "\\", "/"));
        }
        if (code)
            add(Risk::careful, "Not everything could be looked at", code.message(), "");
        if (safety_.programs == 0)
            add(Risk::careful, "No program could be read", "So nothing can be said about this app.",
                "");
        web_addresses();
        std::stable_sort(safety_.findings.begin(), safety_.findings.end(),
                         [](const SafetyFinding &a, const SafetyFinding &b)
                         { return a.risk > b.risk; });
        safety_.looked = true;
        return std::move(safety_);
    }

  private:
    void add(Risk risk, const std::string &title, const std::string &detail,
             const std::string &where)
    {
        for (SafetyFinding &finding : safety_.findings)
            if (finding.title == title && finding.risk == risk)
            {
                if (std::find(finding.where.begin(), finding.where.end(), where) ==
                    finding.where.end())
                    finding.where.push_back(where);
                return;
            }
        safety_.findings.push_back({risk, title, detail, {}});
        if (!where.empty())
            safety_.findings.back().where.push_back(where);
    }

    void file(const fs::path &path, const std::string &name)
    {
        std::string start(64, '\0'); // as much as an ELF file's header has
        std::ifstream in(path, std::ios::binary);
        in.read(start.data(), static_cast<std::streamsize>(start.size()));
        if (!in && !in.eof())
        {
            add(Risk::careful, "Not everything could be looked at", "A file could not be read.",
                name);
            return;
        }
        start.resize(static_cast<std::size_t>(in.gcount()));
        in.close();
        const std::string kind = lower(text_of(path.extension()));
        const bool program = elf::is_elf(start) || elf::is_self(start);
        if (program)
        {
            static const std::set<std::string> usual = {".elf",  ".bin", ".prx", ".sprx",
                                                        ".self", ".so",  ".srx", ".oelf"};
            if (!usual.contains(kind))
                add(Risk::careful, "A program with another kind of file's name",
                    "Its content is a program and its name says something else.", name);
            std::string bytes;
            std::string plain;
            std::string error;
            if (!read_file(path, &bytes, &error) ||
                (elf::is_self(bytes) && !elf::unwrap_self(bytes, &plain, &error)))
                unreadable(name, error);
            else
                look_into(plain.empty() ? std::move(bytes) : std::move(plain), name, true);
            return;
        }
        static const std::set<std::string> scripts = {".js", ".lua", ".py", ".sh"};
        if (start.starts_with("PK\x03\x04") || start.starts_with("7z\xBC\xAF") ||
            start.starts_with("Rar!") || start.starts_with("\x1F\x8B") ||
            start.starts_with("\xFD"
                              "7zXZ") ||
            start.starts_with("\x7F"
                              "CNT") ||
            start.starts_with("\x7F"
                              "FIH") ||
            scripts.contains(kind))
            add(Risk::note, "Has archives, packages or scripts that were not looked into",
                "What is inside them is not known.", name);
    }

    void unreadable(const std::string &name, const std::string &error)
    {
        add(Risk::careful, "A program that cannot be read",
            "Nothing can be said about it. The first one: " + error, name);
    }

    void look_into(std::string bytes, const std::string &name, bool outer)
    {
        elf::File program;
        std::string error;
        if (!program.parse(std::move(bytes), &error))
        {
            if (outer)
                unreadable(name, error);
            return;
        }
        ++safety_.programs;
        tell(Reader(program).read(), name);
        if (program.symbols.empty() && (!outer || lower(name).ends_with(".elf")))
            add(Risk::careful, "A helper program without the names of its functions",
                "They were taken out (stripped), which also makes it smaller. What it does in the "
                "kernel cannot be told; ask its maker for the source.",
                name);
        if (!outer)
            return;
        // Apps carry their helpers inside at times, and hide them there at others.
        constexpr std::string_view kElf = "\x7F"
                                          "ELF\x02\x01\x01";
        constexpr int kMostInside = 32;
        int inside = 0;
        for (std::size_t at = program.bytes.find(kElf, 1); at != std::string::npos;
             at = program.bytes.find(kElf, at + 1))
        {
            elf::File one;
            if (!one.parse(program.bytes.substr(at), &error) || one.segments.empty())
                continue;
            const std::string its_name = name + format(", the program at 0x%zx in it", at);
            if (++inside > kMostInside)
            {
                add(Risk::careful, "Not everything could be looked at",
                    "It has too many programs in it.", name);
                break;
            }
            add(Risk::note, "Has other programs inside", "They were looked at as well.", its_name);
            look_into(program.bytes.substr(at), its_name, false);
        }
    }

    void tell(const Uses &uses, const std::string &name)
    {
        for (const Saying &saying : kSayings)
            if (uses.about.contains(saying.about))
                add(saying.risk, saying.title, saying.detail, name);
        for (const auto &[title, named] : uses.places)
            add(named.place->risk, std::string(title),
                std::string(named.place->detail) + " In it: " + some_of(named.texts, 4) + ".",
                name);
        if (!uses.system_folders.empty())
        {
            const std::string texts = " In it: " + some_of(uses.system_folders, 4) + ".";
            if (uses.about.contains(About::mount))
                add(Risk::danger, "May change the system software",
                    "It mounts drives and names the system software's folders. Those can only be "
                    "changed after such a mount, and a mistake there can leave the console unable "
                    "to start." +
                        texts,
                    name);
            else
                add(Risk::note, kSystem,
                    "They cannot be written to as they are, and it does nothing seen here to "
                    "change that." +
                        texts,
                    name);
        }
        addresses_.insert(uses.addresses.begin(), uses.addresses.end());
    }

    void web_addresses()
    {
        if (!addresses_.empty())
            add(Risk::note, "Web addresses in its programs",
                some_of(addresses_, 20) +
                    ". Some may only be in the texts of libraries it was built with.",
                "");
    }

    Safety safety_;
    std::set<std::string> addresses_;
};

} // namespace

const char *name_of(Risk risk)
{
    return risk == Risk::danger    ? "danger"
           : risk == Risk::careful ? "careful"
           : risk == Risk::note    ? "note"
                                   : "none";
}

Risk Safety::risk() const
{
    Risk worst = Risk::none;
    for (const SafetyFinding &finding : findings)
        worst = std::max(worst, finding.risk);
    return worst;
}

std::string Safety::headline() const
{
    return risk() == Risk::danger    ? "Could damage a console"
           : risk() == Risk::careful ? "Reaches deep into the system"
                                     : "Nothing risky was found";
}

std::string Safety::advice() const
{
    return risk() == Risk::danger
               ? "Only put it on a console when you know who made it and why it needs this."
           : risk() == Risk::careful
               ? "Many good apps do. A mistake there can crash the console, and it is enough to do "
                 "harm on purpose, so it comes down to who made it."
               : "It seems to do only what every app may.";
}

Safety check_safety(const fs::path &folder)
{
    return Look().all(folder);
}

const char *safety_limits()
{
    return "The app was read, not run. This finds what is there to be seen; somebody who means "
           "harm can hide it, and code that is fetched later is not here yet. \"Nothing risky was "
           "found\" is no promise, and whether a console will crash cannot be known in advance. "
           "The tester is no safe place to run an app in either: an app runs on this PC with your "
           "rights.";
}

} // namespace tester
