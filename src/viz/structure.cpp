// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "viz/structure.hpp"
#include "util.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

namespace visualtv::viz {

namespace {

float to_db(float x) { return 10.f * std::log10(std::max(x, 1e-12f)); }

// centred moving average over `w` values (in the linear domain if `lin`, for dB series of energies)
std::vector<float> smooth(const std::vector<float>& v, int w, bool lin) {
    const size_t n = v.size();
    std::vector<double> pre(n + 1, 0.0);
    for (size_t i = 0; i < n; ++i) pre[i + 1] = pre[i] + (lin ? std::pow(10.0, v[i] / 10.0) : double(v[i]));
    std::vector<float> out(n);
    const int h = std::max(0, w / 2);
    for (size_t i = 0; i < n; ++i) {
        size_t a = i >= size_t(h) ? i - size_t(h) : 0, b = std::min(n, i + size_t(h) + 1);
        double m = (pre[b] - pre[a]) / double(b - a);
        out[i] = lin ? to_db(float(m)) : float(m);
    }
    return out;
}

float pct(std::vector<float> v, float p) {
    if (v.empty()) return 0;
    size_t k = std::min(v.size() - 1, size_t(p * float(v.size() - 1)));
    std::nth_element(v.begin(), v.begin() + long(k), v.end());
    return v[k];
}

}  // namespace

void StructFeatures::push(float bass_raw, float rms_raw, float hi_raw) {
    bass.push_back(to_db(bass_raw));
    loud.push_back(to_db(rms_raw * rms_raw));
    high.push_back(to_db(hi_raw));
}

// ------------------------------------------------------------ segmentation ---

SongMap segment(const StructFeatures& f, double t0, bool complete) {
    SongMap m;
    m.t0 = t0;
    m.step = f.step;
    const size_t n = f.size();
    if (n < 40) {
        m.energy.assign(n, 1.f);
        return m;
    }
    const double st = f.step;
    auto at = [&](size_t i) { return std::max(t0, t0 + st * double(i) - f.delay); };
    auto idx = [&](double t) { return size_t(std::clamp((t - t0) / st, 0.0, double(n - 1))); };
    const std::vector<float> B = smooth(f.bass, int(0.3 / st), true);   // low end, ~0.3 s
    const std::vector<float> L = smooth(f.loud, int(1.0 / st), true);   // loudness, ~1 s
    const std::vector<float> Hs = smooth(f.high, int(2.0 / st), true);  // highs, ~2 s (for build-ups)
    // the song's groove level: most of the time with a beat, the low end sits around here
    // (also from the loudest moments: live, the history may so far be mostly a calm intro)
    const float G = std::max(pct(B, 0.8f), pct(B, 0.98f) - 6.f);
    // bass on/off with hysteresis
    std::vector<char> on(n);
    bool state = B[0] > G - 10.f;
    for (size_t i = 0; i < n; ++i) {
        if (state && B[i] < G - 12.f) state = false;
        else if (!state && B[i] > G - 8.f) state = true;
        on[i] = state;
    }
    // stretches without bass; ignore gaps < 0.6 s (between kicks), merge stretches split by a short hit
    struct Run { size_t a, b; };  // [a, b)
    std::vector<Run> off;
    for (size_t i = 0; i < n;) {
        if (on[i]) { ++i; continue; }
        size_t j = i;
        while (j < n && !on[j]) ++j;
        if (double(j - i) * st >= 0.6) off.push_back({i, j});
        i = j;
    }
    std::vector<Run> merged;
    for (const auto& r : off) {
        // a single short hit inside / at the edge of a calm part (a pick-up before the drop, a hit after the last
        // pause) keeps it one calm part – the hit becomes an accent
        if (!merged.empty() && double(r.a - merged.back().b) * st < 1.2 &&
            (double(r.b - r.a) * st >= 2.0 || double(merged.back().b - merged.back().a) * st >= 2.0))
            merged.back().b = r.b;
        else
            merged.push_back(r);
    }
    // live: bass that came back only in the last moment of the known audio may be a single hit – the calm
    // part counts as still open until the bass has held for a while
    if (!complete && !merged.empty() && merged.back().b < n && double(n - merged.back().b) * st < 1.2) merged.back().b = n;
    for (const auto& r : merged) {
        const double len = double(r.b - r.a) * st;
        const bool atStart = r.a == 0, atEnd = r.b >= n;
        SongMap::Drop d;
        d.brk = at(r.a);
        d.impact = atEnd ? -1 : at(r.b);
        if (atEnd && complete) {  // outro: calm until the end, no drop
            if (len >= 4) m.calm.push_back({d.brk, at(n)});
            continue;
        }
        d.kind = len < 4 ? 0 : len < 16 ? 1 : 2;
        if (atStart && complete && len >= 4) d.kind = 2;  // the intro ends with the first drop
        // impact on the kick: steepest rise of the (unsmoothed) low end around the crossing
        if (d.impact >= 0) {
            size_t c = r.b, best = c;
            float rise = -1e9f;
            for (size_t i = c >= 8 ? c - 8 : 1; i < std::min(n, c + 3); ++i) {
                float dv = f.bass[i] - f.bass[i - 1];
                if (dv > rise) { rise = dv; best = i; }
            }
            d.impact = at(best);
        }
        if (d.kind >= 1) {
            m.calm.push_back({d.brk, d.impact});
            // build-up: the last part of the stretch in which the highs stay clearly above the calm level
            const size_t a = r.a, b = std::min(r.b, n);
            std::vector<float> early(Hs.begin() + long(a), Hs.begin() + long(a + std::max<size_t>(1, (b - a) * 6 / 10)));
            const float base = pct(early, 0.4f);
            size_t s = b, gap = 0;
            for (size_t i = b; i-- > a;) {
                if (Hs[i] > base + 5.5f) { s = i; gap = 0; }
                else if (double(++gap) * st > 1.5) break;
                if (double(b - i) * st > 30) break;
            }
            const double buildLen = double(b - s) * st;
            if (d.impact >= 0) {
                if (buildLen >= 3) {
                    d.build = at(s);
                    if (d.kind == 1) d.kind = 2;  // a break with a real build-up is a big drop
                } else {
                    d.build = d.impact - std::min(4.0, len * 0.5);
                }
            } else if (buildLen >= 3 && s + 2 < b) {
                d.build = at(s);  // live: building up, the drop is still to come
            }
            // accents: single bass hits clearly above the calm level (not at the edges)
            std::vector<float> calmB(f.bass.begin() + long(a), f.bass.begin() + long(b));
            const float med = pct(calmB, 0.5f);
            double lastAcc = -1e9;
            for (size_t i = a + 1; i + 1 < b; ++i) {
                const double ti = at(i);
                if (ti < d.brk + 0.5 || (d.impact >= 0 && ti > d.impact - 0.5)) continue;
                const float v = f.bass[i];
                if (v > med + 9.f && v >= f.bass[i - 1] && v >= f.bass[i + 1] && ti - lastAcc > 1.0) {
                    m.accents.push_back({ti, std::clamp((v - med - 9.f) / 9.f + 0.5f, 0.5f, 1.f)});
                    lastAcc = ti;
                }
            }
        }
        d.strength = d.kind == 2 ? 1.f : d.kind == 1 ? 0.7f : 0.35f;
        m.drops.push_back(d);
    }
    // energy: how much bass + how loud, relative to this song
    const float l10 = pct(L, 0.1f), l90 = pct(L, 0.9f);
    std::vector<float> e(n);
    for (size_t i = 0; i < n; ++i) {
        float bp = std::clamp((B[i] - (G - 20.f)) / 20.f, 0.f, 1.f);
        float ln = std::clamp((L[i] - l10) / std::max(1.f, l90 - l10), 0.f, 1.f);
        e[i] = 0.6f * bp + 0.4f * ln;
    }
    m.energy = smooth(e, int(1.5 / st), false);
    (void)idx;
    return m;
}

// ----------------------------------------------------------- whole files ---

std::optional<StructFeatures> song_features(const std::string& path) {
    struct stat sb{};
    if (::stat(path.c_str(), &sb) != 0) return std::nullopt;
    // cache key: path + size + modification time (+ format version)
    std::string key = path + "|" + std::to_string((long long)sb.st_size) + "|" + std::to_string((long long)sb.st_mtime) + "|v1";
    uint32_t h = 2166136261u;
    for (unsigned char c : key) { h ^= c; h *= 16777619u; }
    char name[32];
    std::snprintf(name, sizeof name, "%08x.struct", h);
    const std::string dir = cache_dir() + "/structure";
#ifdef _WIN32
    ::mkdir(dir.c_str());
#else
    ::mkdir(dir.c_str(), 0755);
#endif
    const std::string file = dir + "/" + name;
    const int rate = 22050;  // decoded at a low rate (only the shape of the song matters here)
    StructFeatures f;
    f.delay = 0.5 * Analyzer::kWindow / rate;
    if (std::FILE* in = std::fopen(file.c_str(), "rb")) {
        uint32_t cnt = 0;
        bool ok = std::fread(&cnt, 4, 1, in) == 1 && cnt < 10000000;
        if (ok) {
            f.bass.resize(cnt); f.loud.resize(cnt); f.high.resize(cnt);
            ok = std::fread(f.bass.data(), 4, cnt, in) == cnt && std::fread(f.loud.data(), 4, cnt, in) == cnt &&
                 std::fread(f.high.data(), 4, cnt, in) == cnt;
        }
        std::fclose(in);
        if (ok && cnt > 0) return f;
        f.bass.clear(); f.loud.clear(); f.high.clear();
    }
    int fd = -1;
    pid_t pid = spawn_reader({"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "fatal", "-i", path, "-vn", "-map", "0:a:0",
                              "-f", "f32le", "-ac", "2", "-ar", std::to_string(rate), "pipe:1"},
                             fd, cache_dir() + "/ffmpeg.log");
    if (pid < 0) return std::nullopt;
    Analyzer an(rate);
    PcmWindow win;
    Analysis a;
    const size_t hop = size_t(rate * f.step);
    std::vector<float> buf;
    std::vector<char> rd(1 << 16);
    size_t carry = 0;
    double t = 0;
    while (true) {
        ssize_t r = ::read(fd, rd.data() + carry, rd.size() - carry);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        size_t bytes = carry + size_t(r), frames = bytes / 8;
        const float* p = reinterpret_cast<const float*>(rd.data());
        buf.insert(buf.end(), p, p + frames * 2);
        carry = bytes - frames * 8;
        if (carry) std::copy(rd.begin() + long(frames * 8), rd.begin() + long(bytes), rd.begin());
        size_t used = 0;
        while (buf.size() - used >= hop * 2) {
            win.push(buf.data() + used, hop);
            used += hop * 2;
            an.process(win.window(), f.step, t, a);
            f.push(a.bass_raw, a.rms_raw, a.hi_raw);
            t += f.step;
        }
        buf.erase(buf.begin(), buf.begin() + long(used));
    }
    ::close(fd);
    wait_process(pid);
    if (f.size() < 40) return std::nullopt;
    if (std::FILE* out = std::fopen((file + ".tmp").c_str(), "wb")) {
        uint32_t cnt = uint32_t(f.size());
        std::fwrite(&cnt, 4, 1, out);
        std::fwrite(f.bass.data(), 4, cnt, out);
        std::fwrite(f.loud.data(), 4, cnt, out);
        std::fwrite(f.high.data(), 4, cnt, out);
        std::fclose(out);
        std::rename((file + ".tmp").c_str(), file.c_str());
    }
    return f;
}

// ------------------------------------------------------------ to Analysis ---

void apply_structure(const SongMap& m, double t, double shift, double dt, double known_until, Analysis& a) {
    const double lt = t - shift;  // song-local time
    if (!m.energy.empty()) {
        size_t i = size_t(std::clamp((lt - m.t0) / m.step, 0.0, double(m.energy.size() - 1)));
        a.energy = m.energy[i];
    }
    a.section = 0;
    a.tension = 0;
    a.next_drop = -1;
    for (const auto& c : m.calm)
        if (lt >= c.first && (c.second < 0 || lt < c.second)) a.section = 1;
    a.drops_n = 0;
    a.pause_break = a.pause_impact = -1;
    const double known = known_until - shift;
    for (const auto& d : m.drops) {
        if (d.impact >= 0 && d.impact < lt - 4) continue;
        if (d.brk > known) break;
        if (d.kind == 0) {  // short pause in the groove: only when it is (almost) now
            if (lt >= d.brk - 0.1 && lt <= d.impact + 1.0) { a.pause_break = d.brk + shift; a.pause_impact = d.impact + shift; }
            continue;
        }
        // tension: from the start of the build-up to the impact
        if (d.impact > lt && d.build >= 0 && lt >= d.build) {
            float k = float((lt - d.build) / std::max(0.5, d.impact - d.build));
            a.tension = std::max(a.tension, std::pow(std::clamp(k, 0.f, 1.f), 1.4f));
            a.section = 2;
            a.next_drop = d.impact + shift;
        } else if (d.impact < 0 && d.build >= 0 && lt >= d.build) {  // live: building up, drop not in sight yet
            a.tension = std::max(a.tension, std::min(0.5f, float(lt - d.build) / 16.f));
            a.section = 2;
        } else if (d.impact > lt && d.kind == 1 && lt >= d.brk) {
            a.section = 3;
            a.next_drop = d.impact + shift;
        }
        // the engine's drop staging: starts with the build-up (or a few seconds before the impact), never
        // for a whole long calm part
        if (d.impact >= 0 && a.drops_n < Analysis::kDrops) {
            const double stage = d.kind == 2 ? std::max(d.brk, d.impact - 3) : std::max(d.brk, d.impact - 6);  // the build-up before: tension
            a.drop_break[a.drops_n] = stage + shift;
            a.drop_impact[a.drops_n] = d.impact + shift;
            a.drop_strength[a.drops_n] = d.strength;
            a.drop_kind[a.drops_n] = d.kind;
            ++a.drops_n;
        }
    }
    a.accent = false;
    a.accent_strength = 0;
    for (const auto& ac : m.accents)
        if (ac.first > lt - dt && ac.first <= lt) { a.accent = true; a.accent_strength = ac.second; }
}

// ------------------------------------------------------------------ live ---

void LiveStructure::feed(double t, float bass_raw, float rms_raw, float hi_raw) {
    if (t0_ < 0) { t0_ = t; hop_start_ = t; f_.delay = 0.5 * Analyzer::kWindow / 44100.0; }
    acc_[0] += bass_raw; acc_[1] += rms_raw * rms_raw; acc_[2] += hi_raw;
    ++acc_n_;
    while (t - hop_start_ >= f_.step) {  // one value per hop (the analysis runs per video frame)
        float k = 1.f / float(std::max(1, acc_n_));
        f_.push(acc_[0] * k, std::sqrt(acc_[1] * k), acc_[2] * k);
        acc_[0] = acc_[1] = acc_[2] = 0;
        acc_n_ = 0;
        hop_start_ += f_.step;
    }
    // keep ~4 minutes
    const size_t keep = size_t(240.0 / f_.step);
    if (f_.size() > keep + 400) {
        const size_t drop = f_.size() - keep;
        f_.bass.erase(f_.bass.begin(), f_.bass.begin() + long(drop));
        f_.loud.erase(f_.loud.begin(), f_.loud.begin() + long(drop));
        f_.high.erase(f_.high.begin(), f_.high.begin() + long(drop));
        t0_ += double(drop) * f_.step;
    }
    last_t_ = t;
}

void LiveStructure::fill(double t, double dt, Analysis& a) {
    if (t0_ < 0) return;
    if (segmented_at_ < 0 || t - segmented_at_ >= 0.25) {
        map_ = segment(f_, t0_, false);
        segmented_at_ = t;
    }
    apply_structure(map_, t, 0, dt, last_t_, a);
    // the first seconds: nothing known about the song yet – react normally
    if (last_t_ - t0_ < 20) { a.energy = std::max(a.energy, 0.8f); a.section = 0; }
}

}  // namespace visualtv::viz
