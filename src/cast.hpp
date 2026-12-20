// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include "http_server.hpp"
#include "media.hpp"
#include "renderer.hpp"

#include <string>
#include <vector>

namespace visualtv {

// Registers `plan` with the server and tells the TV to play it.
// For live streams `offset` starts the stream at that position (seconds).
// `url_out` receives the stream URL (to recognise it later in the TV's TrackURI).
Renderer::Result cast_plan(Renderer& tv, HttpServer& server, const std::string& host_ip, const Plan& plan,
                           double offset = 0, std::string* url_out = nullptr);

// The same plan on several TVs at once: one registration, streamed items come from *one* shared process
// (identical bytes on every TV). All TVs load the URI first, then get Play at the same moment.
// Returns one result per TV (index 0 = the main TV, whose URL goes to `url_out`).
std::vector<Renderer::Result> cast_group(const std::vector<Renderer*>& tvs, HttpServer& server, const Plan& plan,
                                         double offset = 0, std::string* url_out = nullptr);

// Expands directories (non-recursive, sorted) and drops non-media files.
std::vector<std::string> expand_media_paths(const std::vector<std::string>& paths);

// Port used by default for the media server (fixed, so a firewall rule is possible).
constexpr int kDefaultPort = 52380;

// Message when a TV accepted the item but never fetched it from our server (firewall, VPN, other subnet).
std::string fetch_problem_hint(const std::string& tv_name, const std::string& pc_ip, int port);

}  // namespace visualtv
