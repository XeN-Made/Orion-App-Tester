// ORION App Tester - A web server for tests: answers a test gives to what the app asks.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "console/web.hpp"

#include "base/text.hpp"

namespace tester
{
namespace
{

constexpr std::size_t kLargestHead = 64u << 10;
constexpr std::size_t kLargestBody = 64u << 20;

const char *type_of(std::string_view body)
{
    const std::string_view start = trim(body.substr(0, 64));
    if (start.starts_with('{') || start.starts_with('['))
        return "application/json";
    if (start.starts_with('<'))
        return "text/html; charset=utf-8";
    if (start.starts_with("\x89PNG"))
        return "image/png";
    if (start.starts_with("\xFF\xD8"))
        return "image/jpeg";
    return "application/octet-stream";
}

// Receives more; false at the end, or when the test is over.
bool more(Socket &peer, const std::atomic<bool> &stopping, std::string *text)
{
    char buffer[4096];
    while (!peer.readable(100))
        if (stopping)
            return false;
    const int got = peer.receive(buffer, sizeof(buffer));
    if (got <= 0)
        return false;
    text->append(buffer, static_cast<std::size_t>(got));
    return true;
}

} // namespace

bool read_web_request(Socket &peer, const std::atomic<bool> &stopping, WebRequest *request)
{
    std::string text;
    std::size_t end = std::string::npos;
    while ((end = text.find("\r\n\r\n")) == std::string::npos)
        if (text.size() > kLargestHead || !more(peer, stopping, &text))
            return false;
    const std::vector<std::string> lines = lines_of(std::string_view(text).substr(0, end));
    const std::vector<std::string> first =
        split(lines.empty() ? std::string_view() : std::string_view(lines[0]), ' ');
    if (first.size() != 3 || !first[2].starts_with("HTTP/"))
        return false;
    request->method = first[0];
    request->address = first[1];
    // "http://127.0.0.1:8080/games" is asked for as well.
    if (const std::size_t host = request->address.find("://");
        !request->address.starts_with('/') && host != std::string::npos)
    {
        const std::size_t path = request->address.find('/', host + 3);
        request->address = path == std::string::npos ? "/" : request->address.substr(path);
    }
    // What is sent along is read, so that the other side gets to the answer.
    std::int64_t length = 0;
    for (const std::string &line : lines)
        if (const std::size_t colon = line.find(':');
            colon != std::string::npos && lower(line.substr(0, colon)) == "content-length" &&
            !parse_number(trim(std::string_view(line).substr(colon + 1)), &length))
            return false;
    if (length < 0 || static_cast<std::uint64_t>(length) > kLargestBody)
        return false;
    while (text.size() < end + 4 + static_cast<std::size_t>(length))
        if (!more(peer, stopping, &text))
            return false;
    request->body = text.substr(end + 4, static_cast<std::size_t>(length));
    return true;
}

const WebAnswer *web_answer_for(const std::vector<WebAnswer> &answers, std::string_view address)
{
    const WebAnswer *best = nullptr;
    for (const WebAnswer &answer : answers)
        if (address.starts_with(answer.address) &&
            (best == nullptr || answer.address.size() > best->address.size()))
            best = &answer;
    return best;
}

std::string web_response(const WebAnswer &answer, bool only_head)
{
    return format("HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                  "Connection: close\r\n\r\n",
                  answer.status, answer.status < 400 ? "OK" : "Error", type_of(answer.body),
                  answer.body.size()) +
           (only_head ? std::string() : answer.body);
}

} // namespace tester
