// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace visualtv {

struct Url {
    std::string host;
    int port = 80;
    std::string path = "/";
};

std::optional<Url> parse_url(const std::string& url);
std::string resolve_url(const std::string& base, const std::string& rel);

struct HttpResponse {
    int status = 0;
    std::map<std::string, std::string> headers;  // lower-case keys
    std::string body;
};

using Headers = std::vector<std::pair<std::string, std::string>>;

std::optional<HttpResponse> http_request(const std::string& method, const std::string& url,
                                         const Headers& headers = {}, const std::string& body = "",
                                         int timeout_ms = 5000);

int connect_tcp(const std::string& host, int port, int timeout_ms);
// Local IPv4 address used to reach `remote_ip` (picks the right interface).
std::string local_ip_for(const std::string& remote_ip);
// IPv4 addresses of all active, multicast-capable network interfaces except loopback (LAN, Wi-Fi, VPN, …).
std::vector<std::string> local_ipv4_interfaces();
// IPv4 address for a host name or address literal. Empty if none; *only_v6 = true if the name exists but has
// only IPv6 addresses.
std::string resolve_ipv4(const std::string& host, bool* only_v6 = nullptr);
// Send all bytes; false on error.
bool send_all(int fd, const char* data, size_t len);

}  // namespace visualtv
