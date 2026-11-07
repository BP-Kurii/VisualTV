// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "viz/track_assets.hpp"
#include "util.hpp"

#include "viz/text.hpp"
#include <ctime>
#include <iterator>
#include <cctype>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sys/stat.h>

namespace lgcast::viz {

Rgb ColorImage::sample(float x, float y) const {
    x = std::clamp(x, 0.f, float(w - 1) - 0.001f);
    y = std::clamp(y, 0.f, float(h - 1) - 0.001f);
    int ix = int(x), iy = int(y);
    float fx = x - ix, fy = y - iy;
    auto px = [&](int xx, int yy) {
        const unsigned char* p = &rgb[(size_t(yy) * w + xx) * 3];
        return Rgb{float(p[0]), float(p[1]), float(p[2])};
    };
    int x1 = std::min(ix + 1, w - 1), y1 = std::min(iy + 1, h - 1);
    return (px(ix, iy) * (1 - fx) + px(x1, iy) * fx) * (1 - fy) + (px(ix, y1) * (1 - fx) + px(x1, y1) * fx) * fy;
}

static std::optional<ColorImage> decode_square(const std::string& file, int size, bool attached_only) {
    std::string out;
    std::vector<std::string> cmd = {"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-i", file};
    if (attached_only) cmd.insert(cmd.end(), {"-map", "0:v:0"});
    std::string s = std::to_string(size);
    cmd.insert(cmd.end(), {"-frames:v", "1", "-an", "-vf",
                           "scale=" + s + ":" + s + ":force_original_aspect_ratio=increase,crop=" + s + ":" + s, "-f", "rawvideo",
                           "-pix_fmt", "rgb24", "pipe:1"});
    if (run_capture(cmd, out) != 0 || out.size() < size_t(size) * size * 3) return std::nullopt;
    ColorImage img;
    img.w = img.h = size;
    img.rgb.assign(out.begin(), out.begin() + long(size_t(size) * size * 3));
    return img;
}

std::optional<ColorImage> load_cover(const std::string& path, int size) {
    if (auto img = decode_square(path, size, true)) return img;  // embedded (attached picture)
    std::string dir = path.substr(0, path.find_last_of('/') + 1);
    std::string base = basename_of(path);
    base = base.substr(0, base.find_last_of('.'));
    for (const std::string& name : {base + ".jpg", base + ".png", std::string("cover.jpg"), std::string("cover.png"),
                                    std::string("folder.jpg"), std::string("folder.png"), std::string("front.jpg"),
                                    std::string("Cover.jpg"), std::string("Folder.jpg"), std::string("AlbumArt.jpg")}) {
        struct stat st{};
        std::string f = dir + name;
        if (::stat(f.c_str(), &st) == 0 && S_ISREG(st.st_mode))
            if (auto img = decode_square(f, size, false)) return img;
    }
    return std::nullopt;
}

std::vector<Rgb> cover_colors(const ColorImage& img) {
    // hue histogram weighted by saturation × brightness → the vivid colours that define the cover
    constexpr int kBins = 36;
    double weight[kBins] = {}, sr[kBins] = {}, sg[kBins] = {}, sb[kBins] = {};
    double gr = 0, gg = 0, gb = 0;
    const size_t n = size_t(img.w) * img.h;
    for (size_t i = 0; i < n; ++i) {
        float r = img.rgb[i * 3] / 255.f, g = img.rgb[i * 3 + 1] / 255.f, b = img.rgb[i * 3 + 2] / 255.f;
        gr += r; gg += g; gb += b;
        float mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
        if (mx < 0.15f || d < 0.12f) continue;
        float s = d / mx;
        float h = mx == r ? std::fmod((g - b) / d, 6.f) : mx == g ? (b - r) / d + 2 : (r - g) / d + 4;
        h /= 6.f;
        if (h < 0) h += 1;
        int bin = std::min(kBins - 1, int(h * kBins));
        double w = s * mx;
        weight[bin] += w;
        sr[bin] += r * w; sg[bin] += g * w; sb[bin] += b * w;
    }
    std::vector<Rgb> out;
    std::vector<int> used;
    for (int k = 0; k < 4; ++k) {
        int best = -1;
        for (int b = 0; b < kBins; ++b) {
            bool near = false;
            for (int u : used) near |= std::min(std::abs(b - u), kBins - std::abs(b - u)) < 4;  // ≥ 40° apart
            if (!near && weight[b] > 0 && (best < 0 || weight[b] > weight[best])) best = b;
        }
        if (best < 0 || (k > 0 && weight[best] < weight[used[0]] * 0.04)) break;
        used.push_back(best);
        Rgb c{float(sr[best] / weight[best] * 255), float(sg[best] / weight[best] * 255), float(sb[best] / weight[best] * 255)};
        float mx = std::max({c.r, c.g, c.b, 1.f});
        out.push_back(c * (235.f / mx));  // full brightness – the effects modulate it themselves
    }
    if (out.empty()) {  // grey/black-and-white cover: shades of its average colour
        Rgb avg{float(gr / n * 255), float(gg / n * 255), float(gb / n * 255)};
        float mx = std::max({avg.r, avg.g, avg.b, 1.f});
        out = {avg * (235.f / mx), Rgb{230, 230, 240}};
    } else if (out.size() == 1) {
        out.push_back(out[0] * 0.55f + Rgb{255, 255, 255} * 0.45f);
    }
    return out;
}

static double parse_lrc_time(const std::string& s) {  // "mm:ss.xx"
    size_t c = s.find(':');
    if (c == std::string::npos) return -1;
    char* end = nullptr;
    double m = std::strtod(s.substr(0, c).c_str(), &end);
    double sec = std::strtod(s.substr(c + 1).c_str(), &end);
    return m * 60 + sec;
}

std::vector<LyricLine> parse_lrc(const std::string& all) {
    std::vector<LyricLine> out;
    double offset = 0;
    for (std::string line : split(all, '\n')) {
        line = trim(line);
        if (line.size() > 3 && line[0] == '\xEF') line = line.substr(3);  // UTF-8 BOM
        std::vector<double> times;
        size_t pos = 0;
        while (pos < line.size() && line[pos] == '[') {
            size_t close = line.find(']', pos);
            if (close == std::string::npos) break;
            std::string tag = line.substr(pos + 1, close - pos - 1);
            if (starts_with(lower(tag), "offset:")) offset = std::atof(tag.c_str() + 7) / 1000.0;
            else if (!tag.empty() && std::isdigit((unsigned char)tag[0])) {
                double t = parse_lrc_time(tag);
                if (t >= 0) times.push_back(t);
            }
            pos = close + 1;
        }
        std::string text = trim(line.substr(pos));
        // enhanced LRC: remove inline word timings <mm:ss.xx>
        std::string clean;
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '<') {
                size_t e = text.find('>', i);
                if (e != std::string::npos && e - i < 12) { i = e; continue; }
            }
            clean += text[i];
        }
        for (double t : times) out.push_back({std::max(0.0, t - offset), trim(clean)});
    }
    std::sort(out.begin(), out.end(), [](const LyricLine& a, const LyricLine& b) { return a.t < b.t; });
    return out;
}

static std::string read_file(const std::string& f) {
    std::ifstream in(f, std::ios::binary);
    return in ? std::string(std::istreambuf_iterator<char>(in), {}) : std::string();
}

std::vector<LyricLine> load_lyrics(const std::string& path) {
    std::string base = path.substr(0, path.find_last_of('.'));
    std::string text = read_file(base + ".lrc");
    if (text.empty()) text = read_file(base + ".LRC");
    return text.empty() ? std::vector<LyricLine>{} : parse_lrc(text);
}

// ---------------------------------------------------------------- lrclib.net ---
namespace {
// Minimal JSON reader: just enough for the lrclib.net search results.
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

double probe_seconds(const std::string& path) {
    std::string out;
    run_capture({"ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", path}, out);
    return std::atof(out.c_str());
}

std::string lrclib_search(const std::string& artist, const std::string& title, double duration) {
    std::string url = "https://lrclib.net/api/search?track_name=" + url_encode(title);
    if (!artist.empty()) url += "&artist_name=" + url_encode(artist);
    std::string out;
    if (run_capture({"curl", "-s", "-f", "-m", "10", "-A", "LGCast/1.0 (DLNA media streamer)", url}, out) != 0) return "";
    JsonParser p{out};
    Json res = p.val();
    std::string best;
    double bestDiff = 1e9;
    for (const auto& e : res.arr) {
        const Json* synced = e.get("syncedLyrics");
        if (!synced || synced->type != Json::Str || synced->s.empty()) continue;
        const Json* d = e.get("duration");
        double diff = (duration > 0 && d && d->type == Json::Num) ? std::fabs(d->n - duration) : 0;
        if (duration > 0 && diff > 4) continue;  // a different version of the song
        if (parse_lrc(synced->s).size() < 3) continue;  // junk entries
        if (diff < bestDiff) { bestDiff = diff; best = synced->s; }
    }
    return best;
}
}  // namespace

std::vector<LyricLine> find_lyrics(const std::string& path, bool online) {
    auto local = load_lyrics(path);
    if (!local.empty() || !online) return local;
    std::string dir = cache_dir() + "/lyrics";
    make_dir(dir);
    char name[32];
    std::snprintf(name, sizeof name, "/%016zx", std::hash<std::string>{}(path));
    const std::string lrc = dir + name + ".lrc", none = dir + name + ".none";
    if (std::string cached = read_file(lrc); !cached.empty()) return parse_lrc(cached);
    struct stat st{};
    if (::stat(none.c_str(), &st) == 0 && std::time(nullptr) - st.st_mtime < 7 * 24 * 3600) return {};  // nothing there lately
    auto [artist, title] = artist_title(path);
    if (artist.empty()) {  // "Artist - Title.mp3"
        size_t dash = title.find(" - ");
        if (dash != std::string::npos) { artist = trim(title.substr(0, dash)); title = trim(title.substr(dash + 3)); }
    }
    std::string text = lrclib_search(artist, title, probe_seconds(path));
    if (text.empty()) {
        std::ofstream(none) << artist << " - " << title << "\n";
        return {};
    }
    std::ofstream(lrc) << text;
    return parse_lrc(text);
}

}  // namespace lgcast::viz
