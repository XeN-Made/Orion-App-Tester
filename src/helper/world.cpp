// ORION App Tester - The helper's line to the tester.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "helper/world.hpp"

#include "base/text.hpp"

#include <thread>

namespace tester::helper
{

World &world()
{
    static World *const only = new World; // threads of the helper may outlive main()
    return *only;
}

const Table &all_functions()
{
    static const Table *const table = []
    {
        auto *made = new Table;
        add_basics(made);
        add_files(made);
        add_stdio(made);
        add_sockets(made);
        add_threads(made);
        add_clock(made);
        add_system(made);
        return made;
    }();
    return *table;
}

bool World::connect(int port, const std::string &token, std::string *error)
{
    if (!socket_.connect(port, error))
        return false;
    if (!send("hello\t" + escape_field(token)))
    {
        *error = "the tester does not listen";
        return false;
    }
    std::thread(&World::listen, this).detach();
    std::unique_lock lock(answering_);
    answered_.wait(lock, [&] { return welcome_; });
    return true;
}

bool World::send(const std::string &line)
{
    const std::lock_guard lock(sending_);
    return socket_.send_all(line + "\n");
}

void World::listen()
{
    LineReader reader(socket_);
    std::string line;
    while (reader.next(&line))
    {
        std::vector<std::string> fields = split(line, '\t');
        for (std::string &field : fields)
            field = unescape_field(field);
        const std::string verb = fields.front();
        fields.erase(fields.begin());
        if (verb == "clock")
        {
            std::int64_t nanoseconds = 0;
            if (!fields.empty() && parse_number(fields[0], &nanoseconds))
                move_clock(nanoseconds);
            continue;
        }
        {
            const std::lock_guard lock(answering_);
            if (verb == "welcome")
                welcome_ = true;
            else
            {
                answer_ = std::move(fields);
                have_answer_ = true;
            }
        }
        answered_.notify_one();
    }
    // The tester has ended the test, or itself.
    finish(0);
}

std::vector<std::string> World::ask(const std::vector<std::string> &question)
{
    const std::lock_guard one_at_a_time(asking_);
    {
        const std::lock_guard lock(answering_);
        have_answer_ = false;
    }
    std::string line = "ask";
    for (const std::string &field : question)
        line += "\t" + escape_field(field);
    if (!send(line))
        return {};
    std::unique_lock lock(answering_);
    answered_.wait(lock, [&] { return have_answer_; });
    return std::move(answer_);
}

std::int64_t World::ask_number(const std::vector<std::string> &question)
{
    const std::vector<std::string> answer = ask(question);
    std::int64_t value = -1;
    return !answer.empty() && parse_number(answer[0], &value) ? value : -1;
}

void World::note(Kind kind, const std::string &text)
{
    {
        const std::lock_guard lock(noting_);
        if (!noted_.insert(text).second)
            return;
    }
    send(format("note\t%d\t", static_cast<int>(kind)) + escape_field(text));
}

} // namespace tester::helper
