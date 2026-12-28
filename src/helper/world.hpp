// ORION App Tester - What surrounds a helper program while it runs here.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A helper (a payload: the ELF an app sends to the console's ELF loader) runs in a
// process of its own, started by the tester with "run-helper". Its files are in the test
// console's folder; everything the console itself would do for it (starting a game,
// showing a message, telling a drive's size) is asked of the tester over a local socket.

#pragma once

#include "base/files.hpp"
#include "base/net.hpp"
#include "base/timeline.hpp"
#include "helper/bsd.hpp"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace tester::helper
{

struct World
{
    fs::path root;                   // the test console's folder
    std::string name;                // this helper's file name
    std::string app;                 // the title ID of the app under test
    std::uint32_t firmware = 0;      // as the console says it: 0x09600000 is 9.60
    bool open_network = false;       // may listen on the network, not only on this computer
    std::uint32_t address = kThisPc; // where the test console is; to a helper it is 127.0.0.1

    // Asks the tester and waits for its answer, one line each way.
    std::vector<std::string> ask(const std::vector<std::string> &question);
    // The same where the answer is one number.
    std::int64_t ask_number(const std::vector<std::string> &question);
    // Something for the report. The same text is sent once.
    void note(Kind kind, const std::string &text);

    // token is how the tester knows which of its helpers this is. Comes back once it does:
    // whatever the test then does to the console, this helper gets to know.
    bool connect(int port, const std::string &token, std::string *error);

  private:
    bool send(const std::string &line);
    void listen();

    Socket socket_;
    std::mutex asking_;  // one question at a time
    std::mutex sending_; // held only for the moment of sending
    std::mutex answering_;
    std::condition_variable answered_;
    std::vector<std::string> answer_;
    bool have_answer_ = false;
    bool welcome_ = false;
    std::mutex noting_;
    std::set<std::string> noted_;
};

World &world();

// The functions a helper can call, by the names it asks for.
class Table
{
  public:
    template <typename Function> void add(const std::string &name, Function *function)
    {
        functions_[name] = reinterpret_cast<void *>(function);
    }
    // A variable of the C library, which a helper reads directly.
    void add_data(const std::string &name, void *address)
    {
        functions_[name] = address;
    }
    void *find(std::string_view name) const
    {
        const auto found = functions_.find(std::string(name));
        return found != functions_.end() ? found->second : nullptr;
    }
    // The name of the function at an address; empty when it is none of these.
    std::string name_of(const void *address) const
    {
        std::string best; // one function can have several names: the shortest is the plain one
        for (const auto &[name, function] : functions_)
            if (function == address && (best.empty() || name.size() < best.size()))
                best = name;
        return best;
    }
    std::size_t size() const
    {
        return functions_.size();
    }

  private:
    std::unordered_map<std::string, void *> functions_;
};

void add_basics(Table *table);  // memory, text, numbers, sorting, mathematics
void add_files(Table *table);   // files and folders
void add_stdio(Table *table);   // printf, fopen and their family
void add_sockets(Table *table); // the network, poll and select
void add_threads(Table *table); // threads and locks
void add_clock(Table *table);   // time and sleeping
void add_system(Table *table);  // the console's own services, and the process

// Every function there is.
const Table &all_functions();

// errno, which each thread has for itself.
int *errno_place();
inline int fail(int code)
{
    *errno_place() = code;
    return -1;
}

// A function with the console's calling convention that calls a plain PC one with the
// same parameters: Same<static_cast<double (*)(double)>(std::sin)>::call
template <auto Function> struct Same;
template <typename Result, typename... Parameters, Result (*Function)(Parameters...)>
struct Same<Function>
{
    static CONSOLE Result call(Parameters... parameters)
    {
        return Function(parameters...);
    }
};

// Memory a helper can give to free().
void *allocate(std::size_t size, std::size_t align = 16);
void release(void *memory);

// The clock a helper sees, in nanoseconds: since 1970, and since the console started.
std::int64_t wall_clock();
std::int64_t steady_clock();
void sleep_for(std::int64_t nanoseconds);
// Rest mode: the clock on the wall has moved on, and nobody noticed the time pass.
void move_clock(std::int64_t nanoseconds);

// Runs a function on a thread whose whole stack is there from the start. The console's
// programs do not feel their way down the stack as Windows wants it.
bool run_on_thread(void (*function)(void *), void *argument, std::size_t stack);
constexpr std::size_t kMainStack = 4 << 20;
// For the thread that calls it: a fault is reported with the place it happened in.
void watch_for_faults();

// Ends the helper: what exit() does.
[[noreturn]] void finish(int code);

} // namespace tester::helper
