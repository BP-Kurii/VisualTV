// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "songinfo.hpp"

#include "json.hpp"
#include "util.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <mutex>
#include <sstream>
#include <sys/stat.h>
#include <thread>
#include <vector>

namespace visualtv {

namespace {

const char* const kAgent = "VisualTV/1.0 (DLNA media streamer; song details)";

// MusicBrainz allows one request per second per client
std::mutex g_rate;
std::chrono::steady_clock::time_point g_last{};

bool fetch(const std::string& url, std::string& out) {
    std::lock_guard<std::mutex> lk(g_rate);
    for (int attempt = 0; attempt < 4; ++attempt) {  // "503 busy" happens now and then: back off and try again
        const auto gap = std::chrono::milliseconds(attempt == 0 ? 1100 : 1500 * attempt);
        const auto wait = g_last + gap - std::chrono::steady_clock::now();
        if (wait.count() > 0) std::this_thread::sleep_for(wait);
        g_last = std::chrono::steady_clock::now();
        out.clear();
        if (run_capture({"curl", "-s", "-m", "10", "-A", kAgent, "-H", "Accept: application/json", "-w", "\n%{http_code}", url}, out) != 0)
            return false;  // no network
        const auto nl = out.find_last_of('\n');
        const int code = nl == std::string::npos ? 0 : std::atoi(out.c_str() + nl + 1);
        if (nl != std::string::npos) out.erase(nl);
        if (code == 200 && !out.empty()) return true;
        if (code != 503 && code != 429) return false;
    }
    return false;
}

std::string str(const Json* j) { return j && j->type == Json::Str ? j->s : std::string(); }
double num(const Json* j) { return j && j->type == Json::Num ? j->n : 0; }

// the three most voted entries of a "tags" / "genres" array, most voted first: "soundtrack, rock, pop rock"
std::string top_tag(const Json* arr) {
    if (!arr || arr->type != Json::Arr) return "";
    std::vector<std::pair<double, std::string>> v;
    for (const auto& t : arr->arr) v.push_back({num(t.get("count")), str(t.get("name"))});
    std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string out;
    for (size_t i = 0; i < v.size() && i < 3; ++i) out += (i ? ", " : "") + v[i].second;
    return out;
}

std::string credit(const Json* ac) {  // "artist-credit": names joined with their join phrases
    std::string s;
    if (ac && ac->type == Json::Arr)
        for (const auto& c : ac->arr) s += str(c.get("name")) + str(c.get("joinphrase"));
    return s;
}

std::string esc(const std::string& s) {  // Lucene phrase: escape quotes and backslashes
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    return o;
}

std::string cache_file(const std::string& artist, const std::string& title) {
    const std::string key = lower(trim(artist)) + "|" + lower(trim(title)) + "|v4";  // v4: artist genre when the song isn't found
    uint32_t h = 2166136261u;
    for (unsigned char c : key) { h ^= c; h *= 16777619u; }
    const std::string dir = cache_dir() + "/songinfo";
    make_dir(dir);
    char name[24];
    std::snprintf(name, sizeof name, "/%08x", h);
    return dir + name;
}

bool load(const std::string& f, SongInfo& s) {
    std::ifstream in(f);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "artist") s.artist = v;
        else if (k == "title") s.title = v;
        else if (k == "album") s.album = v;
        else if (k == "genre") s.genre = v;
        else if (k == "year") s.year = std::atoi(v.c_str());
    }
    return true;
}

void save(const std::string& f, const SongInfo& s) {
    auto one = [](std::string v) { std::replace(v.begin(), v.end(), '\n', ' '); return v; };
    std::ofstream out(f + ".tmp");
    out << "artist=" << one(s.artist) << "\ntitle=" << one(s.title) << "\nalbum=" << one(s.album) << "\ngenre=" << one(s.genre)
        << "\nyear=" << s.year << "\n";
    out.close();
    std::rename((f + ".tmp").c_str(), f.c_str());
}

// an artist's genres (curated), else its most voted tags
std::string artist_genre(const std::string& id) {
    std::string out;
    if (id.empty() || !fetch("https://musicbrainz.org/ws/2/artist/" + id + "?fmt=json&inc=genres+tags", out)) return "";
    JsonParser pa{out};
    const Json art = pa.val();
    std::string g = top_tag(art.get("genres"));
    return g.empty() ? top_tag(art.get("tags")) : g;
}

// the song itself isn't listed under this title (e.g. only under its Japanese one): the artist's genre still says
// how to dance – if the artist is found unambiguously
std::optional<SongInfo> artist_one(const std::string& artist, const std::string& title) {
    std::string out;
    if (artist.empty() || !fetch("https://musicbrainz.org/ws/2/artist?fmt=json&limit=3&query=" + url_encode("artist:\"" + esc(artist) + "\""), out))
        return std::nullopt;
    JsonParser p{out};
    const Json res = p.val();
    const Json* arts = res.get("artists");
    if (!arts || arts->type != Json::Arr) return SongInfo{};
    // the first close match that has a genre ("Charly Lownoise" alone has none, the duo listed next does)
    for (const auto& a : arts->arr) {
        if (num(a.get("score")) < 95) break;
        SongInfo s;
        s.genre = artist_genre(str(a.get("id")));
        if (s.genre.empty()) continue;
        s.artist = str(a.get("name"));
        s.title = title;  // as given (year and album stay unknown)
        return s;
    }
    return SongInfo{};
}

// the whole artist credit, then (duos in another order, "A & B", "A feat. B", "A x B") each name on its own
std::optional<SongInfo> artist_only(const std::string& artist, const std::string& title) {
    auto r = artist_one(artist, title);
    if (!r || !r->genre.empty()) return r;
    const std::string low = lower(artist);
    for (const char* sep : {" & ", " feat. ", " feat ", " ft. ", " x ", " vs. ", " vs ", " and ", ", "}) {
        const auto p = low.find(sep);
        if (p == std::string::npos) continue;
        for (const std::string& part : {artist.substr(0, p), artist.substr(p + std::string(sep).size())}) {
            auto q = artist_one(trim(part), title);
            if (!q) return q;  // network error: ask again next time
            if (!q->genre.empty()) return q;
        }
        break;
    }
    return r;
}

std::optional<SongInfo> lookup(const std::string& artist, const std::string& title) {
    std::string q = "recording:\"" + esc(title) + "\"";
    if (!artist.empty()) q += " AND artist:\"" + esc(artist) + "\"";
    std::string out;
    if (!fetch("https://musicbrainz.org/ws/2/recording?fmt=json&limit=25&query=" + url_encode(q), out)) return std::nullopt;
    JsonParser p{out};
    const Json res = p.val();
    const Json* recs = res.get("recordings");
    if (!recs || recs->type != Json::Arr || recs->arr.empty()) return artist_only(artist, title);  // song not found
    // the good matches (score within 15 of the top), of these the earliest release (the original, not a
    // compilation, live version or remix years later); undated entries count as latest
    auto key = [](const std::string& d) { return d.empty() ? std::string("9999") : d; };
    double top = 0;
    for (const auto& r : recs->arr) top = std::max(top, num(r.get("score")));
    if (top < 70) return artist_only(artist, title);
    const Json* pick = nullptr;
    for (const auto& r : recs->arr) {
        if (num(r.get("score")) < std::max(70.0, top - 15)) continue;
        if (!pick || key(str(r.get("first-release-date"))) < key(str(pick->get("first-release-date")))) pick = &r;
    }
    SongInfo s;
    s.title = str(pick->get("title"));
    s.artist = credit(pick->get("artist-credit"));
    if (const std::string d = str(pick->get("first-release-date")); d.size() >= 4) s.year = std::atoi(d.substr(0, 4).c_str());
    // album: the earliest studio album (no compilation / live / soundtrack) among all good matches' releases,
    // else the earliest single / EP, else any release
    std::string albumDate = "9999", otherDate = "9999", other;
    for (const auto& r : recs->arr) {
        if (num(r.get("score")) < std::max(70.0, top - 15)) continue;
        const Json* rels = r.get("releases");
        if (!rels || rels->type != Json::Arr) continue;
        for (const auto& rl : rels->arr) {
            if (str(rl.get("status")) == "Bootleg") continue;
            const std::string d = key(str(rl.get("date"))), t = str(rl.get("title"));
            const Json* rg = rl.get("release-group");
            const Json* sec = rg ? rg->get("secondary-types") : nullptr;
            const bool plain = !sec || sec->arr.empty();
            const bool album = rg && str(rg->get("primary-type")) == "Album" && plain;
            if (album && d < albumDate) { s.album = t; albumDate = d; }
            else if (!album && plain && d < otherDate) { other = t; otherDate = d; }
        }
    }
    if (s.album.empty()) s.album = other;
    s.genre = top_tag(pick->get("tags"));
    if (s.genre.empty()) {  // no tags on the recording: the artist's genres
        const Json* ac = pick->get("artist-credit");
        if (ac && ac->type == Json::Arr && !ac->arr.empty())
            if (const Json* a = ac->arr[0].get("artist"); a && !str(a->get("id")).empty())
                s.genre = artist_genre(str(a->get("id")));
    }
    return s;
}

}  // namespace

std::pair<std::string, std::string> split_artist_title(const std::string& s) {
    for (const char* sep : {" - ", " – ", " — ", " -- "}) {
        const auto p = s.find(sep);
        if (p != std::string::npos && p > 0) return {trim(s.substr(0, p)), trim(s.substr(p + std::string(sep).size()))};
    }
    return {"", trim(s)};
}

std::string clean_title(const std::string& title, const std::string& artist) {
    std::string t = title;
    // bracketed junk: "(Official Video)", "[HD]", "(128kbit_AAC)", "(480p_H.264-AAC)", "(Video Original Version)"
    static const char* const junk[] = {"official", "video", "audio", "lyric", "kbit", "aac", "h.264", "1080p", "720p", "480p",
                                       "360p", "240p", " hd", "[hd", "(hd", "hq", "remaster", "clip", "explicit", "uncut", "version"};
    for (int pass = 0; pass < 6; ++pass) {
        bool changed = false;
        static const char pairs[2][2] = {{'(', ')'}, {'[', ']'}};
        for (const auto& pr : pairs) {
            const char o = pr[0], c = pr[1];
            for (size_t a = t.find(o); a != std::string::npos; a = t.find(o, a + 1)) {
                const size_t b = t.find(c, a);
                if (b == std::string::npos) break;
                const std::string in = lower(t.substr(a, b - a + 1));
                bool bad = false;
                for (const char* j : junk) bad |= in.find(j) != std::string::npos;
                // a date or year in brackets: TV shows, live dates ("(Starparade 14.06.1979)", "(Live 1985)")
                for (size_t q = 0; q + 4 <= in.size() && !bad; ++q)
                    bad = (in[q] == '1' || in[q] == '2') && (in[q + 1] == '9' || in[q + 1] == '0') && std::isdigit((unsigned char)in[q + 2]) &&
                          std::isdigit((unsigned char)in[q + 3]) && (q + 4 == in.size() || !std::isdigit((unsigned char)in[q + 4])) &&
                          (q == 0 || !std::isdigit((unsigned char)in[q - 1]));
                if (bad) { t.erase(a, b - a + 1); changed = true; break; }
            }
        }
        if (!changed) break;
    }
    // trailing junk words, also repeated: "… 1989 HD", "… Official Video HQ"; a glued-on resolution ("Tiger480p")
    for (bool cut = true; cut;) {
        cut = false;
        t = trim(t);
        if (t.size() > 5 && (t.back() == 'p' || t.back() == 'P')) {
            size_t d = t.size() - 1;
            while (d > 0 && std::isdigit((unsigned char)t[d - 1])) --d;
            const size_t digits = t.size() - 1 - d;
            if (digits >= 3 && digits <= 4) { t.erase(d); cut = true; continue; }
        }
        const auto sp = t.find_last_of(' ');
        if (sp == std::string::npos) break;
        const std::string w = lower(t.substr(sp + 1));
        const bool year = w.size() == 4 && (w[0] == '1' || w[0] == '2') && std::all_of(w.begin(), w.end(), ::isdigit);
        if (year || w == "hd" || w == "hq" || w == "4k" || w == "official" || w == "video" || w == "lyrics") { t.erase(sp); cut = true; }
    }
    if (!artist.empty()) {  // "Artist - Title" or "Artist Title"
        auto [a, rest] = split_artist_title(t);
        if (!a.empty() && lower(a) == lower(trim(artist))) t = rest;
        else if (lower(t).rfind(lower(trim(artist)) + " ", 0) == 0) t = trim(t.substr(trim(artist).size()));
    }
    // collapse runs of spaces
    std::string o;
    for (char c : t)
        if (!(c == ' ' && !o.empty() && o.back() == ' ')) o += c;
    return trim(o);
}

std::optional<SongInfo> song_info(const std::string& artist, const std::string& title, bool online) {
    if (trim(title).empty()) return std::nullopt;
    const std::string f = cache_file(artist, title);
    SongInfo s;
    if (load(f, s)) return s;
    struct stat st{};
    if (::stat((f + ".none").c_str(), &st) == 0 && std::time(nullptr) - st.st_mtime < 7 * 24 * 3600) return std::nullopt;
    if (!online) return std::nullopt;
    auto r = lookup(artist, title);
    if (!r) return std::nullopt;  // network error: ask again next time
    if (r->title.empty()) {       // not found: remember for a week
        std::ofstream(f + ".none") << "\n";
        return std::nullopt;
    }
    save(f, *r);
    return r;
}

}  // namespace visualtv
