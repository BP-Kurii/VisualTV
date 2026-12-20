// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "viz/style.hpp"

#include "songinfo.hpp"
#include "util.hpp"
#include "viz/text.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <complex>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace visualtv::viz {

namespace {

using cd = std::complex<double>;

void fft(std::vector<cd>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2 * M_PI / double(len);
        const cd wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            cd w(1);
            for (size_t j = 0; j < len / 2; ++j) {
                const cd u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

bool has_any(const std::string& g, std::initializer_list<const char*> words) {
    for (const char* w : words)
        if (g.find(w) != std::string::npos) return true;
    return false;
}

}  // namespace

namespace {
std::optional<DanceStyle> style_of_one(const std::string& g);
}  // namespace

std::optional<DanceStyle> style_from_genre(const std::string& genre) {
    // several genres ("soundtrack, rock, pop rock", most important first): the first one that says something – but a
    // dance-specific one further down beats a vague first one ("pop, disco, europop" is disco, "dance, happy hardcore"
    // hakken)
    auto vague = [](DanceStyle s) { return s == DanceStyle::Club || s == DanceStyle::Pop || s == DanceStyle::Eurodance; };
    auto specific = [](DanceStyle s) {
        return s == DanceStyle::Disco || s == DanceStyle::Hakken || s == DanceStyle::Schunkeln || s == DanceStyle::RockNRoll ||
               s == DanceStyle::Bhangra || s == DanceStyle::Kawaii || s == DanceStyle::Latin || s == DanceStyle::Tango ||
               s == DanceStyle::Jumpstyle;
    };
    std::optional<DanceStyle> first;
    for (const auto& part : split(genre, ',')) {
        const auto st = style_of_one(lower(trim(part)));
        if (!st) continue;
        if (!first) {
            first = st;
            if (!vague(*st)) return st;
        } else if (specific(*st)) {
            return st;
        }
    }
    return first;
}

namespace {
std::optional<DanceStyle> style_of_one(const std::string& g) {
    if (g.empty()) return std::nullopt;
    if (has_any(g, {"tango"})) return DanceStyle::Tango;
    if (has_any(g, {"latin rock"})) return DanceStyle::Band;  // Santana: a rock band, not lambada
    if (has_any(g, {"twist", "surf rock", "surf music", "merseybeat", "go-go", "frat rock", "motown", "northern soul", "madison"}))
        return DanceStyle::Twist;  // before "rock" / "soul"
    if (has_any(g, {"lambada", "latin", "salsa", "samba", "bachata", "merengue", "cumbia", "zouk", "forro", "reggaeton"}))
        return DanceStyle::Latin;
    if (has_any(g, {"jumpstyle", "jump style", "jumping all over"})) return DanceStyle::Jumpstyle;
    if (has_any(g, {"kawaii", "idol metal", "j-metal", "cute metal"})) return DanceStyle::Kawaii;  // before "metal"
    if (has_any(g, {"bhangra", "punjabi", "desi", "bollywood"})) return DanceStyle::Bhangra;
    if (has_any(g, {"gabber", "gabba", "happy hardcore", "hardcore techno", "frenchcore", "speedcore", "hakken", "terrorcore"}))
        return DanceStyle::Hakken;  // before "techno" / "hardcore"
    if (has_any(g, {"rock and roll", "rock & roll", "rock'n'roll", "rock 'n' roll", "rock n roll", "rock'n roll", "rockabilly",
                    "swing", "jive", "boogie", "doo-wop", "doo wop", "lindy"}))
        return DanceStyle::RockNRoll;  // before "rock"
    if (has_any(g, {"schlager", "volksmusik", "volkstümlich", "oktoberfest", "après-ski", "apres-ski", "après ski", "ballermann",
                    "polka", "stimmung", "schunkel", "partyschlager"}))
        return DanceStyle::Schunkeln;
    // (euro-disco – Boney M., Dschinghis Khan – is 70s disco too; italo disco and nu-disco are 80s / club)
    if (has_any(g, {"disco"}) && !has_any(g, {"italo", "nu-disco", "nu disco"})) return DanceStyle::Disco;
    if (has_any(g, {"r&b", "rnb", "randb", "freestyle"})) return DanceStyle::Club;  // before "b" words below
    if (has_any(g, {"eurodance", "euro-dance", "euro dance", "euro house", "90s dance", "eurobeat"}))
        return DanceStyle::Eurodance;  // before "house" / "dance"
    if (has_any(g, {"techno", "rave", "trance", "house", "electronica", "reggae", "dancehall"}))
        return DanceStyle::Club;  // before "hardcore" / "electro"
    if (has_any(g, {"classical", "orchestral", "symphon", "baroque", "opera", "chamber music", "ballet"}))
        return DanceStyle::Classical;
    if (has_any(g, {"rock ballad", "power ballad", "soft rock", "classic rock", "album rock", "arena rock"}))
        return DanceStyle::Band;  // before "ballad" / "rock"
    if (has_any(g, {"ballad", "folk", "singer-songwriter", "ambient", "new age", "chanson française"}))
        return DanceStyle::Slow;  // before "rock"
    if (has_any(g, {"metal", "punk", "grunge", "hardcore"})) return DanceStyle::Headbang;
    if (has_any(g, {"rock"})) return DanceStyle::Band;
    if (has_any(g, {"hip hop", "hip-hop", "hiphop", "rap"})) return DanceStyle::Rap;
    if (has_any(g, {"hip", "break", "electro", "funk", "b-boy", "bboy"})) return DanceStyle::Breakdance;
    if (has_any(g, {"slow", "soul", "romantic"})) return DanceStyle::Slow;
    if (has_any(g, {"dance", "disco", "edm", "club"})) return DanceStyle::Club;
    if (has_any(g, {"pop", "chanson"})) return DanceStyle::Pop;
    return std::nullopt;
}
}  // namespace

DanceStyle classify_style(const SongStyle& f, const std::string& genre, bool* from_tag) {
    if (from_tag) *from_tag = true;
    if (auto st = style_from_genre(genre)) return *st;
    if (from_tag) *from_tag = false;
    // from the audio – tuned on ~70 songs (old-school to 2000s hip-hop, electro, eurodance, techno, pop, latin,
    // rock, punk, metal, ballads, classical). The tempo estimate often doubles hip-hop: above 150 bpm it is halved.
    const float bpm = f.bpm > 150 ? f.bpm * 0.5f : f.bpm;
    if (f.sub < 0.15f && f.offbeat > 1.2f && bpm >= 95 && bpm <= 130) return DanceStyle::Latin;  // no 808, offbeat percussion
    if (f.sub < 0.085f && f.high < 0.005f) return DanceStyle::Classical;                         // orchestra: no bass drum, no cymbals
    if (f.flat < 0.21f && f.jitter < 0.36f) return DanceStyle::Slow;                             // soft and steady: ballads, classical
    if (f.flat < 0.05f) return DanceStyle::Slow;                                                 // solo piano / strings
    if (f.flat >= 0.23f && f.jitter < 0.345f && f.sub < 0.32f) return DanceStyle::Headbang;       // distorted guitar wall
    if (bpm <= 116 && f.jitter >= 0.46f && f.sub >= 0.2f) return DanceStyle::Rap;              // choppy hip-hop beats
    if (bpm <= 116 && f.jitter >= 0.46f) return DanceStyle::Pop;                                // choppy, but no 808: pop
    if (bpm <= 130 && f.hat8 >= 1.0f && f.offbeat >= 1.15f && f.jitter >= 0.5f) return DanceStyle::Breakdance;  // electro
    if (bpm <= 128 && f.jitter < 0.5f) return DanceStyle::Pop;                                   // smoother dance-pop
    return DanceStyle::Club;
}

namespace {
// A genre looked up online is often generic ("pop", "dance") – it must not overrule a clear audio result
// (lambada percussion, a distorted guitar wall); a ballad stays slow whatever the genre. Genre tags in the file
// always win.
DanceStyle decide(const SongStyle& f, const std::string& genre, bool online, bool* from_tag) {
    const DanceStyle byGenre = classify_style(f, genre, from_tag);
    if (!online || !(from_tag && *from_tag)) return byGenre;
    bool dummy = false;
    const DanceStyle byAudio = classify_style(f, "", &dummy);
    // a ballad stays a ballad, whatever the artist usually plays ("Wind of Change", rap ballads) – a rock or metal
    // band plays it on stage, an orchestra stays an orchestra
    const bool generic = byGenre == DanceStyle::Club || byGenre == DanceStyle::Pop || byGenre == DanceStyle::Eurodance;
    if (byAudio == DanceStyle::Slow && (byGenre == DanceStyle::Band || byGenre == DanceStyle::Classical || byGenre == DanceStyle::Kawaii))
        return byGenre;
    if (byAudio == DanceStyle::Slow && byGenre == DanceStyle::Headbang) return DanceStyle::Band;
    if (byAudio == DanceStyle::Slow || (byAudio == DanceStyle::Classical && (generic || byGenre == DanceStyle::Slow)) ||
        (generic && (byAudio == DanceStyle::Latin || byAudio == DanceStyle::Headbang))) {
        if (from_tag) *from_tag = false;
        return byAudio;
    }
    return byGenre;
}

// the release year (online lookup) refines a vague result: dance / pop from the late 70s is disco, a rock song from
// the 50s is rock'n'roll, rock / pop from 1960–66 twist and go-go, "disco" from the mid 80s on is pop
DanceStyle era(DanceStyle st, int year) {
    if ((st == DanceStyle::Club || st == DanceStyle::Pop) && year >= 1974 && year <= 1981) return DanceStyle::Disco;
    if ((st == DanceStyle::Band || st == DanceStyle::RockNRoll) && year > 0 && year < 1960) return DanceStyle::RockNRoll;
    if ((st == DanceStyle::Band || st == DanceStyle::RockNRoll || st == DanceStyle::Pop || st == DanceStyle::Club) && year >= 1960 &&
        year <= 1966)
        return DanceStyle::Twist;  // twist and beat era
    if (st == DanceStyle::Disco && year >= 1983) return DanceStyle::Pop;  // 80s euro-disco (Modern Talking …)
    return st;
}
}  // namespace

std::optional<SongStyle> song_style(const std::string& path, bool online) {
    struct stat sb{};
    if (::stat(path.c_str(), &sb) != 0) return std::nullopt;
    std::string key = path + "|" + std::to_string((long long)sb.st_size) + "|" + std::to_string((long long)sb.st_mtime) + "|style2";
    uint32_t h = 2166136261u;
    for (unsigned char c : key) { h ^= c; h *= 16777619u; }
    char name[32];
    std::snprintf(name, sizeof name, "%08x.style", h);
    const std::string dir = cache_dir() + "/structure";
#ifdef _WIN32
    ::mkdir(dir.c_str());
#else
    ::mkdir(dir.c_str(), 0755);
#endif
    const std::string file = dir + "/" + name;
    // genre tag (cheap, always asked: a retagged file keeps its cache key only if size/time stay the same);
    // Ogg / Opus keep their tags on the stream, MP3 / MP4 on the container: ask for both
    std::string genre;
    run_capture({"ffprobe", "-v", "error", "-show_entries", "format_tags=genre:stream_tags=genre", "-of", "default=nw=1:nk=1", path}, genre);
    genre = trim(genre);
    // jumpstyle is only told by name: genre tag, or the title / file name (e.g. "Jumping All Over The World")
    std::string title;
    run_capture({"ffprobe", "-v", "error", "-show_entries", "format_tags=title:stream_tags=title", "-of", "default=nw=1:nk=1", path}, title);
    const std::string named = lower(title + " " + path.substr(path.find_last_of("/\\") + 1));
    if (has_any(named, {"jumpstyle", "jump style", "jumping all over"})) genre = "jumpstyle";
    else if (has_any(named, {"twist"}) && genre.empty()) genre = "twist";  // "Let's Twist Again", "Twist and Shout"
    // no genre tag: ask MusicBrainz (if allowed; cached) with the cleaned-up artist / title
    int year = 0;
    bool onlineGenre = false;
    if (genre.empty()) {
        auto [artist, t] = artist_title(path);
        // file names / video titles like "Kaoma - Lambada (Official Video)" carry the real artist themselves
        if (auto [a2, t2] = split_artist_title(t); !a2.empty() && lower(a2) != lower(artist)) { artist = a2; t = t2; }
        auto info = song_info(artist, clean_title(t, artist), online);
        if (!info) {  // the tags of downloads can be odd (uploader as artist, "California Jubilee in …"): the file name
            const std::string name = path.substr(path.find_last_of("/\\") + 1);
            auto [fa, ft] = split_artist_title(name.substr(0, name.find_last_of('.')));
            if (!fa.empty() && (lower(fa) != lower(artist) || lower(clean_title(ft, fa)) != lower(clean_title(t, artist))))
                info = song_info(fa, clean_title(ft, fa), online);
        }
        if (info) { genre = info->genre; year = info->year; onlineGenre = true; }
    }
    SongStyle s;
    if (std::FILE* in = std::fopen(file.c_str(), "r")) {
        const bool ok = std::fscanf(in, "%f %f %f %f %f %f %f", &s.bpm, &s.hat8, &s.offbeat, &s.sub, &s.high, &s.flat, &s.jitter) == 7;
        std::fclose(in);
        if (ok) {
            s.style = era(decide(s, genre, onlineGenre, &s.from_tag), year);
            s.year = year;
            return s;
        }
    }
    // decode mono 22 kHz from 20 s on (intros are often atypical), at most 3 minutes
    const int SR = 22050, N = 1024, hop = 220;
    int fd = -1;
    pid_t pid = spawn_reader({"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "fatal", "-ss", "20", "-t", "180", "-i", path, "-vn",
                              "-map", "0:a:0", "-f", "f32le", "-ac", "1", "-ar", std::to_string(SR), "pipe:1"},
                             fd, cache_dir() + "/ffmpeg.log");
    if (pid < 0) return std::nullopt;
    std::vector<float> x;
    std::vector<char> rd(1 << 16);
    size_t carry = 0;
    while (true) {
        ssize_t r = ::read(fd, rd.data() + carry, rd.size() - carry);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        const size_t bytes = carry + size_t(r), n = bytes / 4;
        const float* p = reinterpret_cast<const float*>(rd.data());
        x.insert(x.end(), p, p + n);
        carry = bytes - n * 4;
        if (carry) std::copy(rd.begin() + long(n * 4), rd.begin() + long(bytes), rd.begin());
    }
    ::close(fd);
    wait_process(pid);
    if (x.size() < size_t(SR) * 15) return std::nullopt;  // too short to tell
    // per-band spectral flux at ~100 fps: sub 30-100, low 100-250, mid 250-2000, high 5-11 kHz, all
    const int edges[5][2] = {{30, 100}, {100, 250}, {250, 2000}, {5000, 11000}, {30, 11000}};
    std::vector<std::vector<double>> flux(5);
    double prev[5] = {0, 0, 0, 0, 0}, energy[5] = {0, 0, 0, 0, 0};
    std::vector<double> win(N);
    for (int i = 0; i < N; ++i) win[size_t(i)] = 0.5 - 0.5 * std::cos(2 * M_PI * i / N);
    std::vector<cd> a(N);
    std::vector<double> hm;  // log energy 1–5 kHz per frame
    double flatSum = 0;
    for (size_t pos = 0; pos + N < x.size(); pos += hop) {
        for (int i = 0; i < N; ++i) a[size_t(i)] = x[pos + size_t(i)] * win[size_t(i)];
        fft(a);
        {  // spectral flatness (geometric / arithmetic mean) of 1–5 kHz
            const int q0 = 1000 * N / SR, q1 = 5000 * N / SR;
            double lg = 0, ar = 0;
            for (int k = q0; k <= q1; ++k) { const double pw = std::norm(a[size_t(k)]) + 1e-12; lg += std::log(pw); ar += pw; }
            const int m = q1 - q0 + 1;
            if (ar / m > 1e-9) { flatSum += std::exp(lg / m) / (ar / m); hm.push_back(std::log(ar)); }
        }
        for (int b = 0; b < 5; ++b) {
            const int k0 = std::max(1, edges[b][0] * N / SR), k1 = edges[b][1] * N / SR;
            double e = 0;
            for (int k = k0; k <= k1; ++k) e += std::norm(a[size_t(k)]);
            energy[b] += e;
            const double le = std::log1p(e * 100);
            flux[size_t(b)].push_back(std::max(0.0, le - prev[b]));
            prev[b] = le;
        }
    }
    const double fps = double(SR) / hop;
    auto centred = [](std::vector<double> v) {
        double m = 0;
        for (double q : v) m += q;
        m /= double(v.size());
        for (double& q : v) q -= m;
        return v;
    };
    auto ac = [](const std::vector<double>& v, double lag) {
        const int L = int(lag);
        const double fr = lag - L;
        double s = 0;
        for (size_t i = size_t(L) + 1; i < v.size(); ++i) s += v[i] * (v[i - size_t(L)] * (1 - fr) + v[i - size_t(L) - 1] * fr);
        return s / double(v.size());
    };
    const auto all = centred(flux[4]), low = centred(flux[1]), high = centred(flux[3]);
    double best = -1e18;
    for (double b = 70; b <= 180; b += 0.5) {
        const double lag = fps * 60 / b;
        double sc = ac(all, lag) + ac(low, lag) + 0.5 * ac(all, lag * 2) + 0.5 * ac(low, lag * 2);
        sc *= 1.0 - 0.15 * std::fabs(std::log2(b / 115.0));
        if (sc > best) { best = sc; s.bpm = float(b); }
    }
    const double per = fps * 60 / s.bpm;
    s.hat8 = float(ac(high, per / 2) / (std::fabs(ac(high, per)) + 1e-12));
    // offbeat vs onbeat percussion: phase histograms, aligned so that the kick peak is slot 0
    auto hist = [&](const std::vector<double>& f) {
        std::vector<double> hh(16, 0);
        for (size_t i = 0; i < f.size(); ++i) hh[size_t(int(std::fmod(double(i) / per, 1.0) * 16) % 16)] += f[i];
        return hh;
    };
    auto hk = hist(flux[0]), hl = hist(flux[1]), hh = hist(flux[3]);
    for (int i = 0; i < 16; ++i) hk[size_t(i)] += hl[size_t(i)];
    const int off = int(std::max_element(hk.begin(), hk.end()) - hk.begin());
    std::rotate(hh.begin(), hh.begin() + off, hh.end());
    s.offbeat = float((hh[7] + hh[8] + hh[9]) / (hh[0] + hh[1] + hh[15] + 1e-12));
    if (hm.size() > 100) {
        s.flat = float(flatSum / double(hm.size()));
        double dv = 0;  // change over ~20 ms (two hops)
        for (size_t i = 2; i < hm.size(); ++i) dv += std::fabs(hm[i] - hm[i - 2]);
        s.jitter = float(dv / double(hm.size()));
    }
    const double tot = energy[0] + energy[1] + energy[2] + energy[3] + 1e-12;
    s.sub = float(energy[0] / tot);
    s.high = float(energy[3] / tot);
    if (std::FILE* out = std::fopen((file + ".tmp").c_str(), "w")) {
        std::fprintf(out, "%.2f %.4f %.4f %.4f %.4f %.4f %.4f\n", double(s.bpm), double(s.hat8), double(s.offbeat), double(s.sub), double(s.high),
                     double(s.flat), double(s.jitter));
        std::fclose(out);
        std::rename((file + ".tmp").c_str(), file.c_str());
    }
    s.style = era(decide(s, genre, onlineGenre, &s.from_tag), year);
    s.year = year;
    return s;
}

}  // namespace visualtv::viz
