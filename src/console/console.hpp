// ORION App Tester - The console around the app: its ELF loader, its titles, its messages.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// AnyPS5 stands in for the libraries an app calls. This stands in for the rest of a
// jailbroken console: the loader that takes helper programs on port 9021, the system that
// starts titles and says which one is in front, and the drives. Helper programs run here for
// real, each in a process of its own (src/helper).

#pragma once

#include "anyps5/app_files.hpp"
#include "anyps5/app_session.hpp"
#include "base/net.hpp"
#include "base/process.hpp"
#include "base/timeline.hpp"
#include "console/web.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace tester
{

constexpr int kLoaderPort = 9021;

// What the console answers when it does not start a title.
constexpr std::uint32_t kOtherAppInFront = 0x8094000F;
constexpr std::uint32_t kUnknownTitle = 0x80940031;

struct Drive
{
    std::string path; // "/mnt/usb0"; "/data" is the console's own
    std::uint64_t size = 0;
    std::uint64_t available = 0; // what helpers write takes of it, until it is full
    bool full = false;           // a helper has met its end, and the report says so
};

struct ConsoleSettings
{
    fs::path root; // the test console's folder
    fs::path logs; // where the helpers and what they print are kept
    Package app;
    std::uint32_t firmware = 0x10010000; // 10.01
    bool loader = true;
    int loader_port = kLoaderPort;
    std::uint32_t address = kThisPc; // where its loader and its servers are found on this PC
    bool open_network = false;
    std::vector<Drive> drives;
    fs::path runner; // the program that runs helpers; empty: this one
};

struct TitleStart
{
    std::int64_t at = 0;
    std::string title;
    std::vector<std::string> arguments;
    std::string by;
    bool accepted = false;
};

struct Message
{
    std::int64_t at = 0;
    std::string text;
    std::string by;
};

struct HelperState
{
    std::string name;
    std::int64_t at = 0;
    bool ended = false;
    int exit_code = 0;
};

class Console
{
  public:
    Console(ConsoleSettings settings, AppSession &app, Timeline &timeline);
    ~Console();
    Console(const Console &) = delete;
    Console &operator=(const Console &) = delete;

    bool start(std::string *error);
    // Ends every helper and stops listening.
    void stop();

    // Has something answer on a port, in place of another program's server on the console: it
    // takes every connection and says nothing.
    bool answer_on(int port, std::string *error);

    // Has a web server on this port give this answer from now on, in place of an earlier one
    // for the same address.
    bool serve(int port, WebAnswer answer, std::string *error);
    // How often it has been asked for this address, or for one that begins with it.
    int asked(int port, std::string_view address) const;

    // Sends a helper to the loader, as a person at a PC or an autoloader would.
    bool send(const fs::path &elf, std::string *error);

    // The stand-in game that is in front, or empty.
    std::string game_in_front() const;
    // The player closes it. False when there is none.
    bool close_game();
    // Rest mode: every helper finds that so much time has passed.
    void rest(std::int64_t milliseconds);
    void add_drive(const Drive &drive);
    void remove_drive(const std::string &path);

    std::vector<TitleStart> title_starts() const;
    std::vector<Message> messages() const;
    std::vector<HelperState> helpers() const;

  private:
    struct Helper
    {
        HelperState state;
        std::string token;
        Process process;
        std::mutex process_mutex;     // reading its output needs none; ending it does
        std::unique_ptr<Socket> line; // to the helper; under mutex_
        bool talking = false;         // more may come on that line; under mutex_
    };
    struct Game
    {
        std::string title;
        std::string name;
        int id = 0;
        std::int64_t from = 0; // in front from this moment on
    };
    struct Site // a web server
    {
        std::vector<WebAnswer> answers;
        std::vector<WebRequest> requests;
    };

    // Has every connection to the server taken by a thread of its own, until the console stops.
    void accept_from(Socket &server, const std::function<void(Socket)> &take);
    // The same without waiting for that end.
    void keep_accepting(Socket server, std::function<void(Socket)> take);
    void take_from_loader(Socket peer);
    void answer_web(int port, Socket peer);
    void run_helper(const std::string &elf, Socket peer, const std::string &from);
    void answer_helper(Socket peer);
    std::vector<std::string> answer(const std::string &helper,
                                    const std::vector<std::string> &question);
    std::int64_t start_title(const std::string &helper, const std::string &title,
                             std::vector<std::string> arguments);
    std::vector<std::string> space_of(const std::string &path);
    // The test's drive a path is on; null for one the test says nothing of. With the lock held.
    Drive *drive_of(const std::string &path);
    std::uint64_t take_room(const std::string &path, std::uint64_t bytes,
                            const std::string &helper);
    void give_room(const std::string &path, std::uint64_t bytes);
    int in_front();
    bool title_known(const std::string &title) const;
    std::string name_of_title(const std::string &title) const;
    std::string name_of_helper(const std::string &elf);
    void add_thread(std::thread thread);

    ConsoleSettings settings_;
    AppSession &app_;
    Timeline &timeline_;
    std::atomic<bool> stopping_{false};
    Socket loader_;
    Socket line_;

    std::condition_variable heard_;                    // a helper does not talk any more
    mutable std::mutex mutex_;                         // everything below
    std::map<std::string, std::string> known_helpers_; // SHA-256 to the name in the app's folder
    std::list<Helper> helpers_;
    std::vector<TitleStart> starts_;
    std::vector<Message> messages_;
    std::map<int, Site> sites_; // by their ports
    Game game_;
    int games_started_ = 0;
    std::mutex starting_; // one title at a time

    std::mutex threads_mutex_;
    std::list<std::thread> threads_;
};

} // namespace tester
