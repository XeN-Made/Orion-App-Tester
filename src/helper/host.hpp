// ORION App Tester - The PC's files and errors, for the helper's console functions.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every function here answers 0 or one of the console's error numbers.

#pragma once

#include "base/files.hpp"
#include "helper/bsd.hpp"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace tester::helper
{

using Handle = std::uintptr_t;
constexpr Handle kNoHandle = ~std::uintptr_t{0};

// The console's number for the PC's last error: of a file, and of a socket.
int last_file_error();
int last_socket_error();

struct Facts
{
    bool folder = false;
    std::uint64_t id = 0;
    std::uint64_t size = 0;
    std::uint32_t links = 1;
    std::int64_t accessed = 0; // nanoseconds since 1970
    std::int64_t modified = 0;
    std::int64_t changed = 0;
    std::int64_t born = 0;
};

int host_open(const fs::path &path, int console_flags, Handle *handle);
void host_close(Handle handle);
int host_facts(Handle handle, Facts *facts);
int host_facts(const fs::path &path, Facts *facts);
int host_read(Handle handle, void *buffer, std::uint64_t size, std::int64_t offset,
              std::int64_t *got);
// offset below 0: at the end of the file, wherever that is by now.
int host_write(Handle handle, const void *buffer, std::uint64_t size, std::int64_t offset,
               std::int64_t *wrote);
int host_truncate(Handle handle, std::int64_t size);
int host_flush(Handle handle);
int host_make_folder(const fs::path &path);
int host_remove_file(const fs::path &path);
int host_remove_folder(const fs::path &path);
int host_rename(const fs::path &from, const fs::path &to);
int host_set_times(const fs::path &path, std::int64_t accessed, std::int64_t modified);

// Where a console path is on this PC. 0, or the console's error for it: a name that is only
// right but for its capitals does not exist there, though Windows would find it.
int on_pc(const char *console_path, fs::path *path);
// The same, spelled out: no "." or "..", one slash between names.
std::string full_path(const char *console_path);

// Something open: a file, a folder, a socket or the output. Copies of a descriptor share it.
struct Open
{
    enum class Is : unsigned char
    {
        output,
        file,
        folder,
        socket,
    };
    Is is = Is::file;
    std::string path; // the console's
    int flags = 0;    // as given to open(), or by fcntl()
    Handle handle = kNoHandle;
    std::mutex mutex; // held while the offset is used
    std::int64_t offset = 0;
    std::vector<bsd::Dirent> entries; // of a folder: what was in it when the reading began

    Open() = default;
    Open(const Open &) = delete;
    Open &operator=(const Open &) = delete;
    ~Open();
};

// The table of descriptors. add gives the lowest free number, as the console does.
int add_descriptor(std::shared_ptr<Open> open);
std::shared_ptr<Open> descriptor(int number); // null: none of that number
bool close_descriptor(int number);
bool set_descriptor(int number, std::shared_ptr<Open> open);

} // namespace tester::helper
