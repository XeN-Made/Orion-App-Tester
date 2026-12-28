// ORION App Tester - The tester's own folder, and AnyPS5 inside it.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "anyps5/home.hpp"

#include "base/process.hpp"
#include "base/progress.hpp"
#include "base/sha256.hpp"
#include "base/text.hpp"
#include "base/zip.hpp"

#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace tester
{
namespace
{

constexpr const char *kInstalled = "installed.txt";
constexpr const char *kLockFile = "in-use.lock";

bool check_file(const fs::path &path, const ReleaseFile &wanted, std::string *bytes,
                std::string *error)
{
    if (!read_file(path, bytes, error))
        return false;
    if (sha256_hex(*bytes) == wanted.sha256)
        return true;
    *error = text_of(path) + " is not the file AnyPS5 published (" + show_size(bytes->size()) +
             ", expected " + show_size(wanted.size) + "): its checksum is different";
    return false;
}

} // namespace

const Release &anyps5_release()
{
#ifdef _WIN32
    static const Release release = {
        "v0.1.6",
        "https://github.com/boykopovar/AnyPS5/releases/download/v0.1.6",
        {"relinker-v0.1.6.exe", "fd727920a0e83a80481154e928be202ce1f9a16531400c0d51a2f5ad661322a9",
         6583012},
        {"prx-windows-v0.1.6.zip",
         "9d954b01ef723e7b07be51cae78285b6cdaf171665845af9aded1f7f218e3a0a", 128969871},
    };
#else
    static const Release release = {
        "v0.1.6",
        "https://github.com/boykopovar/AnyPS5/releases/download/v0.1.6",
        {"relinker-v0.1.6", "9b5d70dd79bd8fb918a4c640adc63c84cb7469c0df63dceee2bf280ab208163d",
         5583944},
        {"prx-linux-v0.1.6.zip", "70b9aeb3e684cff8cf56909214974fcf053f6d60324a76473b45bc62aabe2b7c",
         132919732},
    };
#endif
    return release;
}

fs::path Home::engine() const
{
    return !own_engine.empty() ? own_engine
                               : root / (std::string("anyps5-") + anyps5_release().version);
}

// For the report, so without the way to that folder: it often has a person's name in it.
std::string Home::engine_name() const
{
    if (own_engine.empty())
        return anyps5_release().version;
    const fs::path folder = own_engine.has_filename() ? own_engine : own_engine.parent_path();
    return "from " + text_of(folder.filename());
}

fs::path Home::converter() const
{
#ifdef _WIN32
    return engine() / "relinker.exe";
#else
    return engine() / "relinker";
#endif
}

fs::path Home::libraries() const
{
    return engine() / "libs";
}

fs::path Home::app(const std::string &title_id) const
{
    return root / "apps" / title_id;
}

fs::path usual_home()
{
#ifdef _WIN32
    const wchar_t *local = _wgetenv(L"LOCALAPPDATA");
    return (local != nullptr ? fs::path(local) : fs::temp_directory_path()) / "ps5test";
#else
    const char *data = std::getenv("XDG_DATA_HOME");
    const char *home = std::getenv("HOME");
    if (data != nullptr && *data != '\0')
        return fs::path(data) / "ps5test";
    return (home != nullptr ? fs::path(home) / ".local" / "share" : fs::temp_directory_path()) /
           "ps5test";
#endif
}

// The system lets go of the lock when we end, however that comes.
bool HomeLock::take(const Home &home, std::string *error)
{
    std::error_code code;
    const fs::path file = home.root / kLockFile;
    if (fs::exists(home.root, code) && !fs::exists(file, code) &&
        (!fs::is_directory(home.root, code) || !fs::is_empty(home.root, code)))
    {
        *error = text_of(home.root) +
                 " has something else in it than the tester's files; give a new folder with --home";
        return false;
    }
    fs::create_directories(home.root, code);
#ifdef _WIN32
    const HANDLE handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
    const DWORD why = GetLastError();
    const bool in_use = handle == INVALID_HANDLE_VALUE && why == ERROR_SHARING_VIOLATION;
    file_ = reinterpret_cast<std::intptr_t>(handle);
    code = std::error_code(static_cast<int>(why), std::system_category());
#else
    file_ = ::open(file.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0666);
    code = std::error_code(errno, std::generic_category());
    const bool in_use = file_ >= 0 && ::flock(static_cast<int>(file_), LOCK_EX | LOCK_NB) != 0;
    if (in_use)
    {
        ::close(static_cast<int>(file_));
        file_ = -1;
    }
#endif
    if (file_ != -1)
        return true;
    *error = in_use ? "another ps5test is at work in " + text_of(home.root) +
                          "; wait until it has finished"
                    : "cannot write in " + text_of(home.root) + ": " + explain(code);
    return false;
}

bool make_home(const Home &home, std::string *error)
{
    std::error_code code;
    if (fs::exists(home.root / kLockFile, code))
        return true;
    HomeLock lock;
    return lock.take(home, error);
}

HomeLock::~HomeLock()
{
    if (file_ == -1)
        return;
#ifdef _WIN32
    CloseHandle(reinterpret_cast<HANDLE>(file_));
#else
    ::close(static_cast<int>(file_));
#endif
}

bool engine_ready(const Home &home, std::string *error)
{
    if (!home.own_engine.empty())
    {
        std::error_code code;
        const bool there =
            fs::is_regular_file(home.converter(), code) && fs::is_directory(home.libraries(), code);
        if (!there)
            *error = text_of(home.own_engine) + " is no AnyPS5 build: it needs " +
                     text_of(home.converter().filename()) + " and the folder libs in it";
        return there;
    }
    std::string installed;
    if (read_file(home.engine() / kInstalled, &installed) &&
        trim(installed) == anyps5_release().version)
        return true;
    *error = std::string("AnyPS5 ") + anyps5_release().version + " is not installed in " +
             text_of(home.root) + " yet: run \"ps5test setup\"";
    return false;
}

bool install_engine(const Home &wanted, const fs::path &from, const Say &say, std::string *error)
{
    const Home home{wanted.root, {}};
    const Release &release = anyps5_release();
    std::string converter;
    std::string libraries;
    say("Checking the two files in " + text_of(from));
    if (!check_file(from / release.converter.name, release.converter, &converter, error) ||
        !check_file(from / release.libraries.name, release.libraries, &libraries, error))
        return false;
    // The note that it is installed goes first and comes back last, so that a set-up
    // that was stopped half way does not pass for a finished one.
    if (!remove_tree(home.engine(), error) || !write_file(home.converter(), converter, error))
        return false;
#ifndef _WIN32
    std::error_code code;
    fs::permissions(home.converter(), fs::perms::owner_all, fs::perm_options::add, code);
#endif
    Copied unpacked;
    Zip zip;
    Progress progress("Unpacking the console's libraries", say);
    if (!zip.open_bytes(libraries, error) ||
        !unpack_zip(
            zip, "", home.engine(), [&](double part) { progress.at(part); }, &unpacked, error))
        return false;
    std::error_code missing;
    if (!fs::is_directory(home.libraries(), missing))
    {
        *error = std::string(release.libraries.name) + " does not hold a libs folder";
        return false;
    }
    if (!write_file(home.engine() / kInstalled, std::string(release.version) + "\n", error))
        return false;
    say(format("AnyPS5 %s is ready: %llu files, %s", release.version,
               static_cast<unsigned long long>(unpacked.files), show_size(unpacked.bytes).c_str()));
    return true;
}

bool download_engine(const Home &home, const std::string &address, const Say &say,
                     std::string *error)
{
    const Release &release = anyps5_release();
    const fs::path curl = find_program("curl");
    if (curl.empty())
    {
        *error = std::string("curl is not on this PC; fetch ") + release.converter.name + " and " +
                 release.libraries.name + " from " + address +
                 " and use \"ps5test setup --from <folder>\"";
        return false;
    }
    const fs::path folder = home.root / "download";
    std::error_code code;
    fs::create_directories(folder, code);
    const std::uint64_t all = release.converter.size + release.libraries.size;
    std::uint64_t before = 0;
    Progress progress("Downloading AnyPS5, " + show_size(all), say);
    progress.at(0.0);
    for (const ReleaseFile &file : {release.converter, release.libraries})
    {
        const fs::path target = folder / file.name;
        if (!remove_tree(target, error)) // what a stopped download left would count as progress
            return false;
        ProcessOptions options;
        options.program = curl;
        // It gives up when nothing comes for a minute, however long the whole takes.
        options.arguments = {"--fail",       "--location",    "--silent",
                             "--show-error", "--speed-time",  "60",
                             "--output",     text_of(target), address + "/" + file.name};
        options.pipe = true;
        Process process;
        if (!process.start(options, error))
            return false;
        while (!process.wait(200))
            if (const std::uint64_t got = fs::file_size(target, code); !code)
                progress.at(static_cast<double>(before + got) / static_cast<double>(all));
        std::string printed;
        char buffer[1024];
        while (const std::size_t got = process.read(buffer, sizeof(buffer)))
            printed.append(buffer, got);
        if (process.exit_code() != 0)
        {
            *error = std::string("cannot fetch ") + file.name + ": " + std::string(trim(printed));
            return false;
        }
        before += file.size;
    }
    return install_engine(home, folder, say, error) && remove_tree(folder, error);
}

} // namespace tester
