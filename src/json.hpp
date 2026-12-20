// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <cctype>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace visualtv {

// Minimal JSON reader: enough for the web APIs used here (lrclib.net, MusicBrainz).
struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;
    const Json* get(const std::string& k) const {
        for (auto& [key, v] : obj)
            if (key == k) return &v;
        return nullptr;
    }
};
struct JsonParser {
    const std::string& t;
    size_t i = 0;
    void ws() { while (i < t.size() && std::isspace((unsigned char)t[i])) ++i; }
    static void put_utf8(std::string& o, unsigned cp) {
        if (cp < 0x80) o += char(cp);
        else if (cp < 0x800) { o += char(0xC0 | (cp >> 6)); o += char(0x80 | (cp & 63)); }
        else if (cp < 0x10000) { o += char(0xE0 | (cp >> 12)); o += char(0x80 | ((cp >> 6) & 63)); o += char(0x80 | (cp & 63)); }
        else { o += char(0xF0 | (cp >> 18)); o += char(0x80 | ((cp >> 12) & 63)); o += char(0x80 | ((cp >> 6) & 63)); o += char(0x80 | (cp & 63)); }
    }
    std::string str() {
        std::string o;
        ++i;  // "
        while (i < t.size() && t[i] != '"') {
            char c = t[i++];
            if (c != '\\' || i >= t.size()) { o += c; continue; }
            char e = t[i++];
            switch (e) {
                case 'n': o += '\n'; break;
                case 't': o += '\t'; break;
                case 'r': break;
                case 'b': case 'f': break;
                case 'u': {
                    unsigned cp = unsigned(std::strtoul(t.substr(i, 4).c_str(), nullptr, 16));
                    i += 4;
                    if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= t.size() && t[i] == '\\' && t[i + 1] == 'u') {  // surrogate pair
                        unsigned lo = unsigned(std::strtoul(t.substr(i + 2, 4).c_str(), nullptr, 16));
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        i += 6;
                    }
                    put_utf8(o, cp);
                    break;
                }
                default: o += e;
            }
        }
        ++i;
        return o;
    }
    Json val(int depth = 0) {
        Json j;
        ws();
        if (i >= t.size() || depth > 32) return j;
        char c = t[i];
        if (c == '"') { j.type = Json::Str; j.s = str(); }
        else if (c == '[') {
            j.type = Json::Arr;
            ++i;
            while (true) {
                ws();
                if (i >= t.size() || t[i] == ']') { ++i; break; }
                j.arr.push_back(val(depth + 1));
                ws();
                if (i < t.size() && t[i] == ',') ++i;
            }
        } else if (c == '{') {
            j.type = Json::Obj;
            ++i;
            while (true) {
                ws();
                if (i >= t.size() || t[i] == '}') { ++i; break; }
                if (t[i] != '"') { ++i; continue; }
                std::string k = str();
                ws();
                if (i < t.size() && t[i] == ':') ++i;
                j.obj.push_back({k, val(depth + 1)});
                ws();
                if (i < t.size() && t[i] == ',') ++i;
            }
        } else if (t.compare(i, 4, "true") == 0) { j.type = Json::Bool; j.b = true; i += 4; }
        else if (t.compare(i, 5, "false") == 0) { j.type = Json::Bool; i += 5; }
        else if (t.compare(i, 4, "null") == 0) { i += 4; }
        else {
            char* end = nullptr;
            j.n = std::strtod(t.c_str() + i, &end);
            j.type = Json::Num;
            i = size_t(end - t.c_str());
            if (end == t.c_str()) ++i;
        }
        return j;
    }
};

}  // namespace visualtv
