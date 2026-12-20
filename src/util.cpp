// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "util.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace visualtv {

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool starts_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

bool ends_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

std::vector<std::string> split(const std::string& s, char d) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t p = s.find(d, start);
        out.push_back(s.substr(start, p == std::string::npos ? std::string::npos : p - start));
        if (p == std::string::npos) break;
        start = p + 1;
    }
    return out;
}

std::string xml_escape(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            case '\'': o += "&apos;"; break;
            default: o += c;
        }
    }
    return o;
}

std::string xml_unescape(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') { o += s[i]; continue; }
        size_t semi = s.find(';', i);
        if (semi == std::string::npos || semi - i > 10) { o += s[i]; continue; }
        std::string ent = s.substr(i + 1, semi - i - 1);
        if (ent == "lt") o += '<';
        else if (ent == "gt") o += '>';
        else if (ent == "amp") o += '&';
        else if (ent == "quot") o += '"';
        else if (ent == "apos") o += '\'';
        else if (!ent.empty() && ent[0] == '#') {
            long v = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X') ? std::strtol(ent.c_str() + 2, nullptr, 16)
                                                                         : std::strtol(ent.c_str() + 1, nullptr, 10);
            if (v > 0 && v < 128) o += (char)v;
        } else { o += s.substr(i, semi - i + 1); }
        i = semi;
    }
    return o;
}

std::optional<std::string> xml_tag(const std::string& xml, const std::string& tag, size_t from, size_t* end_pos) {
    size_t pos = from;
    while ((pos = xml.find('<', pos)) != std::string::npos) {
        size_t name_start = pos + 1;
        if (name_start >= xml.size()) break;
        char first = xml[name_start];
        if (first == '/' || first == '?' || first == '!') { ++pos; continue; }
        size_t name_end = xml.find_first_of(" \t\r\n/>", name_start);
        if (name_end == std::string::npos) break;
        std::string name = xml.substr(name_start, name_end - name_start);
        size_t colon = name.find(':');
        std::string local = colon == std::string::npos ? name : name.substr(colon + 1);
        size_t gt = xml.find('>', name_end);
        if (gt == std::string::npos) break;
        if (local == tag) {
            if (xml[gt - 1] == '/') {
                if (end_pos) *end_pos = gt + 1;
                return std::string();
            }
            // exact closing tag: "</service>" must not match "</serviceType>"
            std::string closing = "</" + name;
            size_t close = gt + 1;
            while ((close = xml.find(closing, close)) != std::string::npos) {
                char after = close + closing.size() < xml.size() ? xml[close + closing.size()] : '>';
                if (after == '>' || after == ' ' || after == '\t' || after == '\r' || after == '\n') break;
                close += closing.size();
            }
            if (close == std::string::npos) return std::nullopt;
            if (end_pos) {
                size_t cgt = xml.find('>', close);
                *end_pos = cgt == std::string::npos ? xml.size() : cgt + 1;
            }
            return xml.substr(gt + 1, close - gt - 1);
        }
        pos = gt + 1;
    }
    return std::nullopt;
}

std::string fmt_time(double sec) {
    if (sec < 0 || std::isnan(sec)) return "-:--:--";
    long t = (long)sec;
    char buf[32];
    std::snprintf(buf, sizeof buf, "%ld:%02ld:%02ld", t / 3600, (t / 60) % 60, t % 60);
    return buf;
}

double parse_time(const std::string& s) {
    auto parts = split(trim(s), ':');
    if (parts.size() != 3) return -1;
    char* end = nullptr;
    double h = std::strtod(parts[0].c_str(), &end);
    if (end == parts[0].c_str()) return -1;
    double m = std::strtod(parts[1].c_str(), &end);
    if (end == parts[1].c_str()) return -1;
    double sec = std::strtod(parts[2].c_str(), &end);
    if (end == parts[2].c_str()) return -1;
    return h * 3600 + m * 60 + sec;
}

std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char)c;
        else { o += '%'; o += hex[c >> 4]; o += hex[c & 15]; }
    }
    return o;
}

std::string basename_of(const std::string& path) {
    size_t p = path.find_last_of('/');
    return p == std::string::npos ? path : path.substr(p + 1);
}

std::string extension_of(const std::string& path) {
    std::string b = basename_of(path);
    size_t p = b.find_last_of('.');
    return p == std::string::npos ? "" : lower(b.substr(p + 1));
}

void make_dir(const std::string& path) {
#ifdef _WIN32
    ::mkdir(path.c_str());
#else
    ::mkdir(path.c_str(), 0700);
#endif
}

// ---- the old name ("LG Cast": folders called lgcast) ------------------------------------------------------------
namespace {
std::string env_or(const char* env, const std::string& fallback) {
    const char* e = std::getenv(env);
    return e && *e ? std::string(e) : fallback;
}
void move_old(const std::string& base) {
    namespace fs = std::filesystem;
    if (base.empty()) return;
    std::error_code ec;
    const fs::path oldp = fs::u8path(base) / "lgcast", newp = fs::u8path(base) / "visualtv";
    if (!fs::is_directory(oldp, ec) || fs::exists(newp, ec)) return;
    fs::rename(oldp, newp, ec);
    if (ec) return;
    fs::rename(newp / "lgcast-gui.conf", newp / "visualtv-gui.conf", ec);  // the GUI's QSettings file (Linux)
    const fs::path pc = newp / "plugins.conf";                              // plugin ids were de.lgcast.*
    if (std::ifstream in{pc}) {
        std::stringstream ss;
        ss << in.rdbuf();
        std::string t = ss.str();
        for (size_t i = 0; (i = t.find("de.lgcast.", i)) != std::string::npos; i += 12) t.replace(i, 10, "de.visualtv.");
        in.close();
        std::ofstream(pc, std::ios::trunc) << t;
    }
}
}  // namespace

void migrate_old_name() {
    static const bool done = [] {
#ifdef _WIN32
        for (const char* e : {"APPDATA", "LOCALAPPDATA"}) {
            std::string b = env_or(e, "");
            for (auto& c : b) if (c == '\\') c = '/';
            move_old(b);
        }
#else
        const std::string home = env_or("HOME", "/tmp");
        move_old(env_or("XDG_CONFIG_HOME", home + "/.config"));
        move_old(env_or("XDG_CACHE_HOME", home + "/.cache"));
        move_old(env_or("XDG_DATA_HOME", home + "/.local/share"));
#endif
        return true;
    }();
    (void)done;
}

#ifdef _WIN32
// Windows: %LOCALAPPDATA%\visualtv (cache) and %APPDATA%\visualtv (settings); forward slashes work everywhere
static std::string ensure_dir(const char* env, const char* fallback) {
    migrate_old_name();
    std::string base;
    if (const char* e = std::getenv(env); e && *e) base = e;
    else if (const char* e2 = std::getenv(fallback); e2 && *e2) base = e2;
    else base = ".";
    for (auto& c : base) if (c == '\\') c = '/';
    std::string dir = base + "/visualtv";
    ::mkdir(dir.c_str());
    return dir;
}
std::string cache_dir() {
    static const std::string d = [] { std::string x = ensure_dir("LOCALAPPDATA", "TEMP") + "/cache"; ::mkdir(x.c_str()); return x; }();
    return d;
}
std::string config_dir() { return ensure_dir("APPDATA", "LOCALAPPDATA"); }
std::string tools_dir() {
    migrate_old_name();
    std::string base;
    if (const char* e = std::getenv("LOCALAPPDATA"); e && *e) base = e;
    else if (const char* e2 = std::getenv("APPDATA"); e2 && *e2) base = e2;
    else base = ".";
    for (auto& c : base) if (c == '\\') c = '/';
    return base + "/visualtv/ffmpeg/bin";
}
#else
static std::string ensure_dir(const std::string& env, const std::string& fallback_rel) {
    migrate_old_name();
    std::string base;
    if (const char* e = std::getenv(env.c_str()); e && *e) base = e;
    else base = std::string(std::getenv("HOME") ? std::getenv("HOME") : "/tmp") + "/" + fallback_rel;
    std::string dir = base + "/visualtv";
    ::mkdir(base.c_str(), 0700);
    ::mkdir(dir.c_str(), 0700);
    return dir;
}

std::string cache_dir() { return ensure_dir("XDG_CACHE_HOME", ".cache"); }
std::string config_dir() { return ensure_dir("XDG_CONFIG_HOME", ".config"); }
std::string tools_dir() {
    migrate_old_name();
    const char* x = std::getenv("XDG_DATA_HOME");
    const std::string base = x && *x ? std::string(x) : std::string(std::getenv("HOME") ? std::getenv("HOME") : "/tmp") + "/.local/share";
    return base + "/visualtv/ffmpeg/bin";
}
#endif

std::vector<uint32_t> utf8_codepoints(const std::string& s) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (n < 0 || i + size_t(n) >= s.size() + (n == 0 ? 1 : 0)) { ++i; continue; }
        uint32_t cp = n == 0 ? c : n == 1 ? (c & 0x1F) : n == 2 ? (c & 0x0F) : (c & 0x07);
        bool ok = true;
        for (int k = 1; k <= n; ++k) {
            const unsigned char d = (unsigned char)s[i + size_t(k)];
            if ((d >> 6) != 2) { ok = false; break; }
            cp = (cp << 6) | (d & 0x3F);
        }
        if (ok) out.push_back(cp);
        i += ok ? size_t(n) + 1 : 1;
    }
    return out;
}

bool use_tools_dir() {
    const std::string dir = tools_dir();
#ifdef _WIN32
    const std::string exe = dir + "/ffmpeg.exe";
    const char sep = ';';
#else
    const std::string exe = dir + "/ffmpeg";
    const char sep = ':';
#endif
    if (FILE* f = std::fopen(exe.c_str(), "rb")) std::fclose(f);
    else return false;
    const char* p = std::getenv("PATH");
    std::string cur = p ? p : "";
#ifdef _WIN32
    std::string native = dir;
    for (auto& c : native) if (c == '/') c = '\\';
    if (cur.find(native) != std::string::npos) return false;
    const std::string nv = native + sep + cur;
    _putenv_s("PATH", nv.c_str());
#else
    if (cur.find(dir) != std::string::npos) return false;
    const std::string nv = dir + sep + cur;
    ::setenv("PATH", nv.c_str(), 1);
#endif
    return true;
}

}  // namespace visualtv
