// ORION App Tester - Sockets, on this computer unless told otherwise.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/net.hpp"

#include "base/files.hpp"
#include "base/text.hpp"

#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace tester
{
namespace
{

#ifdef _WIN32
using Native = SOCKET;
int last_code()
{
    return WSAGetLastError();
}
void close_native(Native socket)
{
    closesocket(socket);
}
constexpr int kSendFlags = 0;
constexpr int kFinish = SD_SEND;
#else
using Native = int;
int last_code()
{
    return errno;
}
void close_native(Native socket)
{
    ::close(socket);
}
constexpr int kSendFlags = MSG_NOSIGNAL;
constexpr int kFinish = SHUT_WR;
#endif

Native native(std::uintptr_t handle)
{
    return static_cast<Native>(handle);
}

sockaddr_in place(std::uint32_t address, int port)
{
    sockaddr_in out{};
    out.sin_family = AF_INET;
    out.sin_port = htons(static_cast<std::uint16_t>(port));
    out.sin_addr.s_addr = htonl(address);
    return out;
}

Native make_socket()
{
#ifdef _WIN32
    return WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0,
                      WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
#else
    return ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
#endif
}

} // namespace

std::string show_address(std::uint32_t address)
{
    return format("%u.%u.%u.%u", address >> 24, (address >> 16) & 255, (address >> 8) & 255,
                  address & 255);
}

std::uint32_t own_address()
{
    start_sockets();
    // Nothing is sent: the system only picks the way it would go, to an address nobody has.
    const Native probe = ::socket(AF_INET, SOCK_DGRAM, 0);
    const sockaddr_in there = place(0xC0000201, 9);
    sockaddr_in here{};
    socklen_t size = sizeof(here);
    std::uint32_t out = kThisPc;
    if (::connect(probe, reinterpret_cast<const sockaddr *>(&there), sizeof(there)) == 0 &&
        ::getsockname(probe, reinterpret_cast<sockaddr *>(&here), &size) == 0)
        out = ntohl(here.sin_addr.s_addr);
    close_native(probe);
    return out;
}

void start_sockets()
{
#ifdef _WIN32
    static const int started = []
    {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data);
    }();
    static_cast<void>(started);
#endif
}

Socket::~Socket()
{
    close();
}

Socket::Socket(Socket &&other) noexcept
    : handle_(std::exchange(other.handle_, kNone)), port_(other.port_)
{
}

Socket &Socket::operator=(Socket &&other) noexcept
{
    if (this != &other)
    {
        close();
        handle_ = std::exchange(other.handle_, kNone);
        port_ = other.port_;
    }
    return *this;
}

void Socket::close()
{
    if (valid())
        close_native(native(handle_));
    handle_ = kNone;
}

void Socket::finish_sending()
{
    if (valid())
        ::shutdown(native(handle_), kFinish);
}

bool Socket::send_all(std::string_view bytes)
{
    while (!bytes.empty())
    {
        const int piece = static_cast<int>(bytes.size() < (1u << 20) ? bytes.size() : (1u << 20));
        const auto sent =
            ::send(native(handle_), bytes.data(), static_cast<unsigned>(piece), kSendFlags);
        if (sent <= 0)
            return false;
        bytes.remove_prefix(static_cast<std::size_t>(sent));
    }
    return true;
}

int Socket::receive(char *buffer, int size)
{
    while (true)
    {
        const auto got = ::recv(native(handle_), buffer, static_cast<unsigned>(size), 0);
#ifndef _WIN32
        if (got < 0 && errno == EINTR)
            continue;
#endif
        return got < 0 ? -1 : static_cast<int>(got);
    }
}

bool Socket::readable(int milliseconds)
{
    if (!valid())
        return false;
#ifdef _WIN32
    WSAPOLLFD entry{};
    entry.fd = native(handle_);
    entry.events = POLLRDNORM;
    return WSAPoll(&entry, 1, milliseconds) > 0;
#else
    pollfd entry{};
    entry.fd = native(handle_);
    entry.events = POLLIN;
    return ::poll(&entry, 1, milliseconds) > 0;
#endif
}

bool Socket::listen(int port, std::string *error, std::uint32_t address)
{
    start_sockets();
    close();
    const Native made = make_socket();
    handle_ = static_cast<std::uintptr_t>(made);
    const int yes = 1;
#ifdef _WIN32
    // Nobody else may share the port: with two loaders on it, either could get the helper.
    ::setsockopt(made, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&yes),
                 sizeof(yes));
#else
    ::setsockopt(made, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif
    sockaddr_in here = place(address, port);
    if (::bind(made, reinterpret_cast<const sockaddr *>(&here), sizeof(here)) != 0 ||
        ::listen(made, 16) != 0)
    {
        const std::error_code code(last_code(), std::system_category());
        *error =
            "cannot listen on " + show_address(address) + format(":%d: ", port) + explain(code);
        close();
        return false;
    }
    socklen_t size = sizeof(here);
    ::getsockname(made, reinterpret_cast<sockaddr *>(&here), &size);
    port_ = ntohs(here.sin_port);
    return true;
}

Socket Socket::accept()
{
    Socket peer;
#ifdef _WIN32
    const Native made = ::accept(native(handle_), nullptr, nullptr);
    if (made != INVALID_SOCKET)
        SetHandleInformation(reinterpret_cast<HANDLE>(made), HANDLE_FLAG_INHERIT, 0);
#else
    const Native made = ::accept4(native(handle_), nullptr, nullptr, SOCK_CLOEXEC);
#endif
    peer.handle_ = static_cast<std::uintptr_t>(made);
#ifndef _WIN32
    if (made < 0)
        peer.handle_ = kNone;
#endif
    peer.port_ = port_;
    return peer;
}

bool Socket::connect(int port, std::string *error, std::uint32_t address)
{
    start_sockets();
    close();
    const Native made = make_socket();
    handle_ = static_cast<std::uintptr_t>(made);
    const sockaddr_in there = place(address, port);
    if (::connect(made, reinterpret_cast<const sockaddr *>(&there), sizeof(there)) != 0)
    {
        const std::error_code code(last_code(), std::system_category());
        *error =
            "nothing answers on " + show_address(address) + format(":%d: ", port) + explain(code);
        close();
        return false;
    }
    port_ = port;
    return true;
}

bool LineReader::next(std::string *line)
{
    while (true)
    {
        const std::size_t end = pending_.find('\n');
        if (end != std::string::npos)
        {
            *line = pending_.substr(0, end);
            pending_.erase(0, end + 1);
            return true;
        }
        char buffer[4096];
        const int got = socket_.receive(buffer, sizeof(buffer));
        if (got <= 0)
            return false;
        pending_.append(buffer, static_cast<std::size_t>(got));
    }
}

} // namespace tester
