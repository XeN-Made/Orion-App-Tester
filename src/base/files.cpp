// ORION App Tester - Files and folders on the PC.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/files.hpp"

#include "base/text.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <winioctl.h>
#endif

namespace tester
{
namespace
{

void set_error(std::string *error, std::string text)
{
    if (error != nullptr)
        *error = std::move(text);
}

#ifdef _WIN32
// The part of a junction Windows' headers keep to the driver kit.
struct JunctionData
{
    DWORD tag;
    WORD data_length;
    WORD reserved;
    WORD target_offset;
    WORD target_length;
    WORD print_offset;
    WORD print_length;
    wchar_t text[1];
};
#endif

// The same for every way of writing a letter of a path.
char plain_letter(char c)
{
    if (c == '\\')
        return '/';
#ifdef _WIN32
    if (c >= 'A' && c <= 'Z')
        return static_cast<char>(c - 'A' + 'a');
#endif
    return c;
}

// How long this folder's path is where it begins in the text; 0 if it does not begin there.
std::size_t length_there(std::string_view text, std::size_t at, std::string_view path)
{
    std::size_t end = at;
    const auto skip_slashes = [](std::string_view in, std::size_t *place)
    {
        while (*place < in.size() && plain_letter(in[*place]) == '/')
            ++*place;
    };
    for (std::size_t i = 0; i < path.size();)
    {
        if (end == text.size() || plain_letter(text[end]) != plain_letter(path[i]))
            return 0;
        ++end;
        if (plain_letter(path[i++]) == '/')
        {
            skip_slashes(path, &i);
            skip_slashes(text, &end);
        }
    }
    const char next = end < text.size() ? text[end] : ' ';
    const bool another = (next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') ||
                         (next >= '0' && next <= '9') || next == '-' || next == '_';
    return another ? 0 : end - at;
}

bool same_file(const fs::directory_entry &from, const fs::path &to)
{
    std::error_code code;
    const fs::file_status status = fs::symlink_status(to, code);
    if (code || !fs::is_regular_file(status))
        return false;
    if (from.file_size(code) != fs::file_size(to, code) || code)
        return false;
    // Drives keep times to different steps (FAT: two seconds).
    const auto apart = from.last_write_time(code) - fs::last_write_time(to, code);
    return !code && apart < std::chrono::seconds(2) && apart > std::chrono::seconds(-2);
}

// Windows takes only so long a path, and calls a longer one a path it cannot find. A console
// takes 1,023 characters, so a test's deep folder can be too much together with the home folder.
std::string if_too_long([[maybe_unused]] const fs::path &file)
{
#ifdef _WIN32
    constexpr std::size_t kLongest = MAX_PATH - 1;
    constexpr std::size_t kLongestFolder = MAX_PATH - 13; // room for a file's name of the old kind
    const std::size_t length = file.native().size();
    if (length > kLongest || file.parent_path().native().size() > kLongestFolder)
        return format(" (its path has %zu characters, and Windows takes %zu: a shorter --home "
                      "folder makes room)",
                      length, kLongest);
#endif
    return {};
}

bool copy_one(const fs::path &from, const fs::path &to, Copied *copied, std::string *error)
{
    std::error_code code;
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, code);
    if (code)
    {
        set_error(error, "cannot copy " + text_of(from) + " to " + text_of(to) + ": " +
                             explain(code) + if_too_long(to));
        return false;
    }
#ifdef _WIN32
    // A read-only original would make a copy that the next test cannot replace.
    SetFileAttributesW(to.c_str(), FILE_ATTRIBUTE_NORMAL);
#endif
    const auto time = fs::last_write_time(from, code);
    if (!code)
        fs::last_write_time(to, time, code);
    if (copied != nullptr)
    {
        ++copied->files;
        copied->bytes += fs::file_size(to, code);
    }
    return true;
}

// One name in the folders that are copied: a file (the last folder's), or folders.
struct Source
{
    fs::directory_entry file;
    std::vector<fs::path> folders;
};

bool copy_folders(const std::vector<fs::path> &from, const fs::path &to, bool sync, Copied *copied,
                  std::string *error)
{
    std::error_code code;
    fs::create_directories(to, code);
    if (code)
    {
        set_error(error, "cannot make the folder " + text_of(to) + ": " + explain(code));
        return false;
    }
    std::map<fs::path, Source> sources;
    for (const fs::path &folder : from)
    {
        fs::directory_iterator entries(folder, code);
        if (code)
        {
            set_error(error, "cannot read the folder " + text_of(folder) + ": " + explain(code));
            return false;
        }
        for (const fs::directory_entry &entry : entries)
        {
            if (is_link(entry.path()))
                continue;
            Source &source = sources[entry.path().filename()];
            if (entry.is_directory(code))
                source.folders.push_back(entry.path());
            else if (entry.is_regular_file(code))
            {
                source.file = entry;
                source.folders.clear();
            }
        }
    }
    for (const auto &[name, source] : sources)
    {
        const fs::path target = to / name;
        const bool there = sync && fs::exists(fs::symlink_status(target, code));
        if (!source.folders.empty())
        {
            // A file where a folder belongs is in the way.
            if (there && (is_link(target) || !fs::is_directory(target, code)) &&
                !remove_tree(target, error))
                return false;
            if (!copy_folders(source.folders, target, sync, copied, error))
                return false;
        }
        else
        {
            if (sync && same_file(source.file, target))
                continue;
            if (there && fs::is_directory(target, code) && !remove_tree(target, error))
                return false;
            if (!copy_one(source.file.path(), target, copied, error))
                return false;
        }
    }
    if (!sync)
        return true;
    std::vector<fs::path> extra;
    for (const fs::directory_entry &entry : fs::directory_iterator(to, code))
        if (!sources.contains(entry.path().filename()))
            extra.push_back(entry.path());
    for (const fs::path &path : extra)
        if (!remove_tree(path, error))
            return false;
    return true;
}

} // namespace

#ifdef _WIN32

// The library's own conversions throw at text that is not valid, and such text does come:
// from a damaged file, or from a helper that uses a path it has not filled in.
fs::path path_of(std::string_view utf8)
{
    const int size = static_cast<int>(utf8.size());
    std::wstring text(
        static_cast<std::size_t>(
            size != 0 ? MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, nullptr, 0) : 0),
        L'\0');
    if (!text.empty())
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), size, text.data(),
                            static_cast<int>(text.size()));
    return fs::path(text);
}

static std::string bytes_of(std::wstring_view text, UINT code_page)
{
    const int size = static_cast<int>(text.size());
    std::string out(
        static_cast<std::size_t>(size != 0 ? WideCharToMultiByte(code_page, 0, text.data(), size,
                                                                 nullptr, 0, nullptr, nullptr)
                                           : 0),
        '\0');
    if (!out.empty())
        WideCharToMultiByte(code_page, 0, text.data(), size, out.data(),
                            static_cast<int>(out.size()), nullptr, nullptr);
    return out;
}

std::string utf8_of(std::wstring_view text)
{
    return bytes_of(text, CP_UTF8);
}

std::string text_of(const fs::path &path)
{
    return utf8_of(path.generic_wstring());
}

#else

fs::path path_of(std::string_view utf8)
{
    return fs::path(utf8);
}

std::string text_of(const fs::path &path)
{
    return path.generic_string();
}

#endif

fs::path user_folder()
{
#ifdef _WIN32
    const wchar_t *folder = _wgetenv(L"USERPROFILE");
#else
    const char *folder = std::getenv("HOME");
#endif
    return folder != nullptr ? fs::path(folder) : fs::path();
}

std::string hide_folder(std::string_view text, const fs::path &folder, std::string_view name)
{
    std::vector<std::string> spellings;
    std::error_code code;
    if (!folder.empty())
        for (const fs::path &path :
             {fs::absolute(folder, code), fs::weakly_canonical(folder, code)})
        {
            if (path.relative_path().empty())
                continue; // a whole drive has no name to hide
            spellings.push_back(text_of(path));
#ifdef _WIN32
            spellings.push_back(bytes_of(path.native(), CP_ACP));
#endif
        }
    for (std::string &spelling : spellings)
        while (!spelling.empty() && plain_letter(spelling.back()) == '/')
            spelling.pop_back();
    std::string out;
    for (std::size_t at = 0; at < text.size();)
    {
        std::size_t length = 0;
        for (const std::string &spelling : spellings)
            length = std::max(length, length_there(text, at, spelling));
        if (length != 0)
            out += name;
        else
            out += text[at++];
        at += length;
    }
    return out;
}

std::string explain(const std::error_code &code)
{
#ifdef _WIN32
    // The library's own message is in the system's code page.
    wchar_t *wide = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, static_cast<DWORD>(code.value()), 0, reinterpret_cast<wchar_t *>(&wide), 0,
        nullptr);
    const std::string text =
        length != 0 ? utf8_of(std::wstring_view(wide, length)) : code.message();
    if (wide != nullptr)
        LocalFree(wide);
    return std::string(trim(text));
#else
    return code.message();
#endif
}

bool read_file(const fs::path &path, std::string *out, std::string *error)
{
    out->clear();
#ifdef _WIN32
    // Shared in every way: the app may be writing to its log at this moment.
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        const std::error_code code(static_cast<int>(GetLastError()), std::system_category());
        set_error(error, "cannot read " + text_of(path) + ": " + explain(code));
        return false;
    }
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    out->reserve(static_cast<std::size_t>(size.QuadPart));
    std::vector<char> buffer(1 << 18);
    DWORD got = 0;
    bool ok = true;
    while ((ok = ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr) !=
                 0) &&
           got != 0)
        out->append(buffer.data(), got);
    if (!ok)
    {
        const std::error_code code(static_cast<int>(GetLastError()), std::system_category());
        set_error(error, "cannot read " + text_of(path) + ": " + explain(code));
    }
    CloseHandle(file);
    return ok;
#else
    std::FILE *file = std::fopen(path.c_str(), "rbe"); // e: not for the programs we start
    if (file == nullptr)
    {
        set_error(error, "cannot read " + text_of(path) + ": " +
                             explain(std::error_code(errno, std::generic_category())));
        return false;
    }
    std::vector<char> buffer(1 << 18);
    std::size_t got = 0;
    while ((got = std::fread(buffer.data(), 1, buffer.size(), file)) != 0)
        out->append(buffer.data(), got);
    const bool ok = std::ferror(file) == 0;
    std::fclose(file);
    if (!ok)
        set_error(error, "cannot read " + text_of(path));
    return ok;
#endif
}

bool write_file(const fs::path &path, std::string_view bytes, std::string *error)
{
    static std::atomic<unsigned> count{0};
    std::error_code code;
    if (path.has_parent_path())
        fs::create_directories(path.parent_path(), code);
    fs::path part = path;
    part += format(".%u.part", ++count);
#ifdef _WIN32
    std::FILE *file = _wfopen(part.c_str(), L"wb");
#else
    std::FILE *file = std::fopen(part.c_str(), "wbe");
#endif
    if (file == nullptr)
    {
        set_error(error, "cannot write " + text_of(path) + if_too_long(part));
        return false;
    }
    const bool wrote = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
    if (std::fclose(file) != 0 || !wrote)
    {
        fs::remove(part, code);
        set_error(error, "cannot write all of " + text_of(path));
        return false;
    }
    // A program that is reading the old file can hold the rename up for a moment.
    for (int attempt = 0;; ++attempt)
    {
        fs::rename(part, path, code);
        if (!code)
            return true;
        if (attempt == 40)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    set_error(error, "cannot replace " + text_of(path) + ": " + explain(code));
    std::error_code ignored;
    fs::remove(part, ignored);
    return false;
}

bool size_file(const fs::path &path, std::uint64_t size, std::string *error)
{
    std::error_code code;
    if (path.has_parent_path())
        fs::create_directories(path.parent_path(), code);
    code.clear();
#ifdef _WIN32
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    LARGE_INTEGER end = {};
    end.QuadPart = static_cast<LONGLONG>(size);
    DWORD unused = 0;
    // Marked so first, or Windows sets all of the room aside.
    if (file != INVALID_HANDLE_VALUE)
        DeviceIoControl(file, FSCTL_SET_SPARSE, nullptr, 0, nullptr, 0, &unused, nullptr);
    if (file == INVALID_HANDLE_VALUE || SetFilePointerEx(file, end, nullptr, FILE_BEGIN) == 0 ||
        SetEndOfFile(file) == 0)
        code.assign(static_cast<int>(GetLastError()), std::system_category());
    if (file != INVALID_HANDLE_VALUE)
        CloseHandle(file);
#else
    if (std::FILE *file = std::fopen(path.c_str(), "ab"); file != nullptr)
    {
        std::fclose(file);
        fs::resize_file(path, size, code);
    }
    else
    {
        code.assign(errno, std::generic_category());
    }
#endif
    if (code)
        set_error(error, "cannot make " + text_of(path) + " " + show_size(size) +
                             " large: " + explain(code) + if_too_long(path));
    return !code;
}

bool copy_tree(const fs::path &from, const fs::path &to, Copied *copied, std::string *error)
{
    std::error_code code;
    const fs::file_status status = fs::status(from, code);
    if (!fs::exists(status))
    {
        set_error(error, "there is nothing at " + text_of(from));
        return false;
    }
    if (fs::is_directory(status))
        return copy_folders({from}, to, false, copied, error);
    if (to.has_parent_path())
        fs::create_directories(to.parent_path(), code);
    return copy_one(from, to, copied, error);
}

bool sync_tree(const fs::path &from, const fs::path &to, Copied *copied, std::string *error)
{
    std::error_code code;
    if (!fs::is_directory(from, code))
    {
        set_error(error, "there is no folder at " + text_of(from));
        return false;
    }
    return copy_folders({from}, to, true, copied, error);
}

bool sync_trees(const std::vector<fs::path> &from, const fs::path &to, Copied *copied,
                std::string *error)
{
    return copy_folders(from, to, true, copied, error);
}

bool empty_folder(const fs::path &folder, const fs::path &aside, std::string *error)
{
    if (is_link(folder))
        return remove_tree(folder, error);
    std::error_code code;
    std::vector<fs::path> entries;
    for (const fs::directory_entry &entry : fs::directory_iterator(folder, code))
        entries.push_back(entry.path());
    code.clear();
    if (!remove_tree(aside, error))
        return false;
    fs::create_directories(aside, code);
    for (const fs::path &entry : entries)
    {
        // Windows moves no folder while a file in it is open: a moment later none is.
        for (int attempt = 0; attempt < 3000; ++attempt)
        {
            fs::rename(entry, aside / entry.filename(), code);
            if (!code)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        // One is held open all the time: then the others go as they can.
        if (code && !remove_tree(entry, error))
            return false;
    }
    return remove_tree(aside, error);
}

bool lies_in(const fs::path &path, const fs::path &folder)
{
    std::error_code code;
    const fs::path inside =
        fs::weakly_canonical(path, code).lexically_relative(fs::weakly_canonical(folder, code));
    return !inside.empty() && *inside.begin() != "..";
}

bool is_link(const fs::path &path)
{
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    std::error_code code;
    return fs::is_symlink(fs::symlink_status(path, code));
#endif
}

bool remove_tree(const fs::path &path, std::string *error)
{
    std::error_code code;
    const fs::file_status status = fs::symlink_status(path, code);
    if (status.type() == fs::file_type::not_found)
        return true;
    if (!is_link(path) && fs::is_directory(status))
    {
        std::vector<fs::path> children;
        for (const fs::directory_entry &entry : fs::directory_iterator(path, code))
            children.push_back(entry.path());
        if (code)
        {
            set_error(error, "cannot read the folder " + text_of(path) + ": " + explain(code));
            return false;
        }
        for (const fs::path &child : children)
            if (!remove_tree(child, error))
                return false;
    }
#ifdef _WIN32
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
    // A program that ended a moment ago can still hold its files.
    for (int attempt = 0;; ++attempt)
    {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES)
            return true;
        const bool gone = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0
                              ? RemoveDirectoryW(path.c_str()) != 0
                              : DeleteFileW(path.c_str()) != 0;
        if (gone)
            return true;
        code = std::error_code(static_cast<int>(GetLastError()), std::system_category());
        if (attempt == 60)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
#else
    fs::remove(path, code);
    if (!code)
        return true;
#endif
    set_error(error, "cannot remove " + text_of(path) + ": " + explain(code));
    return false;
}

bool link_folder(const fs::path &target, const fs::path &link, std::string *error)
{
    std::error_code code;
    const fs::path full = fs::absolute(target, code);
    fs::create_directories(link.parent_path(), code);
#ifdef _WIN32
    if (CreateDirectoryW(link.c_str(), nullptr) == 0)
    {
        code = std::error_code(static_cast<int>(GetLastError()), std::system_category());
        set_error(error, "cannot make " + text_of(link) + ": " + explain(code));
        return false;
    }
    const HANDLE folder =
        CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                    FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    std::wstring native = full.lexically_normal().make_preferred().wstring();
    while (native.size() > 3 && native.back() == L'\\')
        native.pop_back();
    const std::wstring substitute = L"\\??\\" + native;
    const std::size_t text_bytes = (substitute.size() + 1 + native.size() + 1) * sizeof(wchar_t);
    std::vector<unsigned char> bytes(offsetof(JunctionData, text) + text_bytes);
    auto *data = reinterpret_cast<JunctionData *>(bytes.data());
    data->tag = IO_REPARSE_TAG_MOUNT_POINT;
    data->data_length = static_cast<WORD>(bytes.size() - offsetof(JunctionData, target_offset));
    data->target_offset = 0;
    data->target_length = static_cast<WORD>(substitute.size() * sizeof(wchar_t));
    data->print_offset = static_cast<WORD>((substitute.size() + 1) * sizeof(wchar_t));
    data->print_length = static_cast<WORD>(native.size() * sizeof(wchar_t));
    std::copy(substitute.begin(), substitute.end(), data->text);
    std::copy(native.begin(), native.end(), data->text + substitute.size() + 1);
    DWORD returned = 0;
    const bool made =
        folder != INVALID_HANDLE_VALUE &&
        DeviceIoControl(folder, FSCTL_SET_REPARSE_POINT, bytes.data(),
                        static_cast<DWORD>(bytes.size()), nullptr, 0, &returned, nullptr) != 0;
    if (!made)
    {
        code = std::error_code(static_cast<int>(GetLastError()), std::system_category());
        set_error(error,
                  "cannot link " + text_of(link) + " to " + text_of(full) + ": " + explain(code));
    }
    if (folder != INVALID_HANDLE_VALUE)
        CloseHandle(folder);
    if (!made)
        RemoveDirectoryW(link.c_str());
    return made;
#else
    fs::create_directory_symlink(full, link, code);
    if (code)
        set_error(error,
                  "cannot link " + text_of(link) + " to " + text_of(full) + ": " + explain(code));
    return !code;
#endif
}

} // namespace tester
