// PS5 App Tester - Sockets on this computer only (127.0.0.1).
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace tester
{

// A connected or listening socket. Everything here stays on 127.0.0.1: the
// tester never answers the network, and Windows' firewall has nothing to ask.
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
    bool listen(int port, std::string *error);
    int port() const
    {
        return port_;
    }
    Socket accept();
    bool connect(int port, std::string *error);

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
