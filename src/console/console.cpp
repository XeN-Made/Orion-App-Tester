// ORION App Tester - The console around the app: its ELF loader, its titles, its messages.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "console/console.hpp"

#include "base/sha256.hpp"
#include "base/text.hpp"
#include "elf/elf.hpp"

#include <algorithm>
#include <chrono>
#include <random>

namespace tester
{
namespace
{

// A title takes a moment from "accepted" to being the one in front.
constexpr std::int64_t kComesUpMs = 700;
// The first app a console starts has this ID.
constexpr int kFirstAppId = 0x2018;
constexpr int kFirstGameId = 0x4018;
constexpr std::size_t kLargestHelper = 64u << 20;

// The drive every console has: its size, and what is free of it, unless the test says so.
constexpr std::uint64_t kOwnDrive = 825000000000;
constexpr std::uint64_t kOwnDriveFree = 412000000000;
// A place for a drive with none in it answers all the same, with next to nothing.
constexpr std::uint64_t kNoDrive = 2 << 20;

std::string random_token()
{
    std::random_device random;
    return format("%08x%08x", random(), random());
}

std::int64_t as_console_code(std::uint32_t code)
{
    return static_cast<std::int32_t>(code);
}

// Whether a path is this folder or something in it.
bool is_in(const std::string &path, const std::string &folder)
{
    return path == folder || path.starts_with(folder + "/");
}

} // namespace

Console::Console(ConsoleSettings settings, AppSession &app, Timeline &timeline)
    : settings_(std::move(settings)), app_(app), timeline_(timeline)
{
    if (settings_.runner.empty())
        settings_.runner = own_program();
}

Console::~Console()
{
    stop();
}

bool Console::start(std::string *error)
{
    std::error_code code;
    fs::create_directories(settings_.logs, code);
    for (const Drive &drive : settings_.drives)
        fs::create_directories(settings_.root / path_of(std::string_view(drive.path).substr(1)),
                               code);
    // A helper arrives as bytes without a name. The app's own ones are known by their contents.
    for (const fs::directory_entry &entry :
         fs::recursive_directory_iterator(settings_.app.folder, code))
    {
        std::string bytes;
        if (entry.is_regular_file(code) && lower(text_of(entry.path().extension())) == ".elf" &&
            read_file(entry.path(), &bytes))
            known_helpers_[sha256_hex(bytes)] = text_of(entry.path().filename());
    }
    if (!line_.listen(0, error))
        return false;
    if (settings_.loader && !loader_.listen(settings_.loader_port, error, settings_.address))
    {
        *error += "\nThe test console's ELF loader needs this port. Is another test running, or a "
                  "program that uses it?";
        return false;
    }
    add_thread(std::thread(
        [this] { accept_from(line_, [this](Socket peer) { answer_helper(std::move(peer)); }); }));
    if (settings_.loader)
        add_thread(std::thread(
            [this]
            { accept_from(loader_, [this](Socket peer) { take_from_loader(std::move(peer)); }); }));
    return true;
}

void Console::stop()
{
    stopping_ = true;
    while (true)
    {
        // Ended helpers close their lines and their output, and the threads that wait
        // for those come to their end.
        {
            const std::lock_guard lock(mutex_);
            for (Helper &helper : helpers_)
            {
                const std::lock_guard process_lock(helper.process_mutex);
                helper.process.kill();
            }
        }
        std::thread next;
        {
            const std::lock_guard lock(threads_mutex_);
            if (threads_.empty())
                break;
            next = std::move(threads_.front());
            threads_.pop_front();
        }
        next.join();
    }
    loader_.close();
    line_.close();
}

void Console::add_thread(std::thread thread)
{
    const std::lock_guard lock(threads_mutex_);
    threads_.push_back(std::move(thread));
}

void Console::accept_from(Socket &server, const std::function<void(Socket)> &take)
{
    while (!stopping_)
        if (server.readable(100))
            if (Socket peer = server.accept(); peer.valid())
                add_thread(std::thread(take, std::move(peer)));
}

void Console::keep_accepting(Socket server, std::function<void(Socket)> take)
{
    add_thread(std::thread([this, take = std::move(take)](Socket listening)
                           { accept_from(listening, take); }, std::move(server)));
}

// ---- The loader ----

void Console::take_from_loader(Socket peer)
{
    std::string elf;
    std::vector<char> buffer(1 << 16);
    while (elf.size() <= kLargestHelper)
    {
        while (!stopping_ && !peer.readable(100))
            continue;
        const int got =
            stopping_ ? 0 : peer.receive(buffer.data(), static_cast<int>(buffer.size()));
        if (got <= 0)
            break;
        elf.append(buffer.data(), static_cast<std::size_t>(got));
    }
    if (elf.empty() || stopping_)
        return; // somebody only looked whether a loader is there
    if (!elf::is_elf(elf))
    {
        timeline_.add(Kind::warning,
                      format("The loader was sent %s that is no ELF program; it ignored them",
                             show_size(elf.size()).c_str()));
        return;
    }
    run_helper(elf, std::move(peer), "the app");
}

bool Console::answer_on(int port, std::string *error)
{
    Socket server;
    if (!server.listen(port, error, settings_.address))
        return false;
    keep_accepting(std::move(server),
                   [this](Socket peer)
                   {
                       char ignored[4096];
                       while (!stopping_)
                           if (peer.readable(100) && peer.receive(ignored, sizeof(ignored)) <= 0)
                               break;
                   });
    return true;
}

bool Console::serve(int port, WebAnswer answer, std::string *error)
{
    Socket server;
    {
        const std::lock_guard lock(mutex_);
        if (!sites_.contains(port) && !server.listen(port, error, settings_.address))
            return false;
        std::vector<WebAnswer> &answers = sites_[port].answers;
        std::erase_if(answers,
                      [&](const WebAnswer &each) { return each.address == answer.address; });
        answers.push_back(std::move(answer));
    }
    if (server.valid())
        keep_accepting(std::move(server),
                       [this, port](Socket peer) { answer_web(port, std::move(peer)); });
    return true;
}

int Console::asked(int port, std::string_view address) const
{
    const std::lock_guard lock(mutex_);
    const auto site = sites_.find(port);
    return site == sites_.end()
               ? 0
               : static_cast<int>(std::count_if(
                     site->second.requests.begin(), site->second.requests.end(),
                     [&](const WebRequest &each) { return each.address.starts_with(address); }));
}

void Console::answer_web(int port, Socket peer)
{
    WebRequest request;
    if (!read_web_request(peer, stopping_, &request))
        return;
    WebAnswer answer{"", 404, "The test has no answer for this address.\n", 0};
    bool known = false;
    {
        const std::lock_guard lock(mutex_);
        Site &site = sites_[port];
        site.requests.push_back(request);
        if (const WebAnswer *given = web_answer_for(site.answers, request.address);
            given != nullptr)
        {
            answer = *given;
            known = true;
        }
    }
    timeline_.add(
        Kind::web,
        format("%s %s on port %d: ", request.method.c_str(), request.address.c_str(), port) +
            (known
                 ? format("%d, ", answer.status) + show_size(answer.body.size()) +
                       (answer.after > 0 ? " after " + show_duration(answer.after) : std::string())
                 : std::string("404, the test has no answer for it")));
    for (const std::int64_t due = timeline_.now() + answer.after; timeline_.now() < due;)
    {
        if (stopping_)
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    peer.send_all(web_response(answer, request.method == "HEAD"));
    peer.finish_sending();
    // Closed first by the one who asked, so that nothing of the answer is lost on the way.
    char ignored[1024];
    for (int i = 0; i < 50 && !stopping_; ++i)
        if (peer.readable(100) && peer.receive(ignored, sizeof(ignored)) <= 0)
            break;
}

bool Console::send(const fs::path &elf, std::string *error)
{
    std::string bytes;
    if (!read_file(elf, &bytes, error))
        return false;
    if (!elf::is_elf(bytes))
    {
        *error = text_of(elf) + " is no ELF program";
        return false;
    }
    {
        const std::lock_guard lock(mutex_);
        known_helpers_.try_emplace(sha256_hex(bytes), text_of(elf.filename()));
    }
    add_thread(
        std::thread([this, bytes = std::move(bytes)] { run_helper(bytes, Socket(), "the test"); }));
    return true;
}

std::string Console::name_of_helper(const std::string &elf)
{
    const std::string hash = sha256_hex(elf);
    const std::lock_guard lock(mutex_);
    const auto known = known_helpers_.find(hash);
    return known != known_helpers_.end() ? known->second : std::string("unknown helper");
}

void Console::run_helper(const std::string &elf, Socket peer, const std::string &from)
{
    const std::string name = name_of_helper(elf);
    Helper *helper = nullptr;
    fs::path file;
    fs::path log;
    {
        const std::lock_guard lock(mutex_);
        helper = &helpers_.emplace_back();
        helper->state.name = name;
        helper->state.at = timeline_.now();
        helper->token = random_token();
        std::string stem = format("helper-%zu-", helpers_.size()) + file_name_for(name);
        if (stem.ends_with(".elf"))
            stem.resize(stem.size() - 4);
        file = settings_.logs / path_of(stem + ".elf");
        log = settings_.logs / path_of(stem + ".log");
    }
    const auto ended = [&](int code)
    {
        const std::lock_guard lock(mutex_);
        helper->state.ended = true;
        helper->state.exit_code = code;
    };
    std::string error;
    ProcessOptions options;
    options.program = settings_.runner;
    options.arguments = {"run-helper",
                         "--root",
                         text_of(settings_.root),
                         "--port",
                         std::to_string(line_.port()),
                         "--token",
                         helper->token,
                         "--name",
                         name,
                         "--app",
                         settings_.app.title_id,
                         "--firmware",
                         std::to_string(settings_.firmware),
                         "--address",
                         std::to_string(settings_.address)};
    if (settings_.open_network)
        options.arguments.emplace_back("--open-network");
    options.arguments.push_back(text_of(file));
    options.pipe = true;
    bool started = write_file(file, elf, &error);
    if (started)
    {
        const std::lock_guard lock(helper->process_mutex);
        started = !stopping_ && helper->process.start(options, &error);
    }
    if (!started)
    {
        if (!stopping_)
            timeline_.add(Kind::crash, name + " could not be started: " + error);
        ended(126);
        return;
    }
    timeline_.add(Kind::helper, name + " starts, sent by " + from);
    // What it prints goes back to whoever sent it, as from the real loader.
    std::string printed;
    char buffer[4096];
    while (const std::size_t got = helper->process.read(buffer, sizeof(buffer)))
    {
        printed.append(buffer, got);
        if (peer.valid() && !peer.send_all(std::string_view(buffer, got)))
            peer.close();
    }
    if (!printed.empty())
        write_file(log, printed);
    int code = 0;
    while (true)
    {
        const std::lock_guard lock(helper->process_mutex);
        if (!helper->process.wait(100))
            continue;
        code = helper->process.exit_code();
        break;
    }
    {
        // Its last words, about a crash for one, count before its end: who waits for that
        // looks at them next.
        std::unique_lock lock(mutex_);
        heard_.wait_for(lock, std::chrono::seconds(5), [&] { return !helper->talking; });
    }
    if (!stopping_)
        timeline_.add(Kind::helper, name + (code == 0 ? std::string(" has ended")
                                                      : format(" has ended with code %d", code)));
    ended(code);
}

// ---- What helpers ask ----

void Console::answer_helper(Socket peer)
{
    auto socket = std::make_unique<Socket>(std::move(peer));
    Socket *const own = socket.get();
    LineReader reader(*own);
    std::string line;
    if (!reader.next(&line))
        return;
    std::string name;
    Helper *talker = nullptr;
    {
        const std::lock_guard lock(mutex_);
        const auto found = std::find_if(helpers_.begin(), helpers_.end(), [&](const Helper &helper)
                                        { return line == "hello\t" + helper.token; });
        if (found == helpers_.end())
            return;
        talker = &*found;
        name = found->state.name;
        found->line = std::move(socket); // kept until the console goes: rest() writes to it
        found->talking = true;
        own->send_all("welcome\n");
    }
    while (reader.next(&line))
    {
        std::vector<std::string> fields = split(line, '\t');
        for (std::string &field : fields)
            field = unescape_field(field);
        if (fields[0] == "note" && fields.size() == 3)
        {
            std::int64_t kind = 0;
            parse_number(fields[1], &kind);
            timeline_.add(static_cast<Kind>(kind), fields[2]);
            continue;
        }
        if (fields[0] != "ask" || fields.size() < 2)
            continue;
        fields.erase(fields.begin());
        std::string reply = "answer";
        for (const std::string &field : answer(name, fields))
            reply += "\t" + escape_field(field);
        const std::lock_guard lock(mutex_);
        own->send_all(reply + "\n");
    }
    {
        const std::lock_guard lock(mutex_);
        talker->talking = false;
    }
    heard_.notify_all();
}

std::vector<std::string> Console::answer(const std::string &helper,
                                         const std::vector<std::string> &question)
{
    const std::string &verb = question[0];
    const auto field = [&](std::size_t index)
    { return index < question.size() ? question[index] : std::string(); };
    if (verb == "front")
        return {std::to_string(in_front())};
    if (verb == "launch")
        return {std::to_string(
            start_title(helper, field(1),
                        {question.begin() + std::min<std::ptrdiff_t>(2, std::ssize(question)),
                         question.end()}))};
    if (verb == "notify")
    {
        timeline_.add(Kind::notice, "\"" + field(1) + "\" (from " + helper + ")");
        const std::lock_guard lock(mutex_);
        messages_.push_back({timeline_.now(), field(1), helper});
        return {"0"};
    }
    if (verb == "space")
        return space_of(field(1));
    if (verb == "take" || verb == "give")
    {
        std::int64_t bytes = 0;
        if (!parse_number(field(2), &bytes) || bytes < 0)
            return {"-1"};
        if (verb == "take")
            return {std::to_string(take_room(field(1), static_cast<std::uint64_t>(bytes), helper))};
        give_room(field(1), static_cast<std::uint64_t>(bytes));
        return {"0"};
    }
    if (verb == "install")
    {
        timeline_.add(Kind::helper, helper + " has the console install " + field(1) +
                                        (field(2).empty() ? "" : " (" + field(2) + ")") +
                                        ": the answer is yes, but nothing is installed here");
        return {"0"};
    }
    if (verb == "uninstall")
    {
        const bool known = title_known(field(1));
        timeline_.add(Kind::helper, helper + " has the console uninstall " + field(1) +
                                        (known ? "" : ", which it does not have"));
        if (!known)
            return {std::to_string(as_console_code(kUnknownTitle))};
        for (const char *folder : {"user/app", "user/appmeta"})
            remove_tree(settings_.root / folder / path_of(field(1)));
        return {"0"};
    }
    timeline_.add(Kind::warning,
                  helper + " asked the tester \"" + verb + "\", which it does not know");
    return {"-1"};
}

int Console::in_front()
{
    if (app_.running())
        return kFirstAppId + app_.starts() - 1;
    const std::lock_guard lock(mutex_);
    return !game_.title.empty() && timeline_.now() >= game_.from ? game_.id : 0;
}

bool Console::title_known(const std::string &title) const
{
    if (title.empty() || file_name_for(title) != title)
        return false;
    std::error_code code;
    for (const char *folder :
         {"data/homebrew", "user/app", "mnt/ext0/user/app", "mnt/ext1/user/app", "system_ex/app"})
        if (fs::exists(settings_.root / folder / path_of(title), code))
            return true;
    return false;
}

std::string Console::name_of_title(const std::string &title) const
{
    for (const std::string &file : {"data/homebrew/" + title + "/sce_sys/param.json",
                                    "user/appmeta/" + title + "/param.json"})
    {
        std::string text;
        if (read_file(settings_.root / path_of(file), &text))
            if (const std::string name = title_name(text); !name.empty())
                return name + " (" + title + ")";
    }
    return title;
}

std::int64_t Console::start_title(const std::string &helper, const std::string &title,
                                  std::vector<std::string> arguments)
{
    const std::lock_guard one_at_a_time(starting_);
    std::string with;
    for (const std::string &argument : arguments)
        with += (with.empty() ? " with \"" : " ") + argument;
    with += with.empty() ? "" : "\"";
    std::int64_t code = 0;
    std::string refused;
    bool game_coming = false;
    {
        const std::lock_guard lock(mutex_);
        game_coming = !game_.title.empty();
    }
    if (!title_known(title))
    {
        code = as_console_code(kUnknownTitle);
        refused = "it is not installed";
    }
    else if (game_coming || in_front() > 0)
    {
        code = as_console_code(kOtherAppInFront);
        refused = "another app is in front";
    }
    else if (title == settings_.app.title_id)
    {
        timeline_.add(Kind::helper, helper + " opens the app" + with);
        if (!arguments.empty())
            timeline_.add(
                Kind::warning,
                "The app under test cannot be given arguments here: it starts without them");
        if (!app_.start(&refused))
            code = -1;
        else
            code = in_front();
    }
    else
    {
        const std::string name = name_of_title(title);
        timeline_.add(Kind::title, name + " starts" + with + ", by " + helper);
        const std::lock_guard lock(mutex_);
        code = kFirstGameId + games_started_++;
        game_ = {title, name, static_cast<int>(code), timeline_.now() + kComesUpMs};
    }
    if (!refused.empty())
        timeline_.add(Kind::title, title + " was not started for " + helper + ": " + refused +
                                       format(" (0x%08x)", static_cast<unsigned>(code)));
    const std::lock_guard lock(mutex_);
    starts_.push_back({timeline_.now(), title, std::move(arguments), helper, refused.empty()});
    return code;
}

std::vector<std::string> Console::space_of(const std::string &path)
{
    const bool installed = is_in(path, "/user");
    const std::lock_guard lock(mutex_);
    if (const Drive *drive = drive_of(path))
        return {std::to_string(drive->size), std::to_string(drive->available),
                drive->path == "/data" && installed ? "/user" : drive->path};
    if (path.starts_with("/mnt/") && !path.starts_with("/mnt/sandbox"))
        return {std::to_string(kNoDrive), std::to_string(kNoDrive), "/mnt"};
    return {std::to_string(kOwnDrive), std::to_string(kOwnDriveFree),
            installed ? "/user" : "/data"};
}

Drive *Console::drive_of(const std::string &path)
{
    for (Drive &drive : settings_.drives)
        if (is_in(path, drive.path) || (drive.path == "/data" && !path.starts_with("/mnt/")))
            return &drive;
    return nullptr;
}

// How much of it there is. A drive the test says nothing of is never full.
std::uint64_t Console::take_room(const std::string &path, std::uint64_t bytes,
                                 const std::string &helper)
{
    std::string full;
    {
        const std::lock_guard lock(mutex_);
        Drive *drive = drive_of(path);
        if (drive == nullptr)
            return bytes;
        if (bytes > drive->available && !drive->full)
        {
            drive->full = true;
            full = drive->path;
        }
        bytes = std::min(bytes, drive->available);
        drive->available -= bytes;
    }
    if (!full.empty())
        timeline_.add(Kind::helper, full + " is full: " + helper + " cannot write all of " + path);
    return bytes;
}

void Console::give_room(const std::string &path, std::uint64_t bytes)
{
    const std::lock_guard lock(mutex_);
    if (Drive *drive = drive_of(path))
        drive->available = std::min(drive->size, drive->available + bytes);
}

// ---- What a test does and looks at ----

std::string Console::game_in_front() const
{
    const std::lock_guard lock(mutex_);
    return timeline_.now() >= game_.from ? game_.title : std::string();
}

bool Console::close_game()
{
    std::string name;
    {
        const std::lock_guard lock(mutex_);
        if (game_.title.empty())
            return false;
        name = game_.name;
        game_ = Game{};
    }
    timeline_.add(Kind::title, name + " is closed by the player");
    return true;
}

void Console::rest(std::int64_t milliseconds)
{
    const std::lock_guard lock(mutex_);
    for (Helper &helper : helpers_)
        if (!helper.state.ended && helper.line != nullptr)
            helper.line->send_all(
                format("clock\t%lld\n", static_cast<long long>(milliseconds) * 1000000));
}

void Console::add_drive(const Drive &drive)
{
    remove_drive(drive.path);
    const std::lock_guard lock(mutex_);
    settings_.drives.push_back(drive);
}

void Console::remove_drive(const std::string &path)
{
    const std::lock_guard lock(mutex_);
    std::erase_if(settings_.drives, [&](const Drive &drive) { return drive.path == path; });
}

std::vector<TitleStart> Console::title_starts() const
{
    const std::lock_guard lock(mutex_);
    return starts_;
}

std::vector<Message> Console::messages() const
{
    const std::lock_guard lock(mutex_);
    return messages_;
}

std::vector<HelperState> Console::helpers() const
{
    const std::lock_guard lock(mutex_);
    std::vector<HelperState> out;
    for (const Helper &helper : helpers_)
        out.push_back(helper.state);
    return out;
}

} // namespace tester
