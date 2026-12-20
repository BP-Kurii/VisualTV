// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "net.hpp"
#include "util.hpp"

#include "sockets.hpp"

#include <cstdint>
#include <cstring>
#ifdef _WIN32
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#endif

namespace visualtv {

std::optional<Url> parse_url(const std::string& url) {
    if (!starts_with(lower(url), "http://")) return std::nullopt;
    std::string s = url.substr(7);
    size_t slash = s.find('/');
    std::string hp = slash == std::string::npos ? s : s.substr(0, slash);
    Url u;
    u.path = slash == std::string::npos ? "/" : s.substr(slash);
    size_t colon = hp.rfind(':');
    if (colon != std::string::npos) {
        u.host = hp.substr(0, colon);
        u.port = std::atoi(hp.c_str() + colon + 1);
    } else {
        u.host = hp;
    }
    if (u.host.empty() || u.port <= 0) return std::nullopt;
    return u;
}

std::string resolve_url(const std::string& base, const std::string& rel) {
    if (starts_with(lower(rel), "http://")) return rel;
    auto b = parse_url(base);
    if (!b) return rel;
    std::string root = "http://" + b->host + ":" + std::to_string(b->port);
    if (starts_with(rel, "/")) return root + rel;
    std::string dir = b->path.substr(0, b->path.find_last_of('/') + 1);
    return root + dir + rel;
}

bool send_all(int fd, const char* data, size_t len) {
    while (len > 0) {
        const auto n = ::send(fd, data, int(len), MSG_NOSIGNAL);
        if (n < 0) {
            if (sock_interrupted()) continue;
            return false;
        }
        data += n;
        len -= (size_t)n;
    }
    return true;
}

int connect_tcp(const std::string& host, int port, int timeout_ms) {
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) return -1;
    int fd = sock_open(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) { freeaddrinfo(res); return -1; }
    sock_nonblocking(fd, true);
    int rc = ::connect(fd, res->ai_addr, int(res->ai_addrlen));
    freeaddrinfo(res);
    if (rc != 0 && !sock_would_block()) { sock_close(fd); return -1; }
    if (rc != 0) {
        pollfd p{decltype(pollfd::fd)(fd), POLLOUT, 0};
        if (sock_poll(&p, 1, timeout_ms) <= 0) { sock_close(fd); return -1; }
        int err = 0;
        socklen_t len = sizeof err;
        getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len);
        if (err != 0) { sock_close(fd); return -1; }
    }
    sock_nonblocking(fd, false);
    sock_timeouts(fd, timeout_ms);
    return fd;
}

static std::string dechunk(const std::string& in) {
    std::string out;
    size_t pos = 0;
    while (pos < in.size()) {
        size_t eol = in.find("\r\n", pos);
        if (eol == std::string::npos) break;
        size_t len = std::strtoul(in.substr(pos, eol - pos).c_str(), nullptr, 16);
        if (len == 0) break;
        out += in.substr(eol + 2, len);
        pos = eol + 2 + len + 2;
    }
    return out;
}

std::optional<HttpResponse> http_request(const std::string& method, const std::string& url, const Headers& headers,
                                         const std::string& body, int timeout_ms) {
    auto u = parse_url(url);
    if (!u) return std::nullopt;
    int fd = connect_tcp(u->host, u->port, timeout_ms);
    if (fd < 0) return std::nullopt;

    std::string req = method + " " + u->path + " HTTP/1.1\r\n";
    req += "Host: " + u->host + ":" + std::to_string(u->port) + "\r\n";
    req += "User-Agent: visualtv/1.0 UPnP/1.0 DLNADOC/1.50\r\n";
    req += "Connection: close\r\n";
    for (auto& [k, v] : headers) req += k + ": " + v + "\r\n";
    if (!body.empty() || method == "POST") req += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    req += "\r\n" + body;
    if (!send_all(fd, req.data(), req.size())) { sock_close(fd); return std::nullopt; }

    std::string raw;
    char buf[16384];
    while (true) {
        const auto n = recv(fd, buf, sizeof buf, 0);
        if (n < 0 && sock_interrupted()) continue;
        if (n <= 0) break;
        raw.append(buf, (size_t)n);
    }
    sock_close(fd);

    size_t hdr_end = raw.find("\r\n\r\n");
    if (hdr_end == std::string::npos) return std::nullopt;
    HttpResponse r;
    auto lines = split(raw.substr(0, hdr_end), '\n');
    if (lines.empty()) return std::nullopt;
    auto status_parts = split(trim(lines[0]), ' ');
    if (status_parts.size() < 2) return std::nullopt;
    r.status = std::atoi(status_parts[1].c_str());
    for (size_t i = 1; i < lines.size(); ++i) {
        size_t c = lines[i].find(':');
        if (c == std::string::npos) continue;
        r.headers[lower(trim(lines[i].substr(0, c)))] = trim(lines[i].substr(c + 1));
    }
    r.body = raw.substr(hdr_end + 4);
    if (lower(r.headers["transfer-encoding"]) == "chunked") r.body = dechunk(r.body);
    return r;
}

std::string local_ip_for(const std::string& remote_ip) {
    int fd = sock_open(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return "";
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(1900);
    inet_pton(AF_INET, remote_ip.c_str(), &a.sin_addr);
    std::string ip;
    if (::connect(fd, (sockaddr*)&a, sizeof a) == 0) {
        sockaddr_in l{};
        socklen_t len = sizeof l;
        if (getsockname(fd, (sockaddr*)&l, &len) == 0) {
            char s[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &l.sin_addr, s, sizeof s);
            ip = s;
        }
    }
    sock_close(fd);
    return ip;
}

std::vector<std::string> local_ipv4_interfaces() {
    std::vector<std::string> out;
    auto add = [&](const sockaddr* sa) {
        if (!sa || sa->sa_family != AF_INET) return;
        const auto* in = reinterpret_cast<const sockaddr_in*>(sa);
        const uint32_t a = ntohl(in->sin_addr.s_addr);
        if ((a >> 24) == 127 || (a >> 16) == 0xA9FE) return;  // loopback, link-local 169.254 (no DHCP)
        char s[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &in->sin_addr, s, sizeof s);
        for (auto& o : out) if (o == s) return;
        out.emplace_back(s);
    };
#ifdef _WIN32
    ULONG len = 16 * 1024;
    std::string buf;
    for (int i = 0; i < 3; ++i) {
        buf.resize(len);
        auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(&buf[0]);
        ULONG rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, a, &len);
        if (rc == ERROR_BUFFER_OVERFLOW) continue;
        if (rc != NO_ERROR) break;
        for (; a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK ||
                (a->Flags & IP_ADAPTER_NO_MULTICAST))
                continue;
            for (auto* u = a->FirstUnicastAddress; u; u = u->Next) add(u->Address.lpSockaddr);
        }
        break;
    }
#else
    ifaddrs* ifs = nullptr;
    if (getifaddrs(&ifs) != 0) return out;
    for (ifaddrs* i = ifs; i; i = i->ifa_next)
        if ((i->ifa_flags & IFF_UP) && (i->ifa_flags & IFF_RUNNING) && !(i->ifa_flags & IFF_LOOPBACK)) add(i->ifa_addr);
    freeifaddrs(ifs);
#endif
    return out;
}

std::string resolve_ipv4(const std::string& host, bool* only_v6) {
    if (only_v6) *only_v6 = false;
    in_addr a{};
    if (inet_pton(AF_INET, host.c_str(), &a) == 1) return host;
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res) return "";
    std::string ip;
    bool v6 = false;
    for (addrinfo* r = res; r && ip.empty(); r = r->ai_next) {
        if (r->ai_family == AF_INET) {
            char s[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(r->ai_addr)->sin_addr, s, sizeof s);
            ip = s;
        } else if (r->ai_family == AF_INET6) {
            v6 = true;
        }
    }
    freeaddrinfo(res);
    if (ip.empty() && only_v6) *only_v6 = v6;
    return ip;
}

}  // namespace visualtv
