// ORION App Tester - The network for helper programs: the console's sockets on the PC's.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A helper that listens for the whole network is given this computer only, unless the test
// says "network open": a test should not open the PC to others, nor make Windows' firewall
// ask. What it connects to is up to it.

#include "base/text.hpp"
#include "helper/host.hpp"
#include "helper/world.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace tester::helper
{
namespace
{

using namespace bsd;

#ifdef _WIN32
using Native = SOCKET;
using Length = int;
using NativePoll = WSAPOLLFD;
constexpr Native kBad = INVALID_SOCKET;
constexpr int kNoSignal = 0;

int poll_native(NativePoll *entries, std::size_t count, int milliseconds)
{
    return WSAPoll(entries, static_cast<ULONG>(count), milliseconds);
}
void close_native(Native socket)
{
    closesocket(socket);
}
int set_blocking(Native socket, bool blocking)
{
    u_long nonblocking = blocking ? 0 : 1;
    return ioctlsocket(socket, FIONBIO, &nonblocking);
}
#else
using Native = int;
using Length = socklen_t;
using NativePoll = pollfd;
constexpr Native kBad = -1;
constexpr int kNoSignal = MSG_NOSIGNAL;

int poll_native(NativePoll *entries, std::size_t count, int milliseconds)
{
    return ::poll(entries, count, milliseconds);
}
void close_native(Native socket)
{
    ::close(socket);
}
int set_blocking(Native socket, bool blocking)
{
    int nonblocking = blocking ? 0 : 1;
    return ioctl(socket, FIONBIO, &nonblocking);
}
#endif

int socket_fail()
{
    return fail(last_socket_error());
}

std::shared_ptr<Open> socket_of(int number)
{
    std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr)
        fail(kEbadf);
    else if (open->is != Open::Is::socket)
    {
        fail(kEnotsock);
        open.reset();
    }
    return open;
}

Native native(const std::shared_ptr<Open> &open)
{
    return static_cast<Native>(open->handle);
}

// Closes with the last descriptor, as Open does for files.
struct SocketOpen : Open
{
    SocketOpen(Native socket, std::string name)
    {
        is = Is::socket;
        flags = kReadWrite;
        handle = static_cast<Handle>(socket);
        path = std::move(name);
    }
    ~SocketOpen()
    {
        close_native(static_cast<Native>(handle));
    }
    SocketOpen(const SocketOpen &) = delete;
    SocketOpen &operator=(const SocketOpen &) = delete;
};

// A helper knows the test console it runs on as 127.0.0.1. With several at once that is another
// address on the PC for each of them, which the helper never gets to see.
bool to_native(const void *address, std::uint32_t size, sockaddr_in *out)
{
    SockaddrIn in{};
    if (address == nullptr || size < sizeof(in))
    {
        fail(kEinval);
        return false;
    }
    std::memcpy(&in, address, sizeof(in));
    if (in.family != kInet)
    {
        fail(kEafnosupport);
        return false;
    }
    *out = {};
    out->sin_family = AF_INET;
    out->sin_port = in.port;
    out->sin_addr.s_addr = in.address == htonl(kThisPc) ? htonl(world().address) : in.address;
    return true;
}

void from_native(const sockaddr_in &in, void *address, std::uint32_t *size)
{
    if (address == nullptr || size == nullptr)
        return;
    SockaddrIn out{};
    out.length = sizeof(out);
    out.family = kInet;
    out.port = in.sin_port;
    out.address =
        in.sin_addr.s_addr == htonl(world().address) ? htonl(kThisPc) : in.sin_addr.s_addr;
    std::memcpy(address, &out, std::min<std::size_t>(*size, sizeof(out)));
    *size = sizeof(out);
}

std::string show(const sockaddr_in &address)
{
    return show_address(ntohl(address.sin_addr.s_addr)) +
           format(":%u", static_cast<unsigned>(ntohs(address.sin_port)));
}

CONSOLE int c_socket(int family, int type, int protocol)
{
    if (family != kInet)
        return fail(kEafnosupport);
    const int kind = type & 0xF;
    if (kind != kStream && kind != kDatagram)
        return fail(kEprotonosupport);
    static_cast<void>(protocol);
#ifdef _WIN32
    const Native made = WSASocketW(AF_INET, kind == kStream ? SOCK_STREAM : SOCK_DGRAM, 0, nullptr,
                                   0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
#else
    const Native made =
        ::socket(AF_INET, (kind == kStream ? SOCK_STREAM : SOCK_DGRAM) | SOCK_CLOEXEC, 0);
#endif
    if (made == kBad)
        return socket_fail();
    auto open = std::make_shared<SocketOpen>(made, kind == kStream ? "tcp" : "udp");
    if ((type & kSocketNonblock) != 0)
    {
        set_blocking(made, false);
        open->flags |= kNonblock;
    }
    return add_descriptor(std::move(open));
}

CONSOLE int c_bind(int number, const void *address, std::uint32_t size)
{
    const std::shared_ptr<Open> open = socket_of(number);
    sockaddr_in where{};
    if (open == nullptr || !to_native(address, size, &where))
        return -1;
    if (where.sin_addr.s_addr == htonl(INADDR_ANY) && !world().open_network)
    {
        where.sin_addr.s_addr = htonl(world().address);
        world().note(Kind::helper,
                     world().name + format(" listens on port %u, here for this computer only "
                                           "(\"network open\" in the test lifts that)",
                                           static_cast<unsigned>(ntohs(where.sin_port))));
    }
    return ::bind(native(open), reinterpret_cast<const sockaddr *>(&where), sizeof(where)) == 0
               ? 0
               : socket_fail();
}

CONSOLE int c_listen(int number, int waiting)
{
    const std::shared_ptr<Open> open = socket_of(number);
    if (open == nullptr)
        return -1;
    return ::listen(native(open), waiting) == 0 ? 0 : socket_fail();
}

CONSOLE int c_accept(int number, void *address, std::uint32_t *size)
{
    const std::shared_ptr<Open> open = socket_of(number);
    if (open == nullptr)
        return -1;
    sockaddr_in from{};
    Length length = sizeof(from);
#ifdef _WIN32
    const Native made = ::accept(native(open), reinterpret_cast<sockaddr *>(&from), &length);
#else
    const Native made =
        ::accept4(native(open), reinterpret_cast<sockaddr *>(&from), &length, SOCK_CLOEXEC);
#endif
    if (made == kBad)
        return socket_fail();
    from_native(from, address, size);
    auto peer = std::make_shared<SocketOpen>(made, "tcp");
    // FreeBSD hands the listener's non-blocking state down; make both systems do so.
    set_blocking(made, (open->flags & kNonblock) == 0);
    peer->flags |= open->flags & kNonblock;
    return add_descriptor(std::move(peer));
}

CONSOLE int c_accept4(int number, void *address, std::uint32_t *size, int)
{
    return c_accept(number, address, size);
}

CONSOLE int c_connect(int number, const void *address, std::uint32_t size)
{
    const std::shared_ptr<Open> open = socket_of(number);
    sockaddr_in where{};
    if (open == nullptr || !to_native(address, size, &where))
        return -1;
    if ((ntohl(where.sin_addr.s_addr) >> 24) != 127)
        world().note(Kind::helper, world().name + " connects to " + show(where));
    if (::connect(native(open), reinterpret_cast<const sockaddr *>(&where), sizeof(where)) == 0)
        return 0;
    const int code = last_socket_error();
    // Windows calls a connection under way "would block".
    return fail(code == kEagain ? kEinprogress : code);
}

// Waits until a blocking call would not wait, so that a socket can also be read with
// "do not wait" on a system that has no such flag.
bool ready_now(Native socket, short events)
{
    NativePoll entry{};
    entry.fd = socket;
    entry.events = events;
    return poll_native(&entry, 1, 0) > 0;
}

} // namespace

CONSOLE std::int64_t socket_receive(int number, void *buffer, std::uint64_t size, int flags)
{
    const std::shared_ptr<Open> open = socket_of(number);
    if (open == nullptr)
        return -1;
    if ((flags & kMessageDontWait) != 0 && !ready_now(native(open), POLLIN))
        return fail(kEagain);
    int own = (flags & kMessagePeek) != 0 ? MSG_PEEK : 0;
    own |= (flags & kMessageWaitAll) != 0 ? MSG_WAITALL : 0;
    const auto got = ::recv(native(open), static_cast<char *>(buffer),
                            static_cast<unsigned>(std::min<std::uint64_t>(size, 1u << 30)), own);
    return got < 0 ? socket_fail() : got;
}

CONSOLE std::int64_t socket_send(int number, const void *buffer, std::uint64_t size, int flags)
{
    const std::shared_ptr<Open> open = socket_of(number);
    if (open == nullptr)
        return -1;
    if ((flags & kMessageDontWait) != 0 && !ready_now(native(open), POLLOUT))
        return fail(kEagain);
    const auto sent =
        ::send(native(open), static_cast<const char *>(buffer),
               static_cast<unsigned>(std::min<std::uint64_t>(size, 1u << 30)), kNoSignal);
    return sent < 0 ? socket_fail() : sent;
}

namespace
{

CONSOLE std::int64_t c_sendto(int number, const void *buffer, std::uint64_t size, int flags,
                              const void *address, std::uint32_t length)
{
    if (address == nullptr)
        return socket_send(number, buffer, size, flags);
    const std::shared_ptr<Open> open = socket_of(number);
    sockaddr_in where{};
    if (open == nullptr || !to_native(address, length, &where))
        return -1;
    const auto sent =
        ::sendto(native(open), static_cast<const char *>(buffer), static_cast<unsigned>(size),
                 kNoSignal, reinterpret_cast<const sockaddr *>(&where), sizeof(where));
    return sent < 0 ? socket_fail() : sent;
}

CONSOLE std::int64_t c_recvfrom(int number, void *buffer, std::uint64_t size, int flags,
                                void *address, std::uint32_t *length)
{
    const std::shared_ptr<Open> open = socket_of(number);
    if (open == nullptr)
        return -1;
    if ((flags & kMessageDontWait) != 0 && !ready_now(native(open), POLLIN))
        return fail(kEagain);
    sockaddr_in from{};
    Length from_size = sizeof(from);
    const auto got = ::recvfrom(native(open), static_cast<char *>(buffer),
                                static_cast<unsigned>(std::min<std::uint64_t>(size, 1u << 30)),
                                (flags & kMessagePeek) != 0 ? MSG_PEEK : 0,
                                reinterpret_cast<sockaddr *>(&from), &from_size);
    if (got < 0)
        return socket_fail();
    if (from.sin_family == AF_INET)
        from_native(from, address, length);
    return got;
}

CONSOLE int c_shutdown(int number, int how)
{
    const std::shared_ptr<Open> open = socket_of(number);
    if (open == nullptr)
        return -1;
    return ::shutdown(native(open), how) == 0
               ? 0
               : socket_fail(); // 0, 1 and 2 mean the same everywhere
}

int set_time_limit(Native socket, int option, const void *value)
{
    Timeval limit{};
    std::memcpy(&limit, value, sizeof(limit));
#ifdef _WIN32
    const std::int64_t milliseconds = limit.seconds * 1000 + (limit.microseconds + 999) / 1000;
    const auto own = static_cast<DWORD>(milliseconds);
#else
    timeval own{};
    own.tv_sec = static_cast<time_t>(limit.seconds);
    own.tv_usec = static_cast<suseconds_t>(limit.microseconds);
#endif
    return ::setsockopt(socket, SOL_SOCKET, option, reinterpret_cast<const char *>(&own),
                        sizeof(own));
}

CONSOLE int c_setsockopt(int number, int level, int option, const void *value, std::uint32_t size)
{
    const std::shared_ptr<Open> open = socket_of(number);
    if (open == nullptr)
        return -1;
    if (value == nullptr)
        return fail(size != 0 ? kEfault : kEinval);
    int result = 0;
    int number_value = 0;
    if (size >= sizeof(number_value))
        std::memcpy(&number_value, value, sizeof(number_value));
    else if (level == kSocketLevel || level == kTcpLevel) // each of theirs is an int at the least
        return fail(kEinval);
    const auto set = [&](int own_level, int own_option)
    {
        return ::setsockopt(native(open), own_level, own_option,
                            reinterpret_cast<const char *>(&number_value), sizeof(number_value));
    };
    if (level == kSocketLevel)
    {
        switch (option)
        {
        case kReceiveTimeout:
        case kSendTimeout:
            if (size < sizeof(Timeval))
                return fail(kEinval);
            result = set_time_limit(native(open),
                                    option == kReceiveTimeout ? SO_RCVTIMEO : SO_SNDTIMEO, value);
            break;
        case kReuseAddress:
#ifndef _WIN32
            // On Windows this would let two programs share a port; a port in use after its
            // program ended, which it is for on the console, is free there anyway.
            result = set(SOL_SOCKET, SO_REUSEADDR);
#endif
            break;
        case kReusePort:
        case kNoSigpipe:
            break;
        case kKeepAlive:
            result = set(SOL_SOCKET, SO_KEEPALIVE);
            break;
        case kBroadcast:
            result = set(SOL_SOCKET, SO_BROADCAST);
            break;
        case kSendBuffer:
            result = set(SOL_SOCKET, SO_SNDBUF);
            break;
        case kReceiveBuffer:
            result = set(SOL_SOCKET, SO_RCVBUF);
            break;
        case kLinger:
        {
            Linger wanted{};
            if (size < sizeof(wanted))
                return fail(kEinval);
            std::memcpy(&wanted, value, sizeof(wanted));
            linger own{};
            own.l_onoff = static_cast<decltype(own.l_onoff)>(wanted.on);
            own.l_linger = static_cast<decltype(own.l_linger)>(wanted.seconds);
            result = ::setsockopt(native(open), SOL_SOCKET, SO_LINGER,
                                  reinterpret_cast<const char *>(&own), sizeof(own));
            break;
        }
        default:
            return fail(kEnoprotoopt);
        }
    }
    else if (level == kTcpLevel && option == kTcpNoDelay)
        result = set(IPPROTO_TCP, TCP_NODELAY);
    else if (level == kTcpLevel)
        return 0; // keep-alive details: they change nothing on one computer
    else if (level == kIpLevel)
        return 0; // likewise
    else
        return fail(kEnoprotoopt);
    return result == 0 ? 0 : socket_fail();
}

CONSOLE int c_getsockopt(int number, int level, int option, void *value, std::uint32_t *size)
{
    const std::shared_ptr<Open> open = socket_of(number);
    if (open == nullptr)
        return -1;
    int own_option = 0;
    if (level == kSocketLevel && option == kSocketError)
        own_option = SO_ERROR;
    else if (level == kSocketLevel && option == kSendBuffer)
        own_option = SO_SNDBUF;
    else if (level == kSocketLevel && option == kReceiveBuffer)
        own_option = SO_RCVBUF;
    else
        return fail(kEnoprotoopt);
    int result = 0;
    Length length = sizeof(result);
    if (::getsockopt(native(open), SOL_SOCKET, own_option, reinterpret_cast<char *>(&result),
                     &length) != 0)
        return socket_fail();
    if (own_option == SO_ERROR && result != 0)
    {
#ifdef _WIN32
        WSASetLastError(result);
#else
        errno = result;
#endif
        result = last_socket_error();
    }
    if (size == nullptr || *size < sizeof(result))
        return fail(kEinval);
    std::memcpy(value, &result, sizeof(result));
    *size = sizeof(result);
    return 0;
}

template <int (*Native_)(Native, sockaddr *, Length *)>
int name_of_end(int number, void *address, std::uint32_t *size)
{
    const std::shared_ptr<Open> open = socket_of(number);
    if (open == nullptr)
        return -1;
    sockaddr_in where{};
    Length length = sizeof(where);
    if (Native_(native(open), reinterpret_cast<sockaddr *>(&where), &length) != 0)
        return socket_fail();
    from_native(where, address, size);
    return 0;
}

int own_end(Native socket, sockaddr *address, Length *size)
{
    return ::getsockname(socket, address, size);
}

int other_end(Native socket, sockaddr *address, Length *size)
{
    return ::getpeername(socket, address, size);
}

CONSOLE int c_getsockname(int number, void *address, std::uint32_t *size)
{
    return name_of_end<own_end>(number, address, size);
}

CONSOLE int c_getpeername(int number, void *address, std::uint32_t *size)
{
    return name_of_end<other_end>(number, address, size);
}

// ---- fcntl and ioctl, which are for files too ----

CONSOLE int c_fcntl(int number, int command, std::int64_t argument)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr)
        return fail(kEbadf);
    switch (command)
    {
    case kDuplicate:
        return add_descriptor(open);
    case kGetFdFlags:
    case kSetFdFlags:
        return 0; // a helper starts no programs that could inherit anything
    case kGetFlags:
        return open->flags & (kAccessMask | kAppend | kNonblock);
    case kSetFlags:
        if (open->is == Open::Is::socket &&
            set_blocking(native(open), (argument & kNonblock) == 0) != 0)
            return socket_fail();
        open->flags = (open->flags & ~(kAppend | kNonblock)) |
                      (static_cast<int>(argument) & (kAppend | kNonblock));
        return 0;
    case kGetLock:
        reinterpret_cast<Flock *>(argument)->type = kUnlocked; // nobody else has it locked
        return 0;
    case kSetLock:
    case kSetLockWait:
        return 0;
    default:
        return fail(kEinval);
    }
}

CONSOLE int c_ioctl(int number, unsigned long long request, std::int64_t argument)
{
    const std::shared_ptr<Open> open = descriptor(number);
    if (open == nullptr)
        return fail(kEbadf);
    if (open->is != Open::Is::socket)
        return fail(kEnotty);
    if (static_cast<std::uint32_t>(request) == kIoctlNonblock)
    {
        const bool on = *reinterpret_cast<const std::int32_t *>(argument) != 0;
        open->flags = on ? open->flags | kNonblock : open->flags & ~kNonblock;
        return set_blocking(native(open), !on) == 0 ? 0 : socket_fail();
    }
    if (static_cast<std::uint32_t>(request) == kIoctlReadable)
    {
#ifdef _WIN32
        u_long waiting = 0;
        const int result = ioctlsocket(native(open), FIONREAD, &waiting);
#else
        int waiting = 0;
        const int result = ioctl(native(open), FIONREAD, &waiting);
#endif
        *reinterpret_cast<std::int32_t *>(argument) = static_cast<std::int32_t>(waiting);
        return result == 0 ? 0 : socket_fail();
    }
    return fail(kEnotty);
}

// ---- poll and select ----

int poll_all(Pollfd *entries, std::uint32_t count, std::int64_t milliseconds)
{
    std::vector<NativePoll> own;
    std::vector<std::uint32_t> places;
    std::vector<std::shared_ptr<Open>>
        held; // open until we are done, whatever another thread closes
    int ready = 0;
    for (std::uint32_t i = 0; i < count; ++i)
    {
        entries[i].returned = 0;
        if (entries[i].fd < 0)
            continue;
        std::shared_ptr<Open> open = descriptor(entries[i].fd);
        if (open == nullptr)
            entries[i].returned = kPollInvalid;
        else if (open->is != Open::Is::socket)
            entries[i].returned = static_cast<std::int16_t>(
                entries[i].events & (kPollIn | kPollOut | kPollReadNormal)); // files never wait
        else
        {
            NativePoll entry{};
            entry.fd = native(open);
            entry.events = static_cast<short>(
                ((entries[i].events & (kPollIn | kPollReadNormal)) != 0 ? POLLIN : 0) |
                ((entries[i].events & kPollOut) != 0 ? POLLOUT : 0));
            own.push_back(entry);
            places.push_back(i);
            held.push_back(std::move(open));
        }
        ready += entries[i].returned != 0 ? 1 : 0;
    }
    if (ready != 0)
        milliseconds = 0;
    if (own.empty())
    {
        if (ready == 0)
            sleep_for(milliseconds < 0 ? INT64_MAX : milliseconds * 1000000);
        return ready;
    }
    const std::int64_t until =
        milliseconds < 0 ? INT64_MAX : steady_clock() + milliseconds * 1000000;
    while (true)
    {
        // In short pieces: Windows' poll does not notice a socket that is closed meanwhile.
        const std::int64_t left =
            until == INT64_MAX
                ? 250
                : std::clamp<std::int64_t>((until - steady_clock()) / 1000000, 0, 250);
        const int found = poll_native(own.data(), own.size(), static_cast<int>(left));
        if (found < 0)
            return socket_fail();
        if (found > 0 || (until != INT64_MAX && steady_clock() >= until))
            break;
    }
    for (std::size_t i = 0; i < own.size(); ++i)
    {
        Pollfd &entry = entries[places[i]];
        const short got = own[i].revents;
        int out = 0;
        out |= (got & POLLIN) != 0 ? entry.events & (kPollIn | kPollReadNormal) : 0;
        out |= (got & POLLOUT) != 0 ? entry.events & kPollOut : 0;
        out |= (got & POLLERR) != 0 ? kPollError : 0;
        out |= (got & POLLHUP) != 0 ? kPollHangup | (entry.events & kPollIn) : 0;
        out |= (got & POLLNVAL) != 0 ? kPollInvalid : 0;
        entry.returned = static_cast<std::int16_t>(out);
        ready += out != 0 ? 1 : 0;
    }
    return ready;
}

CONSOLE int c_poll(Pollfd *entries, std::uint32_t count, int milliseconds)
{
    return poll_all(entries, count, milliseconds);
}

CONSOLE int c_select(int count, FdSet *reading, FdSet *writing, FdSet *troubles,
                     const Timeval *limit)
{
    std::vector<Pollfd> entries;
    const auto in = [](const FdSet *set, int number)
    { return set != nullptr && ((set->bits[number / 64] >> (number % 64)) & 1) != 0; };
    for (int number = 0; number < std::min(count, 1024); ++number)
    {
        const int events =
            (in(reading, number) ? kPollIn : 0) | (in(writing, number) ? kPollOut : 0);
        if (events != 0 || in(troubles, number))
            entries.push_back({number, static_cast<std::int16_t>(events), 0});
    }
    const std::int64_t milliseconds =
        limit == nullptr ? -1 : limit->seconds * 1000 + (limit->microseconds + 999) / 1000;
    if (poll_all(entries.data(), static_cast<std::uint32_t>(entries.size()), milliseconds) < 0)
        return -1;
    for (FdSet *set : {reading, writing, troubles})
        if (set != nullptr)
            *set = FdSet{};
    int ready = 0;
    for (const Pollfd &entry : entries)
    {
        if ((entry.returned & kPollInvalid) != 0)
            return fail(kEbadf);
        const auto mark = [&](FdSet *set, int events)
        {
            if (set == nullptr || (entry.returned & events) == 0)
                return;
            set->bits[entry.fd / 64] |= std::uint64_t{1} << (entry.fd % 64);
            ++ready;
        };
        if ((entry.events & kPollIn) != 0)
            mark(reading, kPollIn | kPollHangup | kPollError);
        if ((entry.events & kPollOut) != 0)
            mark(writing, kPollOut | kPollError);
    }
    return ready;
}

// ---- Addresses as text ----

CONSOLE const char *c_inet_ntop(int family, const void *address, char *out, std::uint32_t size)
{
    if (family != kInet)
    {
        fail(kEafnosupport);
        return nullptr;
    }
    const auto *part = static_cast<const std::uint8_t *>(address);
    const std::string text = format("%u.%u.%u.%u", part[0], part[1], part[2], part[3]);
    if (text.size() >= size)
    {
        fail(kEnospc);
        return nullptr;
    }
    std::memcpy(out, text.c_str(), text.size() + 1);
    return out;
}

bool read_address(const char *text, std::uint32_t *address)
{
    std::uint8_t parts[4] = {};
    const std::vector<std::string> names = split(text, '.');
    if (names.size() != 4)
        return false;
    for (std::size_t i = 0; i < 4; ++i)
    {
        std::int64_t value = 0;
        if (names[i].empty() || names[i].size() > 3 ||
            names[i].find_first_not_of("0123456789") != std::string::npos ||
            !parse_number(names[i].find_first_not_of('0') == std::string::npos
                              ? "0"
                              : names[i].substr(names[i].find_first_not_of('0')),
                          &value) ||
            value > 255)
            return false;
        parts[i] = static_cast<std::uint8_t>(value);
    }
    std::memcpy(address, parts, sizeof(parts));
    return true;
}

CONSOLE int c_inet_pton(int family, const char *text, void *address)
{
    if (family != kInet)
        return fail(kEafnosupport);
    std::uint32_t value = 0;
    if (!read_address(text, &value))
        return 0;
    std::memcpy(address, &value, sizeof(value));
    return 1;
}

CONSOLE std::uint32_t c_inet_addr(const char *text)
{
    std::uint32_t value = 0;
    return read_address(text, &value) ? value : 0xFFFFFFFFu;
}

CONSOLE int c_inet_aton(const char *text, void *address)
{
    return c_inet_pton(kInet, text, address);
}

CONSOLE char *c_inet_ntoa(std::uint32_t address)
{
    static thread_local char text[16];
    c_inet_ntop(kInet, &address, text, sizeof(text));
    return text;
}

CONSOLE std::uint32_t c_htonl(std::uint32_t value)
{
    return htonl(value);
}

CONSOLE std::uint16_t c_htons(std::uint16_t value)
{
    return htons(value);
}

} // namespace

void add_sockets(Table *table)
{
    start_sockets();
    table->add("socket", c_socket);
    table->add("bind", c_bind);
    table->add("listen", c_listen);
    table->add("accept", c_accept);
    table->add("accept4", c_accept4);
    table->add("connect", c_connect);
    table->add("recv", socket_receive);
    table->add("send", socket_send);
    table->add("sendto", c_sendto);
    table->add("recvfrom", c_recvfrom);
    table->add("shutdown", c_shutdown);
    table->add("setsockopt", c_setsockopt);
    table->add("getsockopt", c_getsockopt);
    table->add("getsockname", c_getsockname);
    table->add("getpeername", c_getpeername);
    table->add("fcntl", c_fcntl);
    table->add("_fcntl", c_fcntl);
    table->add("ioctl", c_ioctl);
    table->add("poll", c_poll);
    table->add("select", c_select);
    for (const char *start : {"", "__"})
    {
        // Some names have a form of their own in the console's library.
        const std::string prefix = start;
        table->add((prefix + "inet_ntop").c_str(), c_inet_ntop);
        table->add((prefix + "inet_pton").c_str(), c_inet_pton);
        table->add((prefix + "inet_addr").c_str(), c_inet_addr);
        table->add((prefix + "inet_aton").c_str(), c_inet_aton);
        table->add((prefix + "inet_ntoa").c_str(), c_inet_ntoa);
    }
    table->add("htonl", c_htonl);
    table->add("ntohl", c_htonl);
    table->add("htons", c_htons);
    table->add("ntohs", c_htons);
}

} // namespace tester::helper
