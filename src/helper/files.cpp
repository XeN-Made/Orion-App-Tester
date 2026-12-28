// ORION App Tester - Files and folders, as a helper program sees them.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/text.hpp"
#include "helper/host.hpp"
#include "helper/world.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>

namespace tester::helper
{
namespace
{

using namespace bsd;

struct Descriptors
{
    std::mutex mutex;
    std::map<int, std::shared_ptr<Open>> open;
};

Descriptors &descriptors()
{
    static Descriptors *const all = []
    {
        auto *made = new Descriptors;
        // The payload's output goes back over the connection it came in on.
        for (int number = 0; number < 3; ++number)
        {
            auto output = std::make_shared<Open>();
            output->is = Open::Is::output;
            output->flags = kReadWrite;
            made->open[number] = output;
        }
        return made;
    }();
    return *all;
}

Timespec time_of(std::int64_t nanoseconds)
{
    return {nanoseconds / 1000000000, nanoseconds % 1000000000};
}

void fill_stat(const Facts &facts, Stat *out)
{
    *out = Stat{};
    out->device = 1;
    out->inode = static_cast<std::uint32_t>(facts.id ^ (facts.id >> 32));
    // Everything ORION or a homebrew loader makes is open to all; the PC keeps no such rights.
    out->mode = static_cast<std::uint16_t>((facts.folder ? kModeFolder : kModeFile) | 0777);
    out->links = static_cast<std::uint16_t>(facts.links);
    out->accessed = time_of(facts.accessed);
    out->modified = time_of(facts.modified);
    out->changed = time_of(facts.changed);
    out->born = time_of(facts.born);
    out->size = static_cast<std::int64_t>(facts.size);
    out->blocks = static_cast<std::int64_t>((facts.size + 511) / 512);
    out->block_size = 0x8000;
}

// ---- Room on a drive: the test says how much is free, and what helpers write takes of it ----

// The room a file takes, which its drive has again once it is gone.
std::uint64_t room_of(const fs::path &file)
{
    Facts facts;
    return host_facts(file, &facts) == 0 && !facts.folder && facts.links == 1 ? facts.size : 0;
}

void give_room(const std::string &path, std::uint64_t bytes)
{
    if (bytes != 0)
        world().ask({"give", path, std::to_string(bytes)});
}

// As much of a write as there is room for: what makes the file longer needs some.
int write_at(const Open &open, const void *buffer, std::uint64_t size, std::int64_t offset,
             std::int64_t *wrote)
{
    Facts facts;
    if (size != 0 && host_facts(open.handle, &facts) == 0)
    {
        const std::uint64_t end =
            size + (offset < 0 ? facts.size : static_cast<std::uint64_t>(offset));
        const std::uint64_t needed = end > facts.size ? std::min(end - facts.size, size) : 0;
        const std::int64_t given =
            needed == 0 ? 0 : world().ask_number({"take", open.path, std::to_string(needed)});
        if (given >= 0 && static_cast<std::uint64_t>(given) < needed)
            size -= needed - static_cast<std::uint64_t>(given);
        if (size == 0)
            return kEnospc;
    }
    return host_write(open.handle, buffer, size, offset, wrote);
}

// open() and fcntl() have "..." at their end; whole numbers arrive the same way without it.
CONSOLE int c_open(const char *path, int flags, int)
{
    fs::path where;
    if (const int code = on_pc(path, &where); code != 0)
        return fail(code);
    auto open = std::make_shared<Open>();
    open->path = full_path(path);
    open->flags = flags;
    const std::uint64_t emptied = (flags & kTruncate) != 0 ? room_of(where) : 0;
    if (const int code = host_open(where, flags, &open->handle); code != 0)
        return fail(code);
    give_room(open->path, emptied);
    Facts facts;
    if (host_facts(open->handle, &facts) == 0 && facts.folder)
        open->is = Open::Is::folder;
    return add_descriptor(std::move(open));
}

CONSOLE int c_close(int number)
{
    return close_descriptor(number) ? 0 : fail(kEbadf);
}

CONSOLE std::int64_t c_pread(int number, void *buffer, std::uint64_t size, std::int64_t offset)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr || (open->flags & kAccessMask) == kWriteOnly)
        return fail(kEbadf);
    if (open->is == Open::Is::folder)
        return fail(kEisdir);
    if (open->is != Open::Is::file)
        return fail(kEspipe);
    if (offset < 0)
        return fail(kEinval);
    std::int64_t got = 0;
    const int code = host_read(open->handle, buffer, size, offset, &got);
    return code != 0 ? fail(code) : got;
}

CONSOLE std::int64_t c_pwrite(int number, const void *buffer, std::uint64_t size,
                              std::int64_t offset)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr || (open->flags & kAccessMask) == kReadOnly)
        return fail(kEbadf);
    if (open->is != Open::Is::file)
        return fail(kEspipe);
    if (offset < 0)
        return fail(kEinval);
    std::int64_t wrote = 0;
    const int code = write_at(*open, buffer, size, offset, &wrote);
    return code != 0 ? fail(code) : wrote;
}

} // namespace

// Shared with stdio and the sockets, which read() and write() reach too.
CONSOLE std::int64_t socket_receive(int number, void *buffer, std::uint64_t size, int flags);
CONSOLE std::int64_t socket_send(int number, const void *buffer, std::uint64_t size, int flags);

CONSOLE std::int64_t c_read(int number, void *buffer, std::uint64_t size)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr || (open->flags & kAccessMask) == kWriteOnly)
        return fail(kEbadf);
    if (open->is == Open::Is::socket)
        return socket_receive(number, buffer, size, 0);
    if (open->is == Open::Is::output)
        return 0; // nobody types anything
    if (open->is == Open::Is::folder)
        return fail(kEisdir);
    const std::lock_guard lock(open->mutex);
    std::int64_t got = 0;
    const int code = host_read(open->handle, buffer, size, open->offset, &got);
    open->offset += got;
    return code != 0 && got == 0 ? fail(code) : got;
}

CONSOLE std::int64_t c_write(int number, const void *buffer, std::uint64_t size)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr || (open->flags & kAccessMask) == kReadOnly)
        return fail(kEbadf);
    if (open->is == Open::Is::socket)
        return socket_send(number, buffer, size, 0);
    if (open->is == Open::Is::output)
    {
        std::fwrite(buffer, 1, size, stdout);
        std::fflush(stdout);
        return static_cast<std::int64_t>(size);
    }
    const std::lock_guard lock(open->mutex);
    const bool append = (open->flags & kAppend) != 0;
    std::int64_t wrote = 0;
    const int code = write_at(*open, buffer, size, append ? -1 : open->offset, &wrote);
    if (append)
    {
        Facts facts;
        if (host_facts(open->handle, &facts) == 0)
            open->offset = static_cast<std::int64_t>(facts.size);
    }
    else
        open->offset += wrote;
    return code != 0 && wrote == 0 ? fail(code) : wrote;
}

CONSOLE std::int64_t c_lseek(int number, std::int64_t offset, int from)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr)
        return fail(kEbadf);
    if (open->is != Open::Is::file && open->is != Open::Is::folder)
        return fail(kEspipe);
    const std::lock_guard lock(open->mutex);
    if (open->is == Open::Is::folder) // only back to its first entry
        return from == 0 && offset == 0 ? open->offset = 0 : fail(kEinval);
    std::int64_t base = 0;
    if (from == 1)
        base = open->offset;
    else if (from == 2)
    {
        Facts facts;
        if (const int code = host_facts(open->handle, &facts); code != 0)
            return fail(code);
        base = static_cast<std::int64_t>(facts.size);
    }
    else if (from != 0)
        return fail(kEinval);
    if (base + offset < 0)
        return fail(kEinval);
    return open->offset = base + offset;
}

namespace
{

template <typename Function> std::int64_t each_piece(const Iovec *pieces, int count, Function one)
{
    std::int64_t total = 0;
    for (int i = 0; i < count; ++i)
    {
        const std::int64_t done = one(pieces[i]);
        if (done < 0)
            return total != 0 ? total : -1;
        total += done;
        if (static_cast<std::uint64_t>(done) < pieces[i].size)
            break;
    }
    return total;
}

CONSOLE std::int64_t c_readv(int number, const Iovec *pieces, int count)
{
    return each_piece(pieces, count,
                      [&](const Iovec &piece) { return c_read(number, piece.base, piece.size); });
}

CONSOLE std::int64_t c_writev(int number, const Iovec *pieces, int count)
{
    return each_piece(pieces, count,
                      [&](const Iovec &piece) { return c_write(number, piece.base, piece.size); });
}

CONSOLE int c_stat(const char *path, Stat *out)
{
    fs::path where;
    if (const int code = on_pc(path, &where); code != 0)
        return fail(code);
    Facts facts;
    if (const int code = host_facts(where, &facts); code != 0)
        return fail(code);
    fill_stat(facts, out);
    return 0;
}

CONSOLE int c_fstat(int number, Stat *out)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr)
        return fail(kEbadf);
    Facts facts;
    if (open->is == Open::Is::file || open->is == Open::Is::folder)
        if (const int code = host_facts(open->handle, &facts); code != 0)
            return fail(code);
    fill_stat(facts, out);
    if (open->is == Open::Is::socket)
        out->mode = 0140666;
    else if (open->is == Open::Is::output)
        out->mode = 0020666;
    return 0;
}

CONSOLE int c_access(const char *path, int)
{
    fs::path where;
    if (const int code = on_pc(path, &where); code != 0)
        return fail(code);
    Facts facts;
    const int code = host_facts(where, &facts);
    return code != 0 ? fail(code) : 0;
}

template <int (*Operation)(const fs::path &)> CONSOLE int one_path(const char *path)
{
    fs::path where;
    if (const int code = on_pc(path, &where); code != 0)
        return fail(code);
    const int code = Operation(where);
    return code != 0 ? fail(code) : 0;
}

CONSOLE int c_mkdir(const char *path, int)
{
    return one_path<host_make_folder>(path);
}

CONSOLE int c_unlink(const char *path)
{
    fs::path where;
    if (const int code = on_pc(path, &where); code != 0)
        return fail(code);
    const std::uint64_t room = room_of(where);
    if (const int code = host_remove_file(where); code != 0)
        return fail(code);
    give_room(full_path(path), room);
    return 0;
}

CONSOLE int c_remove(const char *path)
{
    fs::path where;
    if (const int code = on_pc(path, &where); code != 0)
        return fail(code);
    Facts facts;
    if (const int code = host_facts(where, &facts); code != 0)
        return fail(code);
    return facts.folder ? one_path<host_remove_folder>(path) : c_unlink(path);
}

CONSOLE int c_rename(const char *from, const char *to)
{
    fs::path source;
    fs::path target;
    if (const int code = on_pc(from, &source); code != 0)
        return fail(code);
    if (const int code = on_pc(to, &target); code != 0)
        return fail(code);
    // Two drives of a console are two folders of one drive here, where a
    // rename between them would work.
    const auto drive = [](const std::string &path)
    {
        const std::vector<std::string> names = split(path, '/');
        return names.size() > 2 && names[1] == "mnt" ? names[2] : std::string();
    };
    if (drive(full_path(from)) != drive(full_path(to)))
        return fail(kExdev);
    const std::uint64_t room = source == target ? 0 : room_of(target);
    if (const int code = host_rename(source, target); code != 0)
        return fail(code);
    give_room(full_path(to), room);
    return 0;
}

CONSOLE int c_ftruncate(int number, std::int64_t size)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr || open->is != Open::Is::file)
        return fail(open == nullptr ? kEbadf : kEinval);
    Facts before;
    host_facts(open->handle, &before);
    if (const int code = host_truncate(open->handle, size); code != 0)
        return fail(code);
    if (const auto now = static_cast<std::uint64_t>(size); now < before.size)
        give_room(open->path, before.size - now);
    return 0;
}

CONSOLE int c_truncate(const char *path, std::int64_t size)
{
    const int number = c_open(path, kWriteOnly, 0);
    if (number < 0)
        return -1;
    const int result = c_ftruncate(number, size);
    c_close(number);
    return result;
}

CONSOLE int c_fsync(int number)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr)
        return fail(kEbadf);
    if (open->is == Open::Is::file && (open->flags & kAccessMask) != kReadOnly)
        host_flush(open->handle);
    return 0;
}

// The PC keeps no such rights: accepted as long as the file is there.
CONSOLE int c_chmod(const char *path, int)
{
    return c_access(path, 0);
}

CONSOLE int c_fchmod(int number, int)
{
    return descriptor(number) != nullptr ? 0 : fail(kEbadf);
}

CONSOLE int c_chown(const char *path, unsigned, unsigned)
{
    return c_access(path, 0);
}

CONSOLE int c_fchown(int number, unsigned, unsigned)
{
    return c_fchmod(number, 0);
}

CONSOLE int c_umask(int)
{
    return 0;
}

int set_times(const char *path, std::int64_t accessed, std::int64_t modified)
{
    fs::path where;
    if (const int code = on_pc(path, &where); code != 0)
        return fail(code);
    const int code = host_set_times(where, accessed, modified);
    return code != 0 ? fail(code) : 0;
}

CONSOLE int c_utime(const char *path, const Utimbuf *times)
{
    const std::int64_t now = wall_clock();
    return times == nullptr
               ? set_times(path, now, now)
               : set_times(path, times->accessed * 1000000000, times->modified * 1000000000);
}

CONSOLE int c_utimes(const char *path, const Timeval *times)
{
    const std::int64_t now = wall_clock();
    const auto nanoseconds = [](const Timeval &time)
    { return time.seconds * 1000000000 + time.microseconds * 1000; };
    return times == nullptr ? set_times(path, now, now)
                            : set_times(path, nanoseconds(times[0]), nanoseconds(times[1]));
}

CONSOLE int c_dup(int number)
{
    std::shared_ptr<Open> open = descriptor(number);
    return open != nullptr ? add_descriptor(std::move(open)) : fail(kEbadf);
}

CONSOLE int c_dup2(int from, int to)
{
    std::shared_ptr<Open> open = descriptor(from);
    if (open == nullptr || to < 0)
        return fail(kEbadf);
    set_descriptor(to, std::move(open));
    return to;
}

CONSOLE int c_flock(int number, int)
{
    return descriptor(number) != nullptr ? 0 : fail(kEbadf);
}

// ---- Folders ----

struct Folder
{
    int number = -1;
    std::vector<Dirent> entries;
    std::size_t next = 0;
};

// What lies beside the console's folders on the PC and is not the console's.
bool of_the_tester(const std::string &name)
{
    static constexpr const char *kNames[] = {
        "app",    "app.exe",   "libs",         "app0",
        "devlog", "download0", "shader_cache", "ps5test-console.txt"};
    return std::any_of(std::begin(kNames), std::end(kNames),
                       [&](const char *own) { return name == own; }) ||
           name.ends_with(".json");
}

Dirent entry_of(const std::string &name, bool folder, std::uint32_t inode)
{
    Dirent entry{};
    const std::size_t length = std::min<std::size_t>(name.size(), 255);
    entry.inode = inode;
    entry.type = folder ? kTypeFolder : kTypeFile;
    entry.name_length = static_cast<std::uint8_t>(length);
    std::memcpy(entry.name, name.data(), length);
    entry.length = static_cast<std::uint16_t>((8 + length + 1 + 3) & ~std::size_t{3});
    return entry;
}

std::vector<Dirent> entries_in(const fs::path &where, const std::string &console_path)
{
    std::vector<Dirent> entries = {entry_of(".", true, 1), entry_of("..", true, 1)};
    std::error_code trouble;
    std::vector<fs::directory_entry> found;
    for (const fs::directory_entry &entry : fs::directory_iterator(where, trouble))
        found.push_back(entry);
    // In a fixed order, so that a test runs the same way each time.
    std::sort(found.begin(), found.end());
    std::uint32_t inode = 2;
    for (const fs::directory_entry &entry : found)
    {
        const std::string name = text_of(entry.path().filename());
        if (console_path != "/" || !of_the_tester(name))
            entries.push_back(entry_of(name, entry.is_directory(trouble), ++inode));
    }
    return entries;
}

CONSOLE std::int64_t c_getdirentries(int number, char *buffer, std::uint64_t size,
                                     std::int64_t *position)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr || (open->flags & kAccessMask) == kWriteOnly)
        return fail(kEbadf);
    if (open->is != Open::Is::folder)
        return fail(kEinval);
    const std::lock_guard lock(open->mutex);
    if (open->offset == 0)
    {
        fs::path where;
        if (const int code = on_pc(open->path.c_str(), &where); code != 0)
            return fail(code);
        open->entries = entries_in(where, open->path);
    }
    if (position != nullptr)
        *position = open->offset;
    std::size_t used = 0;
    auto next = static_cast<std::size_t>(open->offset);
    for (; next < open->entries.size() && used + open->entries[next].length <= size; ++next)
    {
        std::memcpy(buffer + used, &open->entries[next], open->entries[next].length);
        used += open->entries[next].length;
    }
    if (used == 0 && next < open->entries.size())
        return fail(kEinval); // no room for a single one
    open->offset = static_cast<std::int64_t>(next);
    return static_cast<std::int64_t>(used);
}

CONSOLE std::int64_t c_getdents(int number, char *buffer, std::uint64_t size)
{
    return c_getdirentries(number, buffer, size, nullptr);
}

CONSOLE Folder *c_opendir(const char *path)
{
    fs::path where;
    Facts facts;
    int code = on_pc(path, &where);
    if (code == 0)
        code = host_facts(where, &facts);
    if (code == 0 && !facts.folder)
        code = kEnotdir;
    if (code != 0)
    {
        fail(code);
        return nullptr;
    }
    const int number = c_open(path, kReadOnly | kDirectory, 0);
    if (number < 0)
        return nullptr;
    auto *folder = new Folder;
    folder->number = number;
    folder->entries = entries_in(where, full_path(path));
    return folder;
}

CONSOLE Dirent *c_readdir(Folder *folder)
{
    return folder != nullptr && folder->next < folder->entries.size()
               ? &folder->entries[folder->next++]
               : nullptr;
}

CONSOLE int c_readdir_r(Folder *folder, Dirent *entry, Dirent **result)
{
    const Dirent *next = c_readdir(folder);
    *result = next != nullptr ? entry : nullptr;
    if (next != nullptr)
        *entry = *next;
    return 0;
}

CONSOLE void c_rewinddir(Folder *folder)
{
    folder->next = 0;
}

CONSOLE int c_dirfd(const Folder *folder)
{
    return folder->number;
}

CONSOLE int c_closedir(Folder *folder)
{
    if (folder == nullptr)
        return fail(kEbadf);
    c_close(folder->number);
    delete folder;
    return 0;
}

// ---- Drives ----

struct Drive
{
    std::uint64_t total = 0, available = 0;
    std::string on;
};

// The size of the drive a path is on, which the test decides.
int drive_of(const char *path, Drive *drive)
{
    fs::path where;
    Facts facts;
    if (const int code = on_pc(path, &where); code != 0)
        return code;
    if (const int code = host_facts(where, &facts); code != 0)
        return code;
    const std::vector<std::string> answer = world().ask({"space", full_path(path)});
    std::int64_t total = 0;
    std::int64_t available = 0;
    if (answer.size() < 3 || !parse_number(answer[0], &total) ||
        !parse_number(answer[1], &available))
        return kEnoent;
    drive->total = static_cast<std::uint64_t>(total);
    drive->available = static_cast<std::uint64_t>(available);
    drive->on = answer[2];
    return 0;
}

constexpr std::uint64_t kBlock = 0x8000;

int statfs_code(const char *path, Statfs *out)
{
    Drive drive;
    if (const int code = drive_of(path, &drive); code != 0)
        return code;
    *out = Statfs{};
    out->version = 0x20030518;
    out->block_size = kBlock;
    out->io_size = kBlock;
    out->blocks = drive.total / kBlock;
    out->free_blocks = drive.available / kBlock;
    out->available_blocks = static_cast<std::int64_t>(drive.available / kBlock);
    out->files = 1 << 20;
    out->free_files = 1 << 19;
    out->longest_name = 255;
    std::snprintf(out->type_name, sizeof(out->type_name), "%s",
                  drive.on.starts_with("/mnt/usb") ? "exfatfs" : "ufs");
    std::snprintf(out->on, sizeof(out->on), "%s", drive.on.c_str());
    return 0;
}

CONSOLE int c_statfs(const char *path, Statfs *out)
{
    const int code = statfs_code(path, out);
    return code != 0 ? fail(code) : 0;
}

CONSOLE int c_fstatfs(int number, Statfs *out)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr || (open->is != Open::Is::file && open->is != Open::Is::folder))
        return fail(kEbadf);
    return c_statfs(open->path.c_str(), out);
}

// A system call made directly answers in 64 bits. For an error it is -1 here, as the error's
// number could be taken for a descriptor.
CONSOLE std::int64_t raw_open(const char *path, int flags, int mode)
{
    return c_open(path, flags, mode);
}

CONSOLE std::int64_t raw_close(int number)
{
    return c_close(number);
}

// These answer the error itself instead of -1.
CONSOLE int raw_statfs(const char *path, Statfs *out)
{
    return statfs_code(path, out);
}

CONSOLE int raw_fstatfs(int number, Statfs *out)
{
    return c_fstatfs(number, out) == 0 ? 0 : *errno_place();
}

CONSOLE int c_statvfs(const char *path, Statvfs *out)
{
    Statfs info;
    if (c_statfs(path, &info) != 0)
        return -1;
    *out = Statvfs{};
    out->block_size = info.block_size;
    out->fragment_size = info.block_size;
    out->blocks = info.blocks;
    out->free_blocks = info.free_blocks;
    out->available_blocks = static_cast<std::uint64_t>(info.available_blocks);
    out->files = info.files;
    out->free_files = static_cast<std::uint64_t>(info.free_files);
    out->available_files = out->free_files;
    out->longest_name = 255;
    return 0;
}

CONSOLE char *c_realpath(const char *path, char *out)
{
    if (c_access(path, 0) != 0)
        return nullptr;
    const std::string full = full_path(path);
    if (out == nullptr)
        out = static_cast<char *>(allocate(full.size() + 1));
    std::memcpy(out, full.c_str(), full.size() + 1);
    return out;
}

CONSOLE char *c_getcwd(char *out, std::uint64_t size)
{
    if (out == nullptr)
        out = static_cast<char *>(allocate(size != 0 ? size : 2));
    else if (size < 2)
    {
        fail(size == 0 ? kEinval : kErange);
        return nullptr;
    }
    std::memcpy(out, "/", 2);
    return out;
}

} // namespace

Open::~Open()
{
    if (is != Is::socket && handle != kNoHandle)
        host_close(handle);
}

int add_descriptor(std::shared_ptr<Open> open)
{
    Descriptors &all = descriptors();
    const std::lock_guard lock(all.mutex);
    int number = 0;
    for (const auto &[used, unused] : all.open)
    {
        if (used != number)
            break;
        ++number;
    }
    all.open[number] = std::move(open);
    return number;
}

std::shared_ptr<Open> descriptor(int number)
{
    Descriptors &all = descriptors();
    const std::lock_guard lock(all.mutex);
    const auto found = all.open.find(number);
    return found != all.open.end() ? found->second : nullptr;
}

bool close_descriptor(int number)
{
    Descriptors &all = descriptors();
    std::shared_ptr<Open> last; // let go outside the lock: closing may wait
    const std::lock_guard lock(all.mutex);
    const auto found = all.open.find(number);
    if (found == all.open.end())
        return false;
    last = std::move(found->second);
    all.open.erase(found);
    return true;
}

bool set_descriptor(int number, std::shared_ptr<Open> open)
{
    Descriptors &all = descriptors();
    const std::lock_guard lock(all.mutex);
    all.open[number] = std::move(open);
    return true;
}

void add_files(Table *table)
{
    table->add("open", c_open);
    table->add("_open", c_open);
    table->add("close", c_close);
    table->add("_close", c_close);
    table->add("read", c_read);
    table->add("_read", c_read);
    table->add("write", c_write);
    table->add("_write", c_write);
    table->add("pread", c_pread);
    table->add("pwrite", c_pwrite);
    table->add("readv", c_readv);
    table->add("writev", c_writev);
    table->add("lseek", c_lseek);
    table->add("stat", c_stat);
    table->add("lstat", c_stat); // the test console has no links of its own
    table->add("fstat", c_fstat);
    table->add("access", c_access);
    table->add("mkdir", c_mkdir);
    table->add("rmdir", one_path<host_remove_folder>);
    table->add("unlink", c_unlink);
    table->add("remove", c_remove);
    table->add("rename", c_rename);
    table->add("ftruncate", c_ftruncate);
    table->add("truncate", c_truncate);
    table->add("fsync", c_fsync);
    table->add("fdatasync", c_fsync);
    table->add("chmod", c_chmod);
    table->add("fchmod", c_fchmod);
    table->add("chown", c_chown);
    table->add("fchown", c_fchown);
    table->add("umask", c_umask);
    table->add("utime", c_utime);
    table->add("utimes", c_utimes);
    table->add("dup", c_dup);
    table->add("dup2", c_dup2);
    table->add("flock", c_flock);
    for (const char *name : {"getdents", "_getdents"})
        table->add(name, c_getdents);
    for (const char *name : {"getdirentries", "_getdirentries"})
        table->add(name, c_getdirentries);
    table->add("opendir", c_opendir);
    table->add("readdir", c_readdir);
    table->add("readdir_r", c_readdir_r);
    table->add("rewinddir", c_rewinddir);
    table->add("dirfd", c_dirfd);
    table->add("closedir", c_closedir);
    table->add("statfs", c_statfs);
    table->add("fstatfs", c_fstatfs);
    table->add("system call 4", c_write);
    table->add("system call 5", raw_open);
    table->add("system call 6", raw_close);
    table->add("system call 396", raw_statfs);
    table->add("system call 397", raw_fstatfs);
    table->add("statvfs", c_statvfs);
    table->add("realpath", c_realpath);
    table->add("getcwd", c_getcwd);
}

} // namespace tester::helper
