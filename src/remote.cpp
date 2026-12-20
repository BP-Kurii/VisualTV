// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "remote.hpp"

#include "net.hpp"
#include "util.hpp"

#include "sockets.hpp"

#include <cstdint>
#include <cstdio>
#ifdef _WIN32
#include <iphlpapi.h>
#endif
#include <cstring>
#include <fstream>
#include <sstream>
#include <unistd.h>

namespace visualtv {

namespace {
bool port_open(const std::string& ip, int port, int timeout_ms = 700) {
    int fd = connect_tcp(ip, port, timeout_ms);
    if (fd < 0) return false;
    sock_close(fd);
    return true;
}

const Headers kUdapHeaders = {{"User-Agent", "UDAP/2.0"}, {"Content-Type", "text/xml; charset=utf-8"}};

std::optional<HttpResponse> udap_post(const std::string& ip, const std::string& path, const std::string& api) {
    return http_request("POST", "http://" + ip + ":8080" + path, kUdapHeaders,
                        "<?xml version=\"1.0\" encoding=\"utf-8\"?><envelope>" + api + "</envelope>", 4000);
}
}  // namespace

std::string remote_kind_name(RemoteKind k) {
    switch (k) {
        case RemoteKind::VtNetcast: return "LG NetCast";
        case RemoteKind::VtWebos: return "LG webOS";
        case RemoteKind::Samsung: return "Samsung";
        case RemoteKind::Panasonic: return "Panasonic";
        default: return "";
    }
}

RemoteKind remote_kind_from_name(const std::string& n) {
    for (RemoteKind k : {RemoteKind::VtNetcast, RemoteKind::VtWebos, RemoteKind::Samsung, RemoteKind::Panasonic})
        if (remote_kind_name(k) == n) return k;
    return RemoteKind::None;
}

RemoteInfo detect_remote(const std::string& ip) {
    RemoteInfo r;
    if (port_open(ip, 8080)) {
        auto res = http_request("GET", "http://" + ip + ":8080/udap/api/data?target=rootservice.xml", {{"User-Agent", "UDAP/2.0"}}, "", 2500);
        if (res && res->status == 200 && res->body.find("netrcu") != std::string::npos) {
            r.kind = RemoteKind::VtNetcast;
            r.needs_pairing = true;
            r.can_power_off = true;
            return r;
        }
    }
    if (port_open(ip, 3000) || port_open(ip, 3001)) { r.kind = RemoteKind::VtWebos; r.needs_pairing = true; return r; }
    if (port_open(ip, 8002) || port_open(ip, 8001)) { r.kind = RemoteKind::Samsung; r.needs_pairing = true; return r; }
    if (port_open(ip, 55000)) { r.kind = RemoteKind::Panasonic; r.can_power_off = true; return r; }
    return r;
}

// ------------------------------------------------------------ LG NetCast ---

bool netcast_show_key(const std::string& ip) {
    auto r = udap_post(ip, "/udap/api/pairing", "<api type=\"pairing\"><name>showKey</name></api>");
    return r && r->status == 200;
}

bool netcast_pair(const std::string& ip, const std::string& code) {
    auto r = udap_post(ip, "/udap/api/pairing",
                       "<api type=\"pairing\"><name>hello</name><value>" + xml_escape(trim(code)) + "</value><port>8080</port></api>");
    return r && r->status == 200;
}

bool netcast_unpair(const std::string& ip) {
    auto r = udap_post(ip, "/udap/api/pairing", "<api type=\"pairing\"><name>byebye</name><port>8080</port></api>");
    return r && r->status == 200;
}

bool netcast_key(const std::string& ip, const std::string& code, int key) {
    const std::string api = "<api type=\"command\"><name>HandleKeyInput</name><value>" + std::to_string(key) + "</value></api>";
    auto r = udap_post(ip, "/udap/api/command", api);
    if (r && r->status == 200) return true;
    // not (or no longer) paired in this TV session, e.g. after the TV was restarted: say hello again
    if (code.empty() || !netcast_pair(ip, code)) return false;
    r = udap_post(ip, "/udap/api/command", api);
    return r && r->status == 200;
}

std::string netcast_screenshot(const std::string& ip, const std::string& code) {
    const std::string url = "http://" + ip + ":8080/udap/api/data?target=screen_image";
    auto r = http_request("GET", url, {{"User-Agent", "UDAP/2.0"}}, "", 6000);
    if ((!r || r->status != 200) && !code.empty() && netcast_pair(ip, code)) r = http_request("GET", url, {{"User-Agent", "UDAP/2.0"}}, "", 6000);
    return r && r->status == 200 ? r->body : "";
}

// ------------------------------------------------------------- Panasonic ---

bool panasonic_key(const std::string& ip, const std::string& key) {
    const std::string body =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
        "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:X_SendKey "
        "xmlns:u=\"urn:panasonic-com:service:p00NetworkControl:1\"><X_KeyEvent>" + key +
        "</X_KeyEvent></u:X_SendKey></s:Body></s:Envelope>";
    auto r = http_request("POST", "http://" + ip + ":55000/nrc/control_0",
                          {{"Content-Type", "text/xml; charset=\"utf-8\""},
                           {"SOAPACTION", "\"urn:panasonic-com:service:p00NetworkControl:1#X_SendKey\""}},
                          body, 4000);
    return r && r->status == 200;
}

// ---------------------------------------------------------- Wake-on-LAN ---

#ifdef _WIN32
std::string mac_for_ip(const std::string& ip) {  // Windows: ask the ARP cache (and resolve if needed)
    IN_ADDR dst{};
    if (inet_pton(AF_INET, ip.c_str(), &dst) != 1) return "";
    ULONG mac[2] = {0, 0}, len = 6;
    if (SendARP(dst.S_un.S_addr, 0, mac, &len) != NO_ERROR || len != 6) return "";
    const auto* b = reinterpret_cast<const unsigned char*>(mac);
    char out[18];
    std::snprintf(out, sizeof out, "%02x:%02x:%02x:%02x:%02x:%02x", b[0], b[1], b[2], b[3], b[4], b[5]);
    return out;
}
#else
std::string mac_for_ip(const std::string& ip) {
    std::ifstream arp("/proc/net/arp");
    std::string line;
    std::getline(arp, line);  // header
    while (std::getline(arp, line)) {
        std::istringstream ss(line);
        std::string addr, hw, flags, mac;
        ss >> addr >> hw >> flags >> mac;
        if (addr == ip && mac != "00:00:00:00:00:00" && mac.size() == 17) return lower(mac);
    }
    return "";
}
#endif

bool wake_on_lan(const std::string& mac) {
    unsigned v[6];  // (%hhx is not available in every C runtime)
    if (std::sscanf(mac.c_str(), "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
    unsigned char m[6];
    for (int i = 0; i < 6; ++i) m[i] = static_cast<unsigned char>(v[i]);
    unsigned char pkt[102];
    std::memset(pkt, 0xFF, 6);
    for (int i = 1; i <= 16; ++i) std::memcpy(pkt + i * 6, m, 6);
    int fd = sock_open(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return false;
    int on = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof on);
    bool ok = false;
    for (int port : {9, 7}) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(uint16_t(port));
        a.sin_addr.s_addr = htonl(INADDR_BROADCAST);
        ok |= ::sendto(fd, reinterpret_cast<const char*>(pkt), sizeof pkt, 0, reinterpret_cast<sockaddr*>(&a), sizeof a) == ssize_t(sizeof pkt);
    }
    sock_close(fd);
    return ok;
}

bool power_off(const std::string& ip, RemoteKind kind, const std::string& code) {
    switch (kind) {
        case RemoteKind::VtNetcast: return netcast_key(ip, code, kNetcastPower);
        case RemoteKind::Panasonic: return panasonic_key(ip, "NRC_POWER-ONOFF");
        default: return false;
    }
}

}  // namespace visualtv
