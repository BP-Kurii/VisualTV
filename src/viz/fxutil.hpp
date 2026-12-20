// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Small helpers shared by the effect implementations.
#include "viz/analyzer.hpp"
#include "viz/effects.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <random>
#include <vector>

namespace visualtv::viz::fx {

constexpr float kTau = 6.2831853f;

inline std::mt19937& rng() {
    static thread_local std::mt19937 r{std::random_device{}()};
    return r;
}
inline float frand(float a = 0, float b = 1) { return std::uniform_real_distribution<float>(a, b)(rng()); }

// Mirrored spectrum lookup: x in [0,1) -> band value (bass at both ends, treble in the middle).
inline float band_at(const Analysis& a, float x) {
    x = x - std::floor(x);
    float m = x < 0.5f ? x * 2 : (1 - x) * 2;
    float f = m * (Analysis::kBands - 1);
    int i = int(f);
    float k = f - i;
    return a.bands[i] * (1 - k) + a.bands[std::min(i + 1, Analysis::kBands - 1)] * k;
}

// Linear spectrum lookup: x in [0,1] -> band value (bass left, treble right).
inline float band_lin(const Analysis& a, float x) {
    float f = std::fmin(std::fmax(x, 0.f), 1.f) * (Analysis::kBands - 1);
    int i = int(f);
    float k = f - i;
    return a.bands[i] * (1 - k) + a.bands[std::min(i + 1, Analysis::kBands - 1)] * k;
}

// Procedural star field: brightness 0..1 of a star near (x, y) on a grid of `cell` pixels.
inline float hash2(int x, int y) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float(h ^ (h >> 16)) / 4294967295.f;
}
inline float star_field(float x, float y, float cell, float density = 0.06f) {
    int cx = int(std::floor(x / cell)), cy = int(std::floor(y / cell));
    float hsh = hash2(cx, cy);
    if (hsh > density) return 0.f;
    float px = (cx + 0.2f + 0.6f * hash2(cx + 7, cy)) * cell, py = (cy + 0.2f + 0.6f * hash2(cx, cy + 7)) * cell;
    float d2 = (x - px) * (x - px) + (y - py) * (y - py);
    float r = cell * (0.05f + 0.12f * hash2(cx + 3, cy + 3));
    return std::exp(-d2 / (r * r)) * (0.4f + 0.6f * hsh / density);
}

// Bilinear upscale of a (half-resolution) canvas into the output canvas.
inline void upscale2(const Canvas& small, Canvas& out) {
    const float sx = float(small.w) / out.w, sy = float(small.h) / out.h;
    parallel_rows(out.h, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            Pixel* o = &out.px[size_t(y) * out.w];
            float fy = (y + 0.5f) * sy - 0.5f;
            for (int x = 0; x < out.w; ++x) o[x] = small.sample((x + 0.5f) * sx - 0.5f, fy);
        }
    });
}

// True in the frame in which a detected drop hits.
inline bool drop_now(const Analysis& a, double t, double dt) {
    bool d = false;
    for (int i = 0; i < a.drops_n; ++i) d |= a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - dt < a.drop_impact[i];
    return d;
}

// Small 3D vector for the scene effects.
struct V3 {
    float x = 0, y = 0, z = 0;
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(float f) const { return {x * f, y * f, z * f}; }
    float dot(const V3& o) const { return x * o.x + y * o.y + z * o.z; }
    V3 cross(const V3& o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    float len() const { return std::sqrt(x * x + y * y + z * z); }
    V3 norm() const { float l = len() + 1e-9f; return {x / l, y / l, z / l}; }
};

// Plans objects for coming beats: calls fn(T, strength, len, tone, key) once per new beat, where T is the
// moment the object must "hit". With enough look-ahead T is the real beat; with little (live sources) the
// beat is pushed whole beat periods into the future (a prediction), so objects still have `want` seconds
// to approach. `key` (the real beat time) finds the beat again later, e.g. for its growing length.
struct BeatPlanner {
    float period = 0.5f;  // seconds per beat (median gap of the coming beats, else of the recent ones)
    double last_beat = -1;
    std::vector<double> handled;

    float bpm() const { return 60.f / period; }
    void tempo(const Analysis& a, double t) {
        if (a.upcoming_n >= 4) {
            float d[Analysis::kUpcoming];
            int n = 0;
            for (int i = 1; i < a.upcoming_n; ++i) d[n++] = float(a.upcoming_t[i] - a.upcoming_t[i - 1]);
            std::nth_element(d, d + n / 2, d + n);
            float p = std::clamp(d[n / 2], 0.22f, 1.2f);
            period += (p - period) * 0.1f;
        } else if (a.beat) {
            if (last_beat > 0) {
                float g = float(t - last_beat);
                if (g > 0.22f && g < 1.2f) period += (g - period) * 0.25f;
            }
            last_beat = t;
        }
    }
    // the coming beat's length/tone by key (0 if it's not in the look-ahead any more)
    static int find(const Analysis& a, double key) {
        for (int i = 0; i < a.upcoming_n; ++i)
            if (std::fabs(a.upcoming_t[i] - key) < 0.02) return i;
        return -1;
    }
    template <class F>
    void plan(const Analysis& a, double t, double want, F&& fn) {
        tempo(a, t);
        handled.erase(std::remove_if(handled.begin(), handled.end(), [&](double h) { return h < t - 1.0; }), handled.end());
        const bool predict = a.lookahead_s < want * 0.8;
        for (int i = 0; i < a.upcoming_n; ++i) {
            double T = a.upcoming_t[i];
            if (T <= t + 0.05) continue;
            bool known = false;
            for (double h : handled) known |= std::fabs(h - T) < 0.06;
            if (known) continue;
            handled.push_back(T);
            double hit = T;
            if (predict) hit += std::ceil((want - (T - t)) / period - 0.3) * period;
            fn(std::max(hit, T), a.upcoming_s[i], a.upcoming_len[i], a.upcoming_tone[i], T);
        }
        if (!a.lookahead && a.beat) {  // no look-ahead at all: predict from the beat that just happened
            double hit = t + std::max(1.0, std::ceil(want / period)) * period;
            fn(hit, a.beat_strength, 0.f, std::clamp(a.treble / (a.bass + a.treble + 1e-3f), 0.f, 1.f), t);
        }
    }
};

// Moves from one "pose" to the next so that each pose is reached exactly on a coming beat (look-ahead,
// else predicted from the tempo). `every` beats per move; progress() eases in and out, `snap` > 0 waits
// first and then moves quickly (0.6 = the move happens in the last 40 % of the interval).
struct BeatMotion {
    int pose = 0;
    double from = 0, to = 0.5;
    float snap = 0;
    void update(const Analysis& a, double t, float period, int every = 1) {
        if (t < to) return;
        ++pose;
        from = t;
        int seen = 0;
        double next = -1;
        for (int i = 0; i < a.upcoming_n; ++i)
            if (a.upcoming_t[i] > t + 0.15 && ++seen == every) { next = a.upcoming_t[i]; break; }
        to = next > 0 ? next : t + double(period) * every;
    }
    float progress(double t) const {
        float u = float((t - from) / std::max(1e-3, to - from));
        u = std::clamp((u - snap) / (1.f - snap), 0.f, 1.f);
        return u * u * (3 - 2 * u);
    }
};

// A light cone in haze as seen along a ray (o, d normalised, up to distance tmax). The cone starts at `pos`,
// points along `dir` (normalised), is `len` long and widens from radius r0 by `spread` per unit length.
// Returns the glow 0..1 at the ray's closest approach to the beam axis (0 if it passes outside);
// `along` = distance of that point from the source, `at` = the point on the axis (e.g. for a fog texture).
inline float beam_glow(const V3& o, const V3& d, float tmax, const V3& pos, const V3& dir, float len, float r0, float spread,
                       float& along, float& rad, V3& at) {
    V3 w0 = o - pos;
    float b = d.dot(dir), dd = d.dot(w0), e = dir.dot(w0);
    float den = 1.f - b * b;
    if (den < 1e-5f) return 0.f;
    float sr = std::clamp((b * e - dd) / den, 0.f, tmax);
    along = std::clamp((e - b * dd) / den, 0.f, len);
    at = pos + dir * along;
    float dist = ((o + d * sr) - at).len();
    rad = r0 + along * spread;
    float q = dist / rad;
    return q > 1.6f ? 0.f : std::exp(-q * q * 2.2f);
}

// Factories of the effects living in effects_extra.cpp
std::unique_ptr<Effect> make_stage();
std::unique_ptr<Effect> make_tube();
std::unique_ptr<Effect> make_storm();
std::unique_ptr<Effect> make_bars();
std::unique_ptr<Effect> make_galaxy();
// … and in effects_more.cpp
std::unique_ptr<Effect> make_fire();
std::unique_ptr<Effect> make_blackhole();
std::unique_ptr<Effect> make_synthwave();
// … and in effects_scenes.cpp
std::unique_ptr<Effect> make_nebula();
std::unique_ptr<Effect> make_planet();
std::unique_ptr<Effect> make_aurora();
std::unique_ptr<Effect> make_lasers();
std::unique_ptr<Effect> make_ocean();
std::unique_ptr<Effect> make_kaleido();
// … and in effects_cosmos.cpp
std::unique_ptr<Effect> make_solarsystem();
// … in effects_games.cpp
std::unique_ptr<Effect> make_orbs();
std::unique_ptr<Effect> make_shooter();
// … and in effects_club.cpp
std::unique_ptr<Effect> make_disco();
std::unique_ptr<Effect> make_coderain();
std::unique_ptr<Effect> make_reef();
std::unique_ptr<Effect> make_fireflies();
std::unique_ptr<Effect> make_volcano();
std::unique_ptr<Effect> make_desert();
std::unique_ptr<Effect> make_liquidmetal();
std::unique_ptr<Effect> make_fractal();
std::unique_ptr<Effect> make_cubewall();
std::unique_ptr<Effect> make_djbooth();
std::unique_ptr<Effect> make_dancefloor();
std::unique_ptr<Effect> make_oneline();
std::unique_ptr<Effect> make_firebeasts();
std::unique_ptr<Effect> make_neoncity();
std::unique_ptr<Effect> make_pulsar();
std::unique_ptr<Effect> make_rhythmrun();

}  // namespace visualtv::viz::fx
