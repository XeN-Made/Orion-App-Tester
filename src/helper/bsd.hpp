// PS5 App Tester - The console's data layouts and numbers, as its programs are built with them.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The PS5's system is made from FreeBSD. A helper program carries these layouts
// inside itself, so what it is given must match to the byte. Every number here was
// printed by the PS5 payload SDK's own compiler and headers.

#pragma once

#include <cstddef>
#include <cstdint>

// The calling convention of the console's functions. Every function a helper can
// call, and every function of a helper that we call, has it.
#define CONSOLE __attribute__((sysv_abi))

namespace tester::bsd
{

struct Timespec
{
    std::int64_t seconds;
    std::int64_t nanoseconds;
};

struct Timeval
{
    std::int64_t seconds;
    std::int64_t microseconds;
};

struct Stat
{
    std::uint32_t device, inode;
    std::uint16_t mode, links;
    std::uint32_t user, group, special;
    Timespec accessed, modified, changed;
    std::int64_t size, blocks;
    std::uint32_t block_size, flags, generation;
    std::int32_t spare;
    Timespec born;
};
static_assert(sizeof(Stat) == 120 && offsetof(Stat, accessed) == 24 && offsetof(Stat, size) == 72 &&
              offsetof(Stat, block_size) == 88 && offsetof(Stat, born) == 104);

struct Dirent
{
    std::uint32_t inode;
    std::uint16_t length;
    std::uint8_t type;
    std::uint8_t name_length;
    char name[256];
};
static_assert(sizeof(Dirent) == 264 && offsetof(Dirent, name) == 8);

struct Statfs
{
    std::uint32_t version, type;
    std::uint64_t flags, block_size, io_size, blocks, free_blocks;
    std::int64_t available_blocks;
    std::uint64_t files;
    std::int64_t free_files;
    std::uint64_t counters[4], spare[10];
    std::uint32_t longest_name, owner;
    std::int32_t id[2];
    char spare_text[80];
    char type_name[16], from[88], on[88];
};
static_assert(sizeof(Statfs) == 472 && offsetof(Statfs, longest_name) == 184 &&
              offsetof(Statfs, type_name) == 280 && offsetof(Statfs, on) == 384);

struct Statvfs
{
    std::uint64_t available_blocks, free_blocks, blocks, available_files, free_files, files;
    std::uint64_t block_size, flags, fragment_size, id, longest_name;
};
static_assert(sizeof(Statvfs) == 88 && offsetof(Statvfs, block_size) == 48 &&
              offsetof(Statvfs, fragment_size) == 64);

struct SockaddrIn
{
    std::uint8_t length, family;
    std::uint16_t port; // in network order, as the address
    std::uint32_t address;
    std::uint8_t zero[8];
};
static_assert(sizeof(SockaddrIn) == 16);

struct Pollfd
{
    std::int32_t fd;
    std::int16_t events, returned;
};
static_assert(sizeof(Pollfd) == 8);

struct FdSet
{
    std::uint64_t bits[16];
};
static_assert(sizeof(FdSet) == 128);

struct Tm
{
    std::int32_t second, minute, hour, day, month, year, weekday, yearday, summer;
    std::int64_t offset;
    const char *zone;
};
static_assert(sizeof(Tm) == 56 && offsetof(Tm, offset) == 40);

struct Flock
{
    std::int64_t start, length;
    std::int32_t process;
    std::int16_t type, from;
    std::int32_t system;
};
static_assert(sizeof(Flock) == 32 && offsetof(Flock, type) == 20);

struct Utimbuf
{
    std::int64_t accessed, modified;
};

struct Iovec
{
    void *base;
    std::uint64_t size;
};

struct Linger
{
    std::int32_t on, seconds;
};

// open()
constexpr int kReadOnly = 0x0, kWriteOnly = 0x1, kReadWrite = 0x2, kAccessMask = 0x3;
constexpr int kNonblock = 0x4, kAppend = 0x8, kCreate = 0x200, kTruncate = 0x400,
              kExclusive = 0x800;
constexpr int kDirectory = 0x20000;

// st_mode and d_type
constexpr int kModeFolder = 0040000, kModeFile = 0100000, kModeLink = 0120000;
constexpr int kTypeFolder = 4, kTypeFile = 8, kTypeLink = 10;

// fcntl()
constexpr int kDuplicate = 0, kGetFdFlags = 1, kSetFdFlags = 2, kGetFlags = 3, kSetFlags = 4;
constexpr int kGetLock = 11, kSetLock = 12, kSetLockWait = 13, kUnlocked = 2;

// Sockets
constexpr int kInet = 2, kInet6 = 28, kStream = 1, kDatagram = 2;
constexpr int kSocketNonblock = 0x20000000, kSocketCloseOnExec = 0x10000000;
constexpr int kSocketLevel = 0xFFFF, kIpLevel = 0, kTcpLevel = 6;
constexpr int kReuseAddress = 0x4, kKeepAlive = 0x8, kBroadcast = 0x20, kLinger = 0x80,
              kReusePort = 0x200, kNoSigpipe = 0x800, kSendBuffer = 0x1001, kReceiveBuffer = 0x1002,
              kSendTimeout = 0x1005, kReceiveTimeout = 0x1006, kSocketError = 0x1007;
constexpr int kTcpNoDelay = 1;
constexpr int kMessagePeek = 0x2, kMessageWaitAll = 0x40, kMessageDontWait = 0x80;
constexpr unsigned long kIoctlNonblock = 0x8004667EUL, kIoctlReadable = 0x4004667FUL;
constexpr int kPollIn = 0x1, kPollUrgent = 0x2, kPollOut = 0x4, kPollError = 0x8,
              kPollHangup = 0x10, kPollInvalid = 0x20, kPollReadNormal = 0x40;

// Clocks
constexpr int kClockRealtime = 0, kClockMonotonic = 4;

// errno
constexpr int kEperm = 1, kEnoent = 2, kEintr = 4, kEio = 5, kEbadf = 9, kEdeadlk = 11,
              kEnomem = 12, kEacces = 13, kEfault = 14, kEbusy = 16, kEexist = 17, kExdev = 18,
              kEnotdir = 20, kEisdir = 21, kEinval = 22, kEmfile = 24, kEnotty = 25, kEfbig = 27,
              kEnospc = 28, kEspipe = 29, kErofs = 30, kEpipe = 32, kErange = 34, kEagain = 35,
              kEinprogress = 36, kEalready = 37, kEnotsock = 38, kEdestaddrreq = 39, kEmsgsize = 40,
              kEprototype = 41, kEnoprotoopt = 42, kEprotonosupport = 43, kEopnotsupp = 45,
              kEafnosupport = 47, kEaddrinuse = 48, kEaddrnotavail = 49, kEnetdown = 50,
              kEnetunreach = 51, kEconnaborted = 53, kEconnreset = 54, kEnobufs = 55, kEisconn = 56,
              kEnotconn = 57, kEtimedout = 60, kEconnrefused = 61, kEnametoolong = 63,
              kEhostunreach = 65, kEnotempty = 66, kEnosys = 78;

} // namespace tester::bsd
