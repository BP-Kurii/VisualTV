// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "exif.hpp"
#include "i18n.hpp"

#include "util.hpp"

#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace visualtv {

namespace {
struct Tiff {
    const unsigned char* d;
    size_t n;
    bool le;
    bool ok(size_t off, size_t len) const { return off <= n && len <= n - off; }
    unsigned u16(size_t o) const { return ok(o, 2) ? (le ? d[o] | d[o + 1] << 8 : d[o] << 8 | d[o + 1]) : 0; }
    uint32_t u32(size_t o) const {
        if (!ok(o, 4)) return 0;
        return le ? uint32_t(d[o]) | uint32_t(d[o + 1]) << 8 | uint32_t(d[o + 2]) << 16 | uint32_t(d[o + 3]) << 24
                  : uint32_t(d[o]) << 24 | uint32_t(d[o + 1]) << 16 | uint32_t(d[o + 2]) << 8 | uint32_t(d[o + 3]);
    }
};
struct Entry {
    unsigned tag, type;
    uint32_t count, value_off;  // value_off: where the value is (inline in the entry if ≤ 4 bytes)
};
size_t type_size(unsigned t) { return t == 3 ? 2 : (t == 4 || t == 9) ? 4 : (t == 5 || t == 10) ? 8 : 1; }

std::vector<Entry> read_ifd(const Tiff& t, uint32_t off) {
    std::vector<Entry> out;
    if (!t.ok(off, 2)) return out;
    unsigned n = t.u16(off);
    if (n > 512) return out;
    for (unsigned i = 0; i < n; ++i) {
        size_t e = off + 2 + size_t(i) * 12;
        if (!t.ok(e, 12)) break;
        Entry en{t.u16(e), t.u16(e + 2), t.u32(e + 4), uint32_t(e + 8)};
        if (type_size(en.type) * en.count > 4) en.value_off = t.u32(e + 8);
        out.push_back(en);
    }
    return out;
}
std::string ascii(const Tiff& t, const Entry& e) {
    if (!t.ok(e.value_off, e.count)) return "";
    std::string s(reinterpret_cast<const char*>(t.d + e.value_off), e.count);
    return trim(s.substr(0, s.find('\0')));
}
double rational(const Tiff& t, uint32_t off) {
    uint32_t a = t.u32(off), b = t.u32(off + 4);
    return b ? double(a) / b : 0;
}
double dms(const Tiff& t, const Entry& e) {  // degrees, minutes, seconds
    if (e.type != 5 || e.count < 3) return 0;
    return rational(t, e.value_off) + rational(t, e.value_off + 8) / 60 + rational(t, e.value_off + 16) / 3600;
}
}  // namespace

std::optional<ExifInfo> read_exif(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    unsigned char h[4];
    if (!in.read(reinterpret_cast<char*>(h), 2) || h[0] != 0xFF || h[1] != 0xD8) return std::nullopt;  // JPEG only
    // walk the segments up to the start of the image data
    while (in.read(reinterpret_cast<char*>(h), 4)) {
        if (h[0] != 0xFF) return std::nullopt;
        const unsigned marker = h[1], len = unsigned(h[2]) << 8 | h[3];
        if (marker == 0xDA || len < 2) return std::nullopt;
        std::vector<unsigned char> seg(len - 2);
        if (!in.read(reinterpret_cast<char*>(seg.data()), std::streamsize(seg.size()))) return std::nullopt;
        if (marker != 0xE1 || seg.size() < 14 || std::memcmp(seg.data(), "Exif\0\0", 6) != 0) continue;
        Tiff t{seg.data() + 6, seg.size() - 6, seg[6] == 'I'};
        if (t.u16(2) != 42) return std::nullopt;
        ExifInfo info;
        uint32_t exifIfd = 0, gpsIfd = 0;
        for (const Entry& e : read_ifd(t, t.u32(4))) {
            if (e.tag == 0x0112) info.orientation = int(t.u16(e.value_off));
            else if (e.tag == 0x0132) info.datetime = ascii(t, e);
            else if (e.tag == 0x8769) exifIfd = t.u32(e.value_off);
            else if (e.tag == 0x8825) gpsIfd = t.u32(e.value_off);
        }
        if (info.orientation < 1 || info.orientation > 8) info.orientation = 1;
        if (exifIfd)
            for (const Entry& e : read_ifd(t, exifIfd))
                if (e.tag == 0x9003) info.datetime = ascii(t, e);
        if (gpsIfd) {
            char latRef = 'N', lonRef = 'E';
            double lat = 0, lon = 0;
            int found = 0;
            for (const Entry& e : read_ifd(t, gpsIfd)) {
                if (e.tag == 1 && e.count >= 1 && t.ok(e.value_off, 1)) latRef = char(t.d[e.value_off]);
                else if (e.tag == 2) { lat = dms(t, e); ++found; }
                else if (e.tag == 3 && e.count >= 1 && t.ok(e.value_off, 1)) lonRef = char(t.d[e.value_off]);
                else if (e.tag == 4) { lon = dms(t, e); ++found; }
            }
            if (found == 2 && (lat != 0 || lon != 0) && std::fabs(lat) <= 90 && std::fabs(lon) <= 180) {
                info.has_gps = true;
                info.lat = latRef == 'S' ? -lat : lat;
                info.lon = lonRef == 'W' ? -lon : lon;
            }
        }
        return info;
    }
    return std::nullopt;
}

std::string german_date(const std::string& dt) {
    static const char* months[] = {"core.exif.month_01", "core.exif.month_02", "core.exif.month_03", "core.exif.month_04",
                                   "core.exif.month_05", "core.exif.month_06", "core.exif.month_07", "core.exif.month_08",
                                   "core.exif.month_09", "core.exif.month_10", "core.exif.month_11", "core.exif.month_12"};
    int y = 0, m = 0, d = 0;
    if (std::sscanf(dt.c_str(), "%d:%d:%d", &y, &m, &d) != 3 || y < 1900 || m < 1 || m > 12 || d < 1 || d > 31) return "";
    return i18n::fmt("core.exif.date", {std::to_string(d), i18n::tr(months[m - 1]), std::to_string(y)});
}

namespace {
std::mutex g_place_mu;
std::map<std::string, std::string> g_places;
bool g_places_loaded = false;
std::chrono::steady_clock::time_point g_last_request{};

// value of a string field in (flat enough) JSON: "key":"value"
std::string json_field(const std::string& j, const std::string& key) {
    size_t p = j.find("\"" + key + "\":\"");
    if (p == std::string::npos) return "";
    p += key.size() + 4;
    std::string out;
    for (; p < j.size() && j[p] != '"'; ++p) {
        if (j[p] == '\\' && p + 1 < j.size()) {
            char e = j[++p];
            if (e == 'u' && p + 4 < j.size()) {  // \uXXXX (BMP) → UTF-8
                unsigned cp = unsigned(std::strtoul(j.substr(p + 1, 4).c_str(), nullptr, 16));
                p += 4;
                if (cp < 0x80) out += char(cp);
                else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 63)); }
                else { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 63)); out += char(0x80 | (cp & 63)); }
            } else out += e == 'n' ? ' ' : e;
        } else out += j[p];
    }
    return out;
}
}  // namespace

std::string place_name(double lat, double lon, bool online) {
    char key[48];
    std::snprintf(key, sizeof key, "%.3f,%.3f", lat, lon);  // ~100 m: photos of one place share a lookup
    const std::string file = cache_dir() + "/places.tsv";
    std::unique_lock<std::mutex> lk(g_place_mu);  // also serialises the requests (≤ 1/s, Nominatim policy)
    if (!g_places_loaded) {
        g_places_loaded = true;
        std::ifstream in(file);
        for (std::string l; std::getline(in, l);) {
            size_t tab = l.find('\t');
            if (tab != std::string::npos) g_places[l.substr(0, tab)] = l.substr(tab + 1);
        }
    }
    if (auto it = g_places.find(key); it != g_places.end()) return it->second;
    if (!online) return "";
    const auto wait = std::chrono::milliseconds(1100) - (std::chrono::steady_clock::now() - g_last_request);
    if (wait.count() > 0) std::this_thread::sleep_for(wait);
    g_last_request = std::chrono::steady_clock::now();
    char url[256];
    std::snprintf(url, sizeof url,
                  "https://nominatim.openstreetmap.org/reverse?format=jsonv2&zoom=10&accept-language=de&lat=%.5f&lon=%.5f", lat, lon);
    std::string out;
    if (run_capture({"curl", "-s", "-f", "-m", "8", "-A", "VisualTV/1.0 (DLNA media streamer; photo captions)", url}, out) != 0)
        return "";  // offline: try again next time
    std::string place;
    for (const char* k : {"city", "town", "village", "municipality", "county", "state"})
        if (place.empty()) place = json_field(out, k);
    const std::string country = json_field(out, "country");
    std::string name = place.empty() ? country : country.empty() || country == "Deutschland" ? place : place + ", " + country;
    g_places[key] = name;  // also "" (nothing there, e.g. at sea): don't ask again
    std::ofstream(file, std::ios::app) << key << '\t' << name << '\n';
    return name;
}

std::string photo_caption(const std::string& path, bool online) {
    auto e = read_exif(path);
    if (!e) return "";
    std::string date = german_date(e->datetime), place = e->has_gps ? place_name(e->lat, e->lon, online) : "";
    if (date.empty()) return place;
    return place.empty() ? date : date + " · " + place;
}

}  // namespace visualtv
