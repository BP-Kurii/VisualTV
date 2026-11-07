// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "ssdp.hpp"
#include "net.hpp"
#include "util.hpp"

#include "sockets.hpp"
#include <algorithm>
#include <chrono>
#include <set>
#include <unistd.h>

namespace lgcast {

std::optional<DeviceInfo> load_device(const std::string& location, int timeout_ms) {
    auto resp = http_request("GET", location, {}, "", timeout_ms);
    if (!resp || resp->status != 200) return std::nullopt;
    const std::string& xml = resp->body;

    DeviceInfo d;
    d.location = location;
    if (auto u = parse_url(location)) d.ip = u->host;
    d.friendly_name = xml_unescape(trim(xml_tag(xml, "friendlyName").value_or("Unbekanntes Gerät")));
    d.model = xml_unescape(trim(xml_tag(xml, "modelDescription").value_or("")));
    std::string base = trim(xml_tag(xml, "URLBase").value_or(""));
    if (base.empty()) base = location;

    size_t pos = 0, end = 0;
    while (auto svc = xml_tag(xml, "service", pos, &end)) {
        pos = end;
        std::string type = trim(xml_tag(*svc, "serviceType").value_or(""));
        std::string ctrl = resolve_url(base, xml_unescape(trim(xml_tag(*svc, "controlURL").value_or(""))));
        if (type.find(":AVTransport:") != std::string::npos) d.av_control = ctrl;
        else if (type.find(":RenderingControl:") != std::string::npos) d.rc_control = ctrl;
        else if (type.find(":ConnectionManager:") != std::string::npos) d.cm_control = ctrl;
    }
    if (d.av_control.empty()) return std::nullopt;  // not something we can push media to
    return d;
}

namespace {
std::string msearch(const char* host, const char* st) {
    return std::string("M-SEARCH * HTTP/1.1\r\nHOST: ") + host + "\r\nMAN: \"ssdp:discover\"\r\nMX: 1\r\nST: " + st +
           "\r\nUSER-AGENT: Linux/1.0 UPnP/1.0 lgcast/1.0\r\n\r\n";
}

// collect LOCATION headers of SSDP answers on `fd` until the deadline (or `settle_ms` after the first answer)
std::set<std::string> collect_locations(int fd, int timeout_ms, int settle_ms = 0) {
    std::set<std::string> locations;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (true) {
        if (settle_ms > 0 && !locations.empty())
            deadline = std::min(deadline, std::chrono::steady_clock::now() + std::chrono::milliseconds(settle_ms)), settle_ms = 0;
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0) break;
        pollfd p{decltype(pollfd::fd)(fd), POLLIN, 0};
        if (sock_poll(&p, 1, (int)left) <= 0) break;
        char buf[4096];
        const auto n = recv(fd, buf, sizeof buf - 1, 0);
        if (n <= 0) continue;
        for (auto& line : split(std::string(buf, (size_t)n), '\n')) {
            size_t c = line.find(':');
            if (c != std::string::npos && lower(trim(line.substr(0, c))) == "location")
                locations.insert(trim(line.substr(c + 1)));
        }
    }
    return locations;
}
}  // namespace

std::vector<DeviceInfo> discover(int timeout_ms) {
    std::vector<DeviceInfo> out;
    int fd = sock_open(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return out;
    unsigned char ttl = 4;
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, reinterpret_cast<const char*>(&ttl), sizeof ttl);

    const std::string msg = msearch("239.255.255.250:1900", "urn:schemas-upnp-org:device:MediaRenderer:1");
    sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(1900);
    inet_pton(AF_INET, "239.255.255.250", &dst.sin_addr);
    // ask on every network (LAN, Wi-Fi, VPN …) – otherwise the OS picks one, e.g. the VPN tunnel, and finds nothing
    auto ifs = local_ipv4_interfaces();
    ifs.emplace_back();  // and once on the system's default
    for (int i = 0; i < 2; ++i)
        for (auto& ip : ifs) {
            in_addr a{};
            if (!ip.empty()) {
                inet_pton(AF_INET, ip.c_str(), &a);
                if (setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, reinterpret_cast<const char*>(&a), sizeof a) != 0) continue;
            } else {
                a.s_addr = htonl(INADDR_ANY);
                setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, reinterpret_cast<const char*>(&a), sizeof a);
            }
            sendto(fd, msg.data(), int(msg.size()), 0, (sockaddr*)&dst, sizeof dst);
        }

    auto locations = collect_locations(fd, timeout_ms);
    sock_close(fd);

    std::set<std::string> seen_ips;
    for (auto& loc : locations) {
        if (auto d = load_device(loc)) {
            if (seen_ips.insert(d->ip + d->friendly_name).second) out.push_back(*d);
        }
    }
    return out;
}

ProbeResult probe_device(const std::string& address, int timeout_ms) {
    ProbeResult r;
    std::string a = trim(address);
    if (a.empty()) { r.error = "Keine Adresse angegeben"; return r; }
    if (starts_with(lower(a), "https://")) { r.error = "DLNA-Geräte sprechen kein https – bitte die IP-Adresse angeben"; return r; }
    if (starts_with(lower(a), "http://")) {
        if (!(r.device = load_device(a))) r.error = "Unter " + a + " antwortet kein DLNA-Abspielgerät";
        return r;
    }
    // "host:port" (but not an IPv6 literal) → description at that port
    std::string host = a;
    int port = 0;
    if (a.front() == '[' || std::count(a.begin(), a.end(), ':') > 1) {
        r.error = "IPv6-Adressen gehen nicht – DLNA-Fernseher arbeiten nur mit IPv4 (z. B. 192.168.1.20)";
        return r;
    }
    if (size_t c = a.find(':'); c != std::string::npos) {
        host = a.substr(0, c);
        port = std::atoi(a.c_str() + c + 1);
    }
    bool only_v6 = false;
    const std::string ip = resolve_ipv4(host, &only_v6);
    if (ip.empty()) {
        r.error = only_v6 ? "„" + host + "“ hat nur eine IPv6-Adresse – DLNA-Fernseher brauchen IPv4"
                          : "Name „" + host + "“ unbekannt – lieber die IP-Adresse angeben";
        return r;
    }
    if (local_ip_for(ip).empty()) { r.error = "Keine Netzwerkverbindung zu " + ip + " (keine Route)"; return r; }

    // 1) ask the device directly: UPnP devices also answer an M-SEARCH sent to their own address
    if (int fd = sock_open(AF_INET, SOCK_DGRAM, 0); fd >= 0) {
        sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_port = htons(1900);
        inet_pton(AF_INET, ip.c_str(), &dst.sin_addr);
        // HOST: the device's address (UPnP 1.1) and the multicast one – libupnp-based devices only answer the latter
        const std::string host1900 = ip + ":1900";
        for (const char* h : {host1900.c_str(), "239.255.255.250:1900"})
            for (const char* st : {"urn:schemas-upnp-org:device:MediaRenderer:1", "ssdp:all"}) {
                const std::string m = msearch(h, st);
                sendto(fd, m.data(), int(m.size()), 0, (sockaddr*)&dst, sizeof dst);
            }
        auto locations = collect_locations(fd, timeout_ms, 400);
        sock_close(fd);
        // the device may announce several descriptions (e.g. media server + renderer): load_device takes only
        // renderers; prefer ones at that address (and port, if given)
        for (int pass = 0; pass < 2; ++pass)
            for (auto& loc : locations) {
                auto u = parse_url(loc);
                const bool here = u && resolve_ipv4(u->host) == ip && (port <= 0 || u->port == port);
                if (here == (pass == 0) && (pass == 0 || port <= 0) && (r.device = load_device(loc))) return r;
            }
    }
    if (port > 0) {  // usual description paths at that port
        for (const char* path : {"/", "/desc.xml", "/description.xml", "/rootDesc.xml", "/dmr", "/dmr.xml"})
            if ((r.device = load_device("http://" + ip + ":" + std::to_string(port) + path, 1500))) return r;
        r.error = "Unter " + a + " antwortet kein DLNA-Abspielgerät";
        return r;
    }
    // 2) description URLs of common TVs (for devices that only answer multicast)
    static const char* kKnown[] = {
        ":1483/",          // LG NetCast
        ":9197/dmr",       // Samsung
        ":52323/dmr.xml",  // Sony Bravia
        ":49152/description.xml", ":49153/description.xml",
    };
    for (const char* k : kKnown)
        if ((r.device = load_device("http://" + ip + k, 900))) return r;

    r.error = "Unter " + ip + " antwortet kein DLNA-Abspielgerät – ist der Fernseher an, die Adresse richtig und "
              "DLNA/„Medien teilen“ am Fernseher eingeschaltet?";
    return r;
}

}  // namespace lgcast
