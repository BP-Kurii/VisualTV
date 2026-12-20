// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "firetv.hpp"

#include "net.hpp"
#include "util.hpp"

#include <algorithm>
#include "sockets.hpp"
#include <cctype>
#include <map>
#include <set>
#include <unistd.h>

namespace visualtv::firetv {

namespace {
std::string serial(const std::string& ip) { return ip.find(':') == std::string::npos ? ip + ":5555" : ip; }

int adb(const std::vector<std::string>& args, std::string* out = nullptr) {
    std::vector<std::string> a = {"adb"};
    a.insert(a.end(), args.begin(), args.end());
    std::string o;
    int rc = run_capture(a, o);
    if (out) *out = o;
    return rc;
}
int shell(const std::string& ip, const std::vector<std::string>& args, std::string* out = nullptr) {
    std::vector<std::string> a = {"-s", serial(ip), "shell"};
    a.insert(a.end(), args.begin(), args.end());
    return adb(a, out);
}
}  // namespace

bool adb_available() {
    std::string o;
    return run_capture({"adb", "version"}, o) == 0;
}

std::vector<Device> discover(int timeout_ms) {
    std::vector<Device> out;
    int fd = sock_open(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return out;
    sock_timeouts(fd, timeout_ms);
    const std::string req = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\n"
                            "ST: urn:dial-multiscreen-org:service:dial:1\r\n\r\n";
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(1900);
    inet_pton(AF_INET, "239.255.255.250", &to.sin_addr);
    sendto(fd, req.data(), int(req.size()), 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
    std::set<std::string> seen;
    char buf[4096];
    while (true) {
        const auto n = recv(fd, buf, sizeof buf - 1, 0);
        if (n <= 0) break;
        buf[n] = 0;
        std::string loc;
        for (auto& line : split(buf, '\n'))
            if (starts_with(lower(trim(line)), "location:")) loc = trim(trim(line).substr(9));
        if (loc.empty() || !seen.insert(loc).second) continue;
        auto r = http_request("GET", loc, {}, "", 3000);
        if (!r || r->status != 200) continue;
        if (lower(xml_tag(r->body, "manufacturer").value_or("")).find("amazon") == std::string::npos) continue;
        auto u = parse_url(loc);
        out.push_back({u ? u->host : "", xml_unescape(xml_tag(r->body, "friendlyName").value_or("Fire TV")),
                       xml_tag(r->body, "modelName").value_or("")});
    }
    sock_close(fd);
    return out;
}

std::string connect(const std::string& ip) {
    std::string o;
    adb({"connect", serial(ip)}, &o);
    adb({"devices"}, &o);
    for (auto& line : split(o, '\n')) {
        auto f = split(trim(line), '\t');
        if (f.size() >= 2 && f[0] == serial(ip)) return trim(f[1]);
    }
    return "";
}

bool key(const std::string& ip, const std::string& keycode) { return shell(ip, {"input", "keyevent", keycode}) == 0; }

bool text(const std::string& ip, const std::string& s) {
    // `input text` knows no umlauts and needs spaces as %s; the whole text goes single-quoted to the device shell
    static const std::map<std::string, std::string> repl = {{"ä", "ae"}, {"ö", "oe"}, {"ü", "ue"}, {"Ä", "Ae"},
                                                            {"Ö", "Oe"}, {"Ü", "Ue"}, {"ß", "ss"}};
    std::string t = s;
    for (auto& [a, b] : repl)
        for (size_t p; (p = t.find(a)) != std::string::npos;) t.replace(p, a.size(), b);
    std::string q;
    for (char c : t) {
        if (static_cast<unsigned char>(c) >= 0x80) continue;  // other non-ASCII: not typeable
        if (c == ' ') q += "%s";
        else if (c == '\'') q += "'\\''";
        else q += c;
    }
    if (q.empty()) return true;
    return shell(ip, {"input text '" + q + "'"}) == 0;
}

bool launch(const std::string& ip, const std::string& package) {
    // the TV launcher entry first, plain launcher entry otherwise
    std::string o;
    shell(ip, {"monkey", "-p", package, "-c", "android.intent.category.LEANBACK_LAUNCHER", "1"}, &o);
    if (o.find("Events injected: 1") != std::string::npos) return true;
    shell(ip, {"monkey", "-p", package, "-c", "android.intent.category.LAUNCHER", "1"}, &o);
    return o.find("Events injected: 1") != std::string::npos;
}

bool sleep(const std::string& ip) { return key(ip, "KEYCODE_SLEEP"); }
bool wake(const std::string& ip) { return key(ip, "KEYCODE_WAKEUP"); }

std::string screenshot_png(const std::string& ip) {
    std::string o;
    if (adb({"-s", serial(ip), "exec-out", "screencap", "-p"}, &o) != 0 || o.size() < 8 || o.compare(1, 3, "PNG") != 0) return "";
    return o;
}

int tv_max_height(const std::string& ip) {
    std::string o;
    shell(ip, {"dumpsys", "display"}, &o);
    const size_t p = o.find("supportedModes");
    if (p == std::string::npos) return 0;
    const std::string modes = o.substr(p, o.find(']', p) - p);
    int best = 0;
    for (size_t q = 0; (q = modes.find("height=", q)) != std::string::npos; q += 7) best = std::max(best, std::atoi(modes.c_str() + q + 7));
    return best;
}

Cec cec_status(const std::string& ip) {
    Cec c;
    std::string o;
    if (shell(ip, {"dumpsys", "hdmi_control"}, &o) != 0) return c;
    c.enabled = o.find("mHdmiControlEnabled: true") != std::string::npos;
    // own physical address a.b.c.d → port a (stick directly at the TV)
    if (size_t p = o.find("physical_address: 0x"); p != std::string::npos) c.hdmi_port = int(std::strtol(o.substr(p + 20, 1).c_str(), nullptr, 16));
    static const std::map<std::string, std::string> vendors = {
        {"00E091", "LG"},      {"0000F0", "Samsung"}, {"080046", "Sony"},     {"00903E", "Philips"}, {"000039", "Toshiba"},
        {"008045", "Panasonic"}, {"534850", "Sharp"}, {"00D0D5", "Grundig"},  {"6B746D", "Vizio"},   {"5CAD76", "TCL"},
        {"00E036", "Pioneer"}, {"009053", "Daewoo"},  {"0005CD", "Denon"},    {"001582", "Pulse-Eight"}, {"18C086", "Hisense"}};
    // walk the log in order: answers from the TV (initiator 0) vs. our queries to it (destination 0) after the last answer
    int unanswered = 0;
    bool answered = false;
    for (auto& line : split(o, '\n')) {
        const size_t m = line.find("message=<");
        if (m == std::string::npos) continue;
        const size_t hdr = line.find("> ", m);
        if (hdr == std::string::npos || hdr + 4 > line.size()) continue;
        const char from = line[hdr + 2], to = line[hdr + 3];
        if (line.find("[R]") != std::string::npos && from == '0') {
            answered = true;
            unanswered = 0;
            if (line.find("<Device Vendor Id>") != std::string::npos) {
                std::string id;
                for (char ch : line.substr(hdr + 8)) if (std::isxdigit(static_cast<unsigned char>(ch))) id += char(std::toupper(ch));
                if (id.size() >= 6) {
                    auto v = vendors.find(id.substr(0, 6));
                    c.vendor = v != vendors.end() ? v->second : "";
                }
            }
        } else if (line.find("[S]") != std::string::npos && to == '0' &&
                   (line.find("<Give") != std::string::npos || line.find("<Get") != std::string::npos)) {
            ++unanswered;
        }
    }
    c.tv_answers = c.enabled && answered && unanswered < 4;  // a few unanswered polls: TV just off; many: CEC off
    return c;
}

std::vector<std::pair<std::string, std::string>> apps(const std::string& ip) {
    // nice names for well-known apps (others: derived from the package name)
    static const std::map<std::string, std::string> names = {
        {"com.amazon.firebat", "Prime Video"},      {"com.amazon.avod.thirdpartyclient", "Prime Video"},
        {"com.netflix.ninja", "Netflix"},           {"com.amazon.firetv.youtube", "YouTube"},
        {"com.disney.disneyplus", "Disney+"},       {"com.crunchyroll.crunchyroid", "Crunchyroll"},
        {"com.zdf.android.mediathek", "ZDF"},       {"de.swr.ard.avp.mobile.android.amazon", "ARD"},
        {"tv.twitch.android.viewer", "Twitch"},     {"com.spotify.tv.android", "Spotify"},
        {"com.amazon.bueller.music", "Amazon Music"}, {"de.prosiebensat1digital.android.joyn", "Joyn"},
        {"de.prosiebensat1digital.seventv", "7TV"}, {"com.dazn", "DAZN"}, {"de.sky.online", "WOW"},
        {"com.wbd.stream", "Max"},                  {"com.hbo.hbonow", "HBO Max"}, {"com.hbo.max.android.tv", "HBO Max"},
        {"com.apple.atve.amazon.appletv", "Apple TV"}, {"com.cbs.ott", "Paramount+"}, {"com.plexapp.android", "Plex"},
        {"org.xbmc.kodi", "Kodi"},                  {"com.rtl.rtlplus", "RTL+"}, {"de.waipu.tv", "waipu.tv"},
        {"com.zattoo.player", "Zattoo"},            {"com.magentatv.app", "MagentaTV"}, {"com.google.android.youtube.tv", "YouTube"}};
    // Amazon's own helper apps that nobody wants on a remote
    static const std::set<std::string> hidden = {
        "com.amazon.firetv.troubleshooting", "com.amazon.shoptv.firetv.client", "com.amazon.smarthomemapviewapp",
        "com.amazon.spiderpork", "com.amazon.tv.earlyaccess", "com.amazon.whasettings", "com.amazon.tv.launcher",
        "com.amazon.tv.settings.v2", "com.amazon.venezia", "com.amazon.dummy.music"};
    auto derive = [](const std::string& pkg) {  // "com.crunchyroll.crunchyroid" → "Crunchyroll"
        static const std::set<std::string> generic = {"com", "de", "tv", "org", "net", "android", "app", "apps", "amazon",
                                                     "firetv", "fire", "client", "player", "mobile", "ott", "atv", "leanback"};
        for (auto& part : split(pkg, '.'))
            if (part.size() > 2 && !generic.count(part)) {
                std::string n = part;
                n[0] = char(std::toupper(static_cast<unsigned char>(n[0])));
                return n;
            }
        return pkg;
    };
    std::string o;
    shell(ip, {"cmd", "package", "query-activities", "--brief", "-a", "android.intent.action.MAIN", "-c",
               "android.intent.category.LEANBACK_LAUNCHER"}, &o);
    std::set<std::string> pkgs;
    for (auto& line : split(o, '\n')) {
        const std::string l = trim(line);
        if (l.find('/') != std::string::npos && l.find(' ') == std::string::npos) pkgs.insert(l.substr(0, l.find('/')));
    }
    // apps that only register as normal Android apps (e.g. ZDF): only the well-known streaming apps from that list
    shell(ip, {"cmd", "package", "query-activities", "--brief", "-a", "android.intent.action.MAIN", "-c",
               "android.intent.category.LAUNCHER"}, &o);
    for (auto& line : split(o, '\n')) {
        const std::string l = trim(line);
        if (l.find('/') == std::string::npos || l.find(' ') != std::string::npos) continue;
        const std::string pkg = l.substr(0, l.find('/'));
        if (names.count(pkg)) pkgs.insert(pkg);
    }
    std::vector<std::pair<std::string, std::string>> known, other;
    std::set<std::string> used;
    for (auto& p : pkgs) {
        if (hidden.count(p)) continue;
        auto it = names.find(p);
        const std::string n = it != names.end() ? it->second : derive(p);
        if (!used.insert(n).second) continue;
        (it != names.end() ? known : other).push_back({p, n});
    }
    // well-known streaming apps first (in a sensible order), then the rest alphabetically
    static const std::vector<std::string> order = {"Prime Video", "Netflix", "YouTube", "Disney+", "Crunchyroll", "WOW", "Max",
                                                   "HBO Max", "Joyn", "RTL+", "ZDF", "ARD", "7TV", "DAZN", "Twitch", "Spotify", "Amazon Music"};
    auto rank = [&](const std::string& n) { auto i = std::find(order.begin(), order.end(), n); return int(i - order.begin()); };
    std::sort(known.begin(), known.end(), [&](auto& a, auto& b) { return rank(a.second) < rank(b.second); });
    std::sort(other.begin(), other.end(), [](auto& a, auto& b) { return a.second < b.second; });
    known.insert(known.end(), other.begin(), other.end());
    return known;
}

}  // namespace visualtv::firetv
