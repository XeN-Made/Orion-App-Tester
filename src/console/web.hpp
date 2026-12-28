// ORION App Tester - A web server for tests: answers a test gives to what the app asks.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "base/net.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tester
{

struct WebAnswer
{
    std::string address; // "/games": for this one and every one that begins with it
    int status = 200;
    std::string body;
    std::int64_t after = 0; // milliseconds the app has to wait for it
};

struct WebRequest
{
    std::string method;  // "GET"
    std::string address; // as it was asked for: "/games?page=1"
    std::string body;    // what was sent along
};

// Reads one request and whatever is sent along with it. False when what comes is none.
bool read_web_request(Socket &peer, const std::atomic<bool> &stopping, WebRequest *request);

// The answer whose address is the longest of those that fit; nullptr when none does.
const WebAnswer *web_answer_for(const std::vector<WebAnswer> &answers, std::string_view address);

// The answer as it is sent. The connection ends with it.
std::string web_response(const WebAnswer &answer, bool only_head);

} // namespace tester
