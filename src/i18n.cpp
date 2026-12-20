// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "i18n.hpp"

#include "util.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <unordered_map>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace visualtv::i18n {

namespace {

using Table = std::unordered_map<std::string, std::string>;
std::mutex mu;
Table chosen, english;  // node-based: pointers to values stay valid while entries are added
std::string cur = "en";
bool loaded = false;

// --- a small JSON reader: objects, strings (with escapes), numbers/true/false/null skipped -------------
struct Reader {
    const std::string& s;
    size_t i = 0;
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) ++i; }
    bool str(std::string& out) {
        ws();
        if (i >= s.size() || s[i] != '"') return false;
        ++i;
        out.clear();
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c != '\\') { out += c; continue; }
            if (i >= s.size()) return false;
            c = s[i++];
            switch (c) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    if (i + 4 > s.size()) return false;
                    unsigned cp = unsigned(std::strtoul(s.substr(i, 4).c_str(), nullptr, 16));
                    i += 4;
                    if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {  // surrogate pair
                        const unsigned lo = unsigned(std::strtoul(s.substr(i + 2, 4).c_str(), nullptr, 16));
                        i += 6;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    if (cp < 0x80) out += char(cp);
                    else if (cp < 0x800) { out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F)); }
                    else if (cp < 0x10000) { out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
                    else { out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F)); out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F)); }
                    break;
                }
                default: out += c;  // \" \\ \/
            }
        }
        if (i >= s.size()) return false;
        ++i;
        return true;
    }
    void skip_value() {
        ws();
        if (i >= s.size()) return;
        if (s[i] == '"') { std::string d; str(d); return; }
        if (s[i] == '{' || s[i] == '[') {
            const char open = s[i], close = open == '{' ? '}' : ']';
            int depth = 0;
            while (i < s.size()) {
                if (s[i] == '"') { std::string d; str(d); continue; }
                if (s[i] == open) ++depth;
                else if (s[i] == close && --depth == 0) { ++i; return; }
                ++i;
            }
            return;
        }
        while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']') ++i;
    }
    // flat object of strings; "_meta": {…} is read into `meta`
    bool object(Table& out, Table* meta) {
        ws();
        if (i >= s.size() || s[i] != '{') return false;
        ++i;
        while (true) {
            ws();
            if (i < s.size() && s[i] == '}') { ++i; return true; }
            std::string key;
            if (!str(key)) return false;
            ws();
            if (i >= s.size() || s[i] != ':') return false;
            ++i;
            ws();
            if (i < s.size() && s[i] == '"') {
                std::string v;
                if (!str(v)) return false;
                out[key] = v;
            } else if (key == "_meta" && meta && i < s.size() && s[i] == '{') {
                if (!object(*meta, nullptr)) return false;
            } else {
                skip_value();
            }
            ws();
            if (i < s.size() && s[i] == ',') { ++i; continue; }
            if (i < s.size() && s[i] == '}') { ++i; return true; }
            return false;
        }
    }
};

bool read_file(const std::string& path, Table& out, Table* meta = nullptr) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    if (!in) return false;
    std::stringstream ss;
    ss << in.rdbuf();
    std::string s = ss.str();
    if (s.size() >= 3 && s.compare(0, 3, "\xEF\xBB\xBF") == 0) s.erase(0, 3);  // BOM
    Reader r{s};
    return r.object(out, meta);
}

std::string exe_dir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(sizeof buf / sizeof buf[0]));
    return n ? fs::path(std::wstring(buf, n)).parent_path().u8string() : ".";
#else
    char buf[4096];
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof buf - 1);
    return n > 0 ? fs::path(std::string(buf, size_t(n))).parent_path().u8string() : ".";
#endif
}

std::string user_lang_dir() {
    migrate_old_name();
#ifdef _WIN32
    return config_dir() + "/language";
#else
    const char* x = std::getenv("XDG_DATA_HOME");
    const std::string base = x && *x ? std::string(x) : std::string(std::getenv("HOME") ? std::getenv("HOME") : "/tmp") + "/.local/share";
    return base + "/visualtv/language";
#endif
}

std::vector<std::string> all_dirs() {
    const fs::path exe = fs::u8path(exe_dir());
    std::vector<std::string> out;
    std::error_code ec;
    for (const fs::path& d : {exe / "language", exe.parent_path() / "share" / "visualtv" / "language", fs::u8path(user_lang_dir())})
        if (fs::is_directory(d, ec)) out.push_back(d.lexically_normal().u8string());
    return out;
}

void load_lang(const std::string& code, Table& t) {
    for (const auto& d : all_dirs()) read_file(d + "/" + code + ".json", t);
}

std::string conf_path() { return config_dir() + "/language.conf"; }

std::string clean(std::string c) {
    std::transform(c.begin(), c.end(), c.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
    const auto cut = c.find_first_of("_-.@");
    if (cut != std::string::npos) c = c.substr(0, cut);
    return c;
}

}  // namespace

std::string system_language() {
#ifdef _WIN32
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0) {
        std::string s;
        for (wchar_t* p = name; *p; ++p) s += char(*p);
        return clean(s);
    }
    return "en";
#else
    for (const char* v : {"LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG"}) {
        const char* e = std::getenv(v);
        if (e && *e) {
            std::string s = e;
            s = s.substr(0, s.find(':'));  // LANGUAGE may list several
            if (s != "C" && s != "POSIX") return clean(s);
        }
    }
    return "en";
#endif
}

std::string configured() {
    std::ifstream in(fs::u8path(conf_path()));
    std::string c;
    std::getline(in, c);
    while (!c.empty() && (c.back() == '\r' || c.back() == ' ')) c.pop_back();
    return c;
}

void set_configured(const std::string& code) {
    std::ofstream out(fs::u8path(conf_path()), std::ios::trunc);
    out << code << "\n";
}

std::vector<std::string> dirs() { return all_dirs(); }

std::vector<Language> available() {
    std::map<std::string, std::string> found;
    for (const auto& d : all_dirs()) {
        std::error_code ec;
        for (fs::directory_iterator it(fs::u8path(d), ec), end; !ec && it != end; it.increment(ec)) {
            const fs::path p = it->path();
            if (p.extension() != ".json") continue;
            const std::string code = p.stem().u8string();
            if (code.empty() || code.find('.') != std::string::npos) continue;  // "<plugin>.<code>.json" are not languages
            Table dummy, meta;
            if (!read_file(p.u8string(), dummy, &meta)) continue;
            found[code] = meta.count("name") ? meta["name"] : code;
        }
    }
    std::vector<Language> out;
    for (const auto& [c, n] : found) out.push_back({c, n});
    return out;
}

void init(const std::string& code) {
    std::lock_guard<std::mutex> l(mu);
    std::string want = code.empty() ? configured() : code;
    if (want.empty() || want == "auto") want = system_language();
    english.clear(); chosen.clear();
    load_lang("en", english);  // English is the base language: everything missing elsewhere falls back to it
    bool have = false;
    for (const auto& d : all_dirs()) {
        std::error_code ec;
        have |= fs::exists(fs::u8path(d + "/" + want + ".json"), ec);
    }
    if (!have) want = "en";
    if (want != "en") load_lang(want, chosen);
    cur = want;
    loaded = true;
}

const char* tr(const char* id) {
    if (!id) return "";
    if (!loaded) init();
    const std::string key = id;
    if (cur != "en") {
        auto it = chosen.find(key);
        if (it != chosen.end() && !it->second.empty()) return it->second.c_str();
    }
    auto it = english.find(key);
    if (it != english.end() && !it->second.empty()) return it->second.c_str();
    return id;
}

bool has(const std::string& id) {
    if (!loaded) init();
    return (cur != "en" && chosen.count(id)) || english.count(id);
}

std::string tr_or(const std::string& id, const std::string& fallback) {
    if (!loaded) init();
    return has(id) ? std::string(tr(id.c_str())) : fallback;  // else the plugin/effect's own text
}

std::string fmt(const char* id, std::initializer_list<std::string> args) {
    std::string s = tr(id), out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 1 < s.size() && s[i + 1] >= '1' && s[i + 1] <= '9') {
            const size_t n = size_t(s[i + 1] - '1');
            if (n < args.size()) { out += *(args.begin() + long(n)); ++i; continue; }
        }
        out += s[i];
    }
    return out;
}

std::string current() {
    if (!loaded) init();
    return cur;
}

void add_plugin_files(const std::string& base) {
    if (!loaded) init();
    std::lock_guard<std::mutex> l(mu);
    read_file(base + ".en.json", english);
    if (cur != "en") read_file(base + "." + cur + ".json", chosen);
}

}  // namespace visualtv::i18n
