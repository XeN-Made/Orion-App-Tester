// ORION App Tester - The PC's files and errors, for the helper's console functions.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "helper/host.hpp"

#include "base/text.hpp"
#include "helper/bsd.hpp"
#include "helper/world.hpp"

#include <algorithm>
#include <chrono>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace tester::helper
{
namespace
{

using namespace bsd;

struct Pair
{
    int here;
    int there;
};

template <std::size_t Count> int translate(const Pair (&pairs)[Count], int code, int otherwise)
{
    for (const Pair &pair : pairs)
        if (pair.here == code)
            return pair.there;
    return otherwise;
}

#ifdef _WIN32

HANDLE native(Handle handle)
{
    return reinterpret_cast<HANDLE>(handle);
}

// Windows counts from 1601 in steps of 100 ns.
constexpr std::int64_t kEpochGap = 116444736000000000LL;

std::int64_t from_filetime(const FILETIME &time)
{
    const auto ticks =
        static_cast<std::int64_t>((std::uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime);
    return (ticks - kEpochGap) * 100;
}

FILETIME to_filetime(std::int64_t nanoseconds)
{
    const auto ticks = static_cast<std::uint64_t>(nanoseconds / 100 + kEpochGap);
    FILETIME time;
    time.dwHighDateTime = static_cast<DWORD>(ticks >> 32);
    time.dwLowDateTime = static_cast<DWORD>(ticks);
    return time;
}

// Whether the last name of an existing path is spelled this way on the drive.
bool same_capitals(const fs::path &path)
{
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileW(path.c_str(), &found);
    if (search == INVALID_HANDLE_VALUE)
        return true; // not there at all: for the caller to find out
    FindClose(search);
    return path.filename().wstring() == found.cFileName;
}

bool allowed_name(const std::string &name)
{
    if (name.find_first_of("<>:\"|?*\\") != std::string::npos || name.back() == '.' ||
        name.back() == ' ')
        return false;
    return std::none_of(name.begin(), name.end(),
                        [](char c) { return static_cast<unsigned char>(c) < 0x20; });
}

#else

int native(Handle handle)
{
    return static_cast<int>(handle);
}

int file_error(int code)
{
    static constexpr Pair kCodes[] = {{EPERM, kEperm},
                                      {ENOENT, kEnoent},
                                      {EINTR, kEintr},
                                      {EIO, kEio},
                                      {EBADF, kEbadf},
                                      {ENOMEM, kEnomem},
                                      {EACCES, kEacces},
                                      {EFAULT, kEfault},
                                      {EBUSY, kEbusy},
                                      {EEXIST, kEexist},
                                      {EXDEV, kExdev},
                                      {ENOTDIR, kEnotdir},
                                      {EISDIR, kEisdir},
                                      {EINVAL, kEinval},
                                      {EMFILE, kEmfile},
                                      {ENOSPC, kEnospc},
                                      {ESPIPE, kEspipe},
                                      {EROFS, kErofs},
                                      {EPIPE, kEpipe},
                                      {EFBIG, kEfbig},
                                      {EAGAIN, kEagain},
                                      {ENOTEMPTY, kEnotempty},
                                      {ENAMETOOLONG, kEnametoolong}};
    return translate(kCodes, code, kEio);
}

#endif

} // namespace

#ifdef _WIN32

int last_file_error()
{
    static constexpr Pair kCodes[] = {{ERROR_FILE_NOT_FOUND, kEnoent},
                                      {ERROR_PATH_NOT_FOUND, kEnoent},
                                      {ERROR_INVALID_NAME, kEnoent},
                                      {ERROR_BAD_PATHNAME, kEnoent},
                                      {ERROR_INVALID_DRIVE, kEnoent},
                                      {ERROR_ACCESS_DENIED, kEacces},
                                      {ERROR_SHARING_VIOLATION, kEacces},
                                      {ERROR_LOCK_VIOLATION, kEacces},
                                      {ERROR_FILE_EXISTS, kEexist},
                                      {ERROR_ALREADY_EXISTS, kEexist},
                                      {ERROR_DIR_NOT_EMPTY, kEnotempty},
                                      {ERROR_DISK_FULL, kEnospc},
                                      {ERROR_HANDLE_DISK_FULL, kEnospc},
                                      {ERROR_DIRECTORY, kEnotdir},
                                      {ERROR_FILENAME_EXCED_RANGE, kEnametoolong},
                                      {ERROR_NEGATIVE_SEEK, kEinval},
                                      {ERROR_INVALID_PARAMETER, kEinval},
                                      {ERROR_NOT_SAME_DEVICE, kExdev},
                                      {ERROR_INVALID_HANDLE, kEbadf},
                                      {ERROR_WRITE_PROTECT, kErofs},
                                      {ERROR_TOO_MANY_OPEN_FILES, kEmfile}};
    return translate(kCodes, static_cast<int>(GetLastError()), kEio);
}

int last_socket_error()
{
    static constexpr Pair kCodes[] = {{WSAEINTR, kEintr},
                                      {WSAEACCES, kEacces},
                                      {WSAEFAULT, kEfault},
                                      {WSAEINVAL, kEinval},
                                      {WSAEMFILE, kEmfile},
                                      {WSAEWOULDBLOCK, kEagain},
                                      {WSAEINPROGRESS, kEinprogress},
                                      {WSAEALREADY, kEalready},
                                      {WSAENOTSOCK, kEnotsock},
                                      {WSAEDESTADDRREQ, kEdestaddrreq},
                                      {WSAEMSGSIZE, kEmsgsize},
                                      {WSAEPROTOTYPE, kEprototype},
                                      {WSAENOPROTOOPT, kEnoprotoopt},
                                      {WSAEPROTONOSUPPORT, kEprotonosupport},
                                      {WSAEOPNOTSUPP, kEopnotsupp},
                                      {WSAEAFNOSUPPORT, kEafnosupport},
                                      {WSAEADDRINUSE, kEaddrinuse},
                                      {WSAEADDRNOTAVAIL, kEaddrnotavail},
                                      {WSAENETDOWN, kEnetdown},
                                      {WSAENETUNREACH, kEnetunreach},
                                      {WSAECONNABORTED, kEconnaborted},
                                      {WSAECONNRESET, kEconnreset},
                                      {WSAENOBUFS, kEnobufs},
                                      {WSAEISCONN, kEisconn},
                                      {WSAENOTCONN, kEnotconn},
                                      {WSAESHUTDOWN, kEpipe},
                                      {WSAETIMEDOUT, kEtimedout},
                                      {WSAECONNREFUSED, kEconnrefused},
                                      {WSAEHOSTUNREACH, kEhostunreach}};
    return translate(kCodes, WSAGetLastError(), kEio);
}

int host_open(const fs::path &path, int flags, Handle *handle)
{
    const int access = flags & kAccessMask;
    DWORD wanted = access == kReadOnly    ? GENERIC_READ
                   : access == kWriteOnly ? GENERIC_WRITE
                                          : GENERIC_READ | GENERIC_WRITE;
    const DWORD attributes = GetFileAttributesW(path.c_str());
    const bool folder =
        attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (folder && access != kReadOnly)
        return kEisdir;
    if ((flags & kDirectory) != 0 && attributes != INVALID_FILE_ATTRIBUTES && !folder)
        return kEnotdir;
    const bool create = (flags & kCreate) != 0;
    const DWORD how = create && (flags & kExclusive) != 0 ? CREATE_NEW
                      : create                            ? OPEN_ALWAYS
                                                          : OPEN_EXISTING;
    if ((flags & kTruncate) != 0)
        wanted |= GENERIC_WRITE;
    // Shared in every way: on the console a file may be replaced or removed while it is open.
    const HANDLE made =
        CreateFileW(path.c_str(), wanted, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, how, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (made == INVALID_HANDLE_VALUE)
        return last_file_error();
    if ((flags & kTruncate) != 0 && !folder)
        SetEndOfFile(made); // the handle is at the start of the file
    *handle = reinterpret_cast<Handle>(made);
    return 0;
}

void host_close(Handle handle)
{
    CloseHandle(native(handle));
}

int host_facts(Handle handle, Facts *facts)
{
    BY_HANDLE_FILE_INFORMATION info{};
    if (GetFileInformationByHandle(native(handle), &info) == 0)
        return last_file_error();
    facts->folder = (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    facts->id = (std::uint64_t{info.nFileIndexHigh} << 32) | info.nFileIndexLow;
    facts->size = facts->folder ? 0 : (std::uint64_t{info.nFileSizeHigh} << 32) | info.nFileSizeLow;
    facts->links = info.nNumberOfLinks;
    facts->accessed = from_filetime(info.ftLastAccessTime);
    facts->modified = from_filetime(info.ftLastWriteTime);
    facts->changed = facts->modified;
    facts->born = from_filetime(info.ftCreationTime);
    return 0;
}

int host_facts(const fs::path &path, Facts *facts)
{
    const HANDLE handle = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return last_file_error();
    const int code = host_facts(reinterpret_cast<Handle>(handle), facts);
    CloseHandle(handle);
    return code;
}

int host_read(Handle handle, void *buffer, std::uint64_t size, std::int64_t offset,
              std::int64_t *got)
{
    *got = 0;
    while (size != 0)
    {
        OVERLAPPED place{};
        place.Offset = static_cast<DWORD>(offset);
        place.OffsetHigh = static_cast<DWORD>(offset >> 32);
        DWORD piece = 0;
        const auto step = static_cast<DWORD>(std::min<std::uint64_t>(size, 1u << 30));
        if (ReadFile(native(handle), buffer, step, &piece, &place) == 0)
        {
            if (GetLastError() == ERROR_HANDLE_EOF)
                return 0;
            return last_file_error();
        }
        *got += piece;
        if (piece < step)
            return 0;
        buffer = static_cast<char *>(buffer) + piece;
        offset += piece;
        size -= piece;
    }
    return 0;
}

int host_write(Handle handle, const void *buffer, std::uint64_t size, std::int64_t offset,
               std::int64_t *wrote)
{
    *wrote = 0;
    while (size != 0)
    {
        OVERLAPPED place{};
        // All ones: at the end, decided at the moment of writing.
        place.Offset = offset < 0 ? 0xFFFFFFFF : static_cast<DWORD>(offset + *wrote);
        place.OffsetHigh = offset < 0 ? 0xFFFFFFFF : static_cast<DWORD>((offset + *wrote) >> 32);
        DWORD piece = 0;
        const auto step = static_cast<DWORD>(std::min<std::uint64_t>(size, 1u << 30));
        if (WriteFile(native(handle), static_cast<const char *>(buffer) + *wrote, step, &piece,
                      &place) == 0)
            return last_file_error();
        *wrote += piece;
        size -= piece;
    }
    return 0;
}

int host_truncate(Handle handle, std::int64_t size)
{
    FILE_END_OF_FILE_INFO end{};
    end.EndOfFile.QuadPart = size;
    return SetFileInformationByHandle(native(handle), FileEndOfFileInfo, &end, sizeof(end)) != 0
               ? 0
               : last_file_error();
}

int host_flush(Handle handle)
{
    FlushFileBuffers(native(handle));
    return 0;
}

int host_make_folder(const fs::path &path)
{
    return CreateDirectoryW(path.c_str(), nullptr) != 0 ? 0 : last_file_error();
}

int host_remove_file(const fs::path &path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return last_file_error();
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        return kEperm; // FreeBSD's answer for a folder
    std::error_code code;
    fs::remove(path, code); // goes at once, also while another program has it open
    if (!code)
        return 0;
    SetLastError(static_cast<DWORD>(code.value()));
    return last_file_error();
}

int host_remove_folder(const fs::path &path)
{
    return RemoveDirectoryW(path.c_str()) != 0 ? 0 : last_file_error();
}

int host_rename(const fs::path &from, const fs::path &to)
{
    const DWORD source = GetFileAttributesW(from.c_str());
    const DWORD target = GetFileAttributesW(to.c_str());
    if (source == INVALID_FILE_ATTRIBUTES)
        return last_file_error();
    const bool source_folder = (source & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (target != INVALID_FILE_ATTRIBUTES)
    {
        const bool target_folder = (target & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (target_folder && !source_folder)
            return kEisdir;
        if (!target_folder && source_folder)
            return kEnotdir;
        // Over an empty folder is allowed on the console, not on Windows.
        if (target_folder && RemoveDirectoryW(to.c_str()) == 0)
            return last_file_error();
    }
    // Replaces a file that is open, as the console does. Another program that opened it
    // without allowing that holds it up; most let go within a moment.
    for (int attempt = 0;; ++attempt)
    {
        const HANDLE handle = CreateFileW(
            from.c_str(), DELETE | SYNCHRONIZE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        BOOL done = FALSE;
        if (handle != INVALID_HANDLE_VALUE)
        {
            const std::wstring name = to.wstring();
            std::vector<unsigned char> bytes(sizeof(FILE_RENAME_INFO) +
                                             name.size() * sizeof(wchar_t));
            auto *info = reinterpret_cast<FILE_RENAME_INFO *>(bytes.data());
            info->Flags = FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS;
            info->FileNameLength = static_cast<DWORD>(name.size() * sizeof(wchar_t));
            std::copy(name.begin(), name.end(), info->FileName);
            done = SetFileInformationByHandle(handle, FileRenameInfoEx, info,
                                              static_cast<DWORD>(bytes.size()));
            const DWORD code = GetLastError();
            CloseHandle(handle);
            SetLastError(code);
        }
        // A drive that does not know this way of renaming (FAT) gets the plain one.
        if (done == 0)
            done = MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING);
        if (done != 0)
            return 0;
        const int code = last_file_error();
        if (code != kEacces || attempt == 20)
            return code;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
}

int host_set_times(const fs::path &path, std::int64_t accessed, std::int64_t modified)
{
    const HANDLE handle = CreateFileW(path.c_str(), FILE_WRITE_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return last_file_error();
    const FILETIME access = to_filetime(accessed);
    const FILETIME write = to_filetime(modified);
    const int code = SetFileTime(handle, nullptr, &access, &write) != 0 ? 0 : last_file_error();
    CloseHandle(handle);
    return code;
}

#else

int last_file_error()
{
    return file_error(errno);
}

int last_socket_error()
{
    static constexpr Pair kCodes[] = {
        {EINPROGRESS, kEinprogress},   {EALREADY, kEalready},
        {ENOTSOCK, kEnotsock},         {EDESTADDRREQ, kEdestaddrreq},
        {EMSGSIZE, kEmsgsize},         {EPROTOTYPE, kEprototype},
        {ENOPROTOOPT, kEnoprotoopt},   {EPROTONOSUPPORT, kEprotonosupport},
        {EOPNOTSUPP, kEopnotsupp},     {EAFNOSUPPORT, kEafnosupport},
        {EADDRINUSE, kEaddrinuse},     {EADDRNOTAVAIL, kEaddrnotavail},
        {ENETDOWN, kEnetdown},         {ENETUNREACH, kEnetunreach},
        {ECONNABORTED, kEconnaborted}, {ECONNRESET, kEconnreset},
        {ENOBUFS, kEnobufs},           {EISCONN, kEisconn},
        {ENOTCONN, kEnotconn},         {ETIMEDOUT, kEtimedout},
        {ECONNREFUSED, kEconnrefused}, {EHOSTUNREACH, kEhostunreach}};
    const int code = errno;
    return translate(kCodes, code, file_error(code));
}

int host_open(const fs::path &path, int flags, Handle *handle)
{
    int own = O_CLOEXEC;
    const int access = flags & kAccessMask;
    own |= access == kReadOnly ? O_RDONLY : access == kWriteOnly ? O_WRONLY : O_RDWR;
    own |= (flags & kCreate) != 0 ? O_CREAT : 0;
    own |= (flags & kExclusive) != 0 ? O_EXCL : 0;
    own |= (flags & kTruncate) != 0 ? O_TRUNC : 0;
    own |= (flags & kDirectory) != 0 ? O_DIRECTORY : 0;
    const int made = open(path.c_str(), own, 0666);
    if (made < 0)
        return last_file_error();
    *handle = static_cast<Handle>(made);
    return 0;
}

void host_close(Handle handle)
{
    close(native(handle));
}

static void take_facts(const struct stat &info, Facts *facts)
{
    const auto time = [](const timespec &value)
    { return std::int64_t{value.tv_sec} * 1000000000 + value.tv_nsec; };
    facts->folder = S_ISDIR(info.st_mode);
    facts->id = info.st_ino;
    facts->size = facts->folder ? 0 : static_cast<std::uint64_t>(info.st_size);
    facts->links = static_cast<std::uint32_t>(info.st_nlink);
    facts->accessed = time(info.st_atim);
    facts->modified = time(info.st_mtim);
    facts->changed = time(info.st_ctim);
    facts->born = facts->changed;
}

int host_facts(Handle handle, Facts *facts)
{
    struct stat info = {};
    if (fstat(native(handle), &info) != 0)
        return last_file_error();
    take_facts(info, facts);
    return 0;
}

int host_facts(const fs::path &path, Facts *facts)
{
    struct stat info = {};
    if (stat(path.c_str(), &info) != 0)
        return last_file_error();
    take_facts(info, facts);
    return 0;
}

int host_read(Handle handle, void *buffer, std::uint64_t size, std::int64_t offset,
              std::int64_t *got)
{
    *got = 0;
    while (size != 0)
    {
        const ssize_t piece =
            pread(native(handle), static_cast<char *>(buffer) + *got, size, offset + *got);
        if (piece < 0 && errno == EINTR)
            continue;
        if (piece < 0)
            return last_file_error();
        if (piece == 0)
            return 0;
        *got += piece;
        size -= static_cast<std::uint64_t>(piece);
    }
    return 0;
}

int host_write(Handle handle, const void *buffer, std::uint64_t size, std::int64_t offset,
               std::int64_t *wrote)
{
    *wrote = 0;
    if (offset < 0)
    {
        struct stat info = {};
        if (fstat(native(handle), &info) != 0)
            return last_file_error();
        offset = info.st_size;
    }
    while (size != 0)
    {
        const ssize_t piece = pwrite(native(handle), static_cast<const char *>(buffer) + *wrote,
                                     size, offset + *wrote);
        if (piece < 0 && errno == EINTR)
            continue;
        if (piece < 0)
            return last_file_error();
        *wrote += piece;
        size -= static_cast<std::uint64_t>(piece);
    }
    return 0;
}

int host_truncate(Handle handle, std::int64_t size)
{
    return ftruncate(native(handle), size) == 0 ? 0 : last_file_error();
}

int host_flush(Handle handle)
{
    fsync(native(handle));
    return 0;
}

int host_make_folder(const fs::path &path)
{
    return mkdir(path.c_str(), 0777) == 0 ? 0 : last_file_error();
}

int host_remove_file(const fs::path &path)
{
    struct stat info = {};
    if (lstat(path.c_str(), &info) != 0)
        return last_file_error();
    if (S_ISDIR(info.st_mode))
        return kEperm; // FreeBSD's answer for a folder
    return unlink(path.c_str()) == 0 ? 0 : last_file_error();
}

int host_remove_folder(const fs::path &path)
{
    return rmdir(path.c_str()) == 0 ? 0 : last_file_error();
}

int host_rename(const fs::path &from, const fs::path &to)
{
    return rename(from.c_str(), to.c_str()) == 0 ? 0 : last_file_error();
}

int host_set_times(const fs::path &path, std::int64_t accessed, std::int64_t modified)
{
    const auto time = [](std::int64_t value)
    {
        return timespec{static_cast<time_t>(value / 1000000000),
                        static_cast<long>(value % 1000000000)};
    };
    const timespec times[2] = {time(accessed), time(modified)};
    return utimensat(AT_FDCWD, path.c_str(), times, 0) == 0 ? 0 : last_file_error();
}

#endif

std::string full_path(const char *console_path)
{
    std::vector<std::string> names;
    for (const std::string &name : split(console_path, '/'))
    {
        if (name.empty() || name == ".")
            continue;
        if (name != "..")
            names.push_back(name);
        else if (!names.empty())
            names.pop_back();
    }
    std::string out;
    for (const std::string &name : names)
        out += "/" + name;
    return out.empty() ? "/" : out;
}

int on_pc(const char *console_path, fs::path *path)
{
    if (console_path == nullptr)
        return kEfault;
    if (*console_path == '\0')
        return kEnoent;
    const std::string full = full_path(console_path);
    if (full.size() > 1023)
        return kEnametoolong;
    std::vector<std::string> names = split(std::string_view(full).substr(1), '/');
    if (names.size() == 1 && names[0].empty())
        names.clear();
    // What the app calls /app0 and /download0 exists only for the app. Everyone else
    // sees them through its sandbox.
    const std::string sandbox = world().app + "_000";
    if (!names.empty() && (names[0] == "app0" || names[0] == "download0"))
    {
        world().note(Kind::warning,
                     world().name + " looks for " + full +
                         ", which only the app itself can see; a helper finds it at /mnt/sandbox/" +
                         sandbox + full);
        return kEnoent;
    }
    if (names.size() >= 3 && names[0] == "mnt" && names[1] == "sandbox" && names[2] == sandbox)
        names.erase(names.begin(), names.begin() + 3);
    *path = world().root;
    // Where the app is installed is a link to its /app0 here. Straight there instead: Windows
    // keeps what packaged programs make through a link below AppData in a place of their own.
    if (names.size() >= 3 && names[0] == "data" && names[1] == "homebrew" &&
        names[2] == world().app)
    {
        names.erase(names.begin(), names.begin() + 3);
        *path /= "app0";
    }
#ifdef _WIN32
    // USB drives keep names the way Windows does; the console's own drive does not.
    const bool strict = !(names.size() >= 2 && names[0] == "mnt" && names[1].starts_with("usb"));
#endif
    for (const std::string &name : names)
    {
        *path /= path_of(name);
#ifdef _WIN32
        if (!allowed_name(name))
        {
            world().note(Kind::warning, world().name + " uses the name \"" + name +
                                            "\", which a console allows and Windows does not: this "
                                            "part cannot be tested here");
            return kEinval;
        }
        if (strict && !same_capitals(*path))
        {
            world().note(
                Kind::warning,
                world().name + " looks for " + full + ", but \"" + name +
                    "\" is spelled with other capitals there: on a console it does not exist");
            return kEnoent;
        }
#endif
    }
    return 0;
}

} // namespace tester::helper
