// ORION App Tester - Sockets, on this computer unless told otherwise.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace tester
{

// This computer as an address, 127.0.0.1. All others that begin with 127 are this computer as
// well: that gives each of several test consoles one of its own.
constexpr std::uint32_t kThisPc = 0x7F000001;
std::string show_address(std::uint32_t address); // "127.0.0.1"
// This computer as others in its network reach it, or kThisPc when it is in none.
std::uint32_t own_address();

// A connected or listening socket. Unless it is given another address, everything stays on this
// computer: the tester does not answer the network, and Windows' firewall has nothing to ask.
class Socket
{
  public:
    Socket() = default;
    ~Socket();
    Socket(Socket &&other) noexcept;
    Socket &operator=(Socket &&other) noexcept;
    Socket(const Socket &) = delete;
    Socket &operator=(const Socket &) = delete;

    bool valid() const
    {
        return handle_ != kNone;
    }
    void close();
    // No more to send; the other side sees the end and can still answer.
    void finish_sending();
    bool send_all(std::string_view bytes);
    // Bytes received, 0 when the other side has finished, -1 when the connection broke.
    int receive(char *buffer, int size);
    // Whether something can be read (or accepted) within milliseconds.
    bool readable(int milliseconds);

    // port 0 takes a free one; port() tells which.
    bool listen(int port, std::string *error, std::uint32_t address = kThisPc);
    int port() const
    {
        return port_;
    }
    Socket accept();
    bool connect(int port, std::string *error, std::uint32_t address = kThisPc);

  private:
    static constexpr std::uintptr_t kNone = ~std::uintptr_t{0};
    std::uintptr_t handle_ = kNone;
    int port_ = 0;
};

// Reads lines from a socket.
class LineReader
{
  public:
    explicit LineReader(Socket &socket) : socket_(socket)
    {
    }
    // False when the other side has finished.
    bool next(std::string *line);

  private:
    Socket &socket_;
    std::string pending_;
};

// Windows wants its socket library started once per program; harmless elsewhere.
void start_sockets();

} // namespace tester
