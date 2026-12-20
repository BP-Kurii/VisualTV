// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Club visualizations:
//   Disco      – a ray-traced room in the dark: mirror ball with light specks, moving-head spotlights whose beams
//                show in the haze, LED dance floor, light organ, chaser lights, lasers and strobes; the camera
//                pans about ±20°.
//   Code-Regen – falling glyph streams in four depth layers (real 3D on 3D TVs); heads flash on the beat, rings
//                sweep through the code, the spectrum rises from the bottom and the code forms rotating 3D figures.
#include "viz/fxutil.hpp"
#include "viz/text.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace visualtv::viz::fx {

namespace {

inline float fract(float x) { return x - std::floor(x); }
inline Rgb bright_of(const Palette& pal, float h, float level = 235.f) {  // palette hue at full brightness
    Rgb c = pal(h);
    float m = std::max(c.r, std::max(c.g, c.b));
    return m > 1 ? c * (level / m) : Rgb{level, level, level};
}

// ======================================================================= Disco ===

class Disco : public Effect {
    static constexpr float kX = 7.f, kY = 4.5f, kZ0 = -8.f, kZ1 = 9.f;  // room
    static constexpr int kSpots = 6, kTiles = 8;
    struct Box { V3 lo, hi; int id; };
    struct Spot { V3 pos, dir; float pan, tilt, tpan, ttilt, inten, len; Rgb col; };
    struct Laser { V3 pos; float base, spread, rot; Rgb col; };

    int w_ = 0, h_ = 0;
    float u_ = 1, Fo_ = 600;
    NoiseTex fog_;
    BeatPlanner tempo_;
    Box boxes_[3];
    Spot spots_[kSpots];
    Laser lasers_[2];
    float tile_[kTiles * kTiles] = {}, tileHue_[kTiles * kTiles] = {};
    Rgb tileCol_[kTiles * kTiles];
    Rgb tileAvg_{};
    int pattern_ = 0, floorPat_ = 0, beats_ = 0;
    float phase_ = 0, chase_ = 0, ballAng_ = 0, ballLight_ = 0.5f, strobe_ = 0, laserOn_ = 0, colShift_ = 0;
    double strobeSeq_ = -1;
    int strobeLeft_ = 0;
    // camera
    V3 C_{0, 1.65f, -6.2f}, R_{1, 0, 0}, U_{0, 1, 0}, F_{0, 0, 1};
    static constexpr V3 kBall{0, 3.75f, 1.2f};
    static constexpr float kBallR = 0.42f;

    static bool slab(const V3& o, const V3& d, const Box& b, float& tn, V3& n) {
        float t0 = 0, t1 = 1e9f;
        int ax = -1;
        float sgn = 0;
        const float lo[3] = {b.lo.x, b.lo.y, b.lo.z}, hi[3] = {b.hi.x, b.hi.y, b.hi.z}, oo[3] = {o.x, o.y, o.z}, dd[3] = {d.x, d.y, d.z};
        for (int i = 0; i < 3; ++i) {
            if (std::fabs(dd[i]) < 1e-7f) {
                if (oo[i] < lo[i] || oo[i] > hi[i]) return false;
                continue;
            }
            float inv = 1.f / dd[i], a = (lo[i] - oo[i]) * inv, c = (hi[i] - oo[i]) * inv;
            float s = -1;
            if (a > c) { std::swap(a, c); s = 1; }
            if (a > t0) { t0 = a; ax = i; sgn = s; }
            t1 = std::min(t1, c);
            if (t0 > t1) return false;
        }
        if (ax < 0) return false;
        tn = t0;
        n = {ax == 0 ? sgn : 0, ax == 1 ? sgn : 0, ax == 2 ? sgn : 0};
        return true;
    }
    // where a ray from inside the room hits its walls
    static float roomHit(const V3& o, const V3& d, V3& n) {
        float tx = d.x > 0 ? (kX - o.x) / d.x : d.x < 0 ? (-kX - o.x) / d.x : 1e9f;
        float ty = d.y > 0 ? (kY - o.y) / d.y : d.y < 0 ? (0 - o.y) / d.y : 1e9f;
        float tz = d.z > 0 ? (kZ1 - o.z) / d.z : d.z < 0 ? (kZ0 - o.z) / d.z : 1e9f;
        if (tx < ty && tx < tz) { n = {d.x > 0 ? -1.f : 1.f, 0, 0}; return tx; }
        if (ty < tz) { n = {0, d.y > 0 ? -1.f : 1.f, 0}; return ty; }
        n = {0, 0, d.z > 0 ? -1.f : 1.f};
        return tz;
    }
    bool project(const V3& p, const V3& eye, float shift, float& sx, float& sy, float& z) const {
        V3 q = p - eye;
        z = q.dot(F_);
        if (z < 0.1f) return false;
        sx = w_ * 0.5f + q.dot(R_) / z * Fo_ + shift;
        sy = h_ * 0.5f - q.dot(U_) / z * Fo_;
        return true;
    }
    // 2D glow line between two 3D points, clipped at the near plane
    void line3(Canvas& c, V3 a, V3 b, const V3& eye, float shift, float rad, const Rgb& col) const {
        float za = (a - eye).dot(F_), zb = (b - eye).dot(F_);
        const float zn = 0.2f;
        if (za < zn && zb < zn) return;
        if (za < zn) a = a + (b - a) * ((zn - za) / (zb - za));
        if (zb < zn) b = b + (a - b) * ((zn - zb) / (za - zb));
        float x0, y0, z0, x1, y1, z1;
        if (!project(a, eye, shift, x0, y0, z0) || !project(b, eye, shift, x1, y1, z1)) return;
        c.line(x0, y0, x1, y1, rad, col);
    }

    void update(const Analysis& a, const Palette& pal, double t, float fdt) {
        tempo_.tempo(a, t);
        const float period = tempo_.period;
        bool drop = false;
        for (int i = 0; i < a.drops_n; ++i) drop |= a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - fdt < a.drop_impact[i];
        if (a.beat) {
            ++beats_;
            if (beats_ % 16 == 0) pattern_ = (pattern_ + 1 + int(frand(0, 2.99f))) % 4;
            if (beats_ % 32 == 0) floorPat_ = (floorPat_ + 1) % 4;
            if (beats_ % 8 == 0) colShift_ += 0.17f;
        }
        if (drop) { pattern_ = 1; strobeLeft_ = 7; strobeSeq_ = t; colShift_ += 0.37f; laserOn_ = 1.f; }
        phase_ += fdt * kTau / (period * 4.f);
        chase_ += fdt / period * 6.f;
        ballAng_ += fdt * (0.35f + 0.25f * a.mid);
        ballLight_ += ((0.45f + 0.55f * a.mid + 0.4f * a.beat_env) - ballLight_) * std::min(1.f, fdt * 6.f);
        // --- strobes: sequence at drops, now and then on very strong beats (kept moderate)
        if (a.beat && a.beat_strength > 0.85f && frand() < 0.12f && strobeLeft_ == 0) { strobeLeft_ = 1; strobeSeq_ = t; }
        strobe_ *= std::pow(0.0005f, fdt);
        if (strobeLeft_ > 0 && t >= strobeSeq_) { strobe_ = 0.75f; --strobeLeft_; strobeSeq_ = t + 0.09; }
        // --- lasers: on with energy, sweep up/down
        laserOn_ += ((a.level > 0.55f && a.treble > 0.35f ? 1.f : 0.f) - laserOn_) * std::min(1.f, fdt * 1.5f);
        for (int i = 0; i < 2; ++i) {
            lasers_[i].rot = 0.18f + 0.22f * std::sin(phase_ * 0.5f + i * 1.7f);
            lasers_[i].spread = 0.35f + 0.25f * std::sin(phase_ * 0.25f + i);
            lasers_[i].col = bright_of(pal, 0.33f + colShift_ + i * 0.5f, 255.f);
        }
        // --- moving heads
        for (int i = 0; i < kSpots; ++i) {
            Spot& s = spots_[i];
            float fi = float(i) - (kSpots - 1) * 0.5f;
            switch (pattern_) {
            case 0: s.tpan = 0.8f * std::sin(phase_ + i * 0.6f); s.ttilt = 0.5f + 0.25f * std::sin(phase_ * 0.7f + i); break;
            case 1: s.tpan = 3.14159f + fi * 0.22f * std::sin(phase_); s.ttilt = 0.75f + 0.12f * std::sin(phase_ * 2.f + i); break;
            case 2: s.tpan = (i % 2 ? 0.7f : -0.7f) * std::sin(phase_); s.ttilt = 0.45f + 0.1f * std::cos(phase_); break;
            default:
                if (a.beat) { s.tpan = frand(-1.2f, 1.2f) + (frand() < 0.25f ? 3.14159f : 0.f); s.ttilt = frand(0.15f, 0.8f); }
            }
            float k = std::min(1.f, fdt * (pattern_ == 3 ? 9.f : 4.f));
            s.pan += (s.tpan - s.pan) * k;
            s.tilt += (s.ttilt - s.tilt) * k;
            s.dir = V3{std::sin(s.tilt) * std::sin(s.pan), -std::cos(s.tilt), std::sin(s.tilt) * std::cos(s.pan)}.norm();
            V3 n;
            s.len = roomHit(s.pos, s.dir, n);
            float band = band_lin(a, 0.05f + 0.6f * float(i) / kSpots);
            float target = pattern_ == 3 ? ((beats_ + i) % 3 == 0 ? 1.f : 0.15f) : 0.35f + 0.45f * band + 0.4f * a.beat_env;
            s.inten += (target - s.inten) * std::min(1.f, fdt * 12.f);
            s.col = bright_of(pal, colShift_ + float(i % 3) * 0.33f, 255.f);
        }
        // --- LED dance floor
        Rgb sum{};
        for (int j = 0; j < kTiles; ++j)
            for (int i = 0; i < kTiles; ++i) {
                int k = j * kTiles + i;
                float target = 0;
                float di = i - 3.5f, dj = j - 3.5f, dist = std::sqrt(di * di + dj * dj) / 5.f;
                switch (floorPat_) {
                case 0: target = ((i + j + beats_) % 2) ? 0.9f : 0.08f; tileHue_[k] = colShift_ + ((i + j) % 2) * 0.5f; break;
                case 1: target = band_lin(a, dist) * 1.1f; tileHue_[k] = colShift_ + dist * 0.6f; break;
                case 2:
                    if (a.beat && frand() < 0.25f) { tile_[k] = 1.f; tileHue_[k] = colShift_ + frand(0, 1); }
                    target = tile_[k] * std::pow(0.03f, fdt);
                    break;
                default: target = (float(j) / kTiles < band_lin(a, float(i) / (kTiles - 1)) * 1.1f) ? 1.f : 0.05f;
                    tileHue_[k] = colShift_ + float(j) / kTiles * 0.4f;
                }
                tile_[k] += (target - tile_[k]) * std::min(1.f, fdt * (floorPat_ == 2 ? 60.f : 14.f));
                tileCol_[k] = bright_of(pal, tileHue_[k]) * (tile_[k] / 255.f);
                sum = sum + tileCol_[k];
            }
        tileAvg_ = sum * (1.f / (kTiles * kTiles));
        // --- camera pans about ±20°, drifts slowly, nods a little with the bass
        const float ft = float(t);
        C_ = {1.2f * std::sin(ft * 0.13f), 1.65f + 0.04f * a.bass, -6.2f + 0.8f * std::sin(ft * 0.07f)};
        float yaw = 0.3f * std::sin(ft * 0.11f) + 0.08f * std::sin(ft * 0.37f), pitch = 0.1f + 0.06f * std::sin(ft * 0.17f) - 0.01f * a.beat_env;
        float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        F_ = {sy * cp, sp, cy * cp};
        V3 r{cy, 0, -sy};
        U_ = F_.cross(r);
        R_ = r;
    }

    // ray-traces the room into `c` (W×H, focal length F; may be smaller than the output)
    void trace(Canvas& c, int W, int H, float F, const Analysis& a, double t, const View& v, const V3& eye) {
        const float ft = float(t);
        const float hsh = v.shift(1.f) * W / w_;
        const float fogScale = 0.15f * w_ / W;
        const float lampLv[4] = {a.bass, avg(a, 12, 26), avg(a, 26, 42), a.treble};
        const Rgb lampCol[4] = {{255, 40, 30}, {255, 190, 30}, {60, 255, 80}, {60, 120, 255}};
        float fogLight = ballLight_ * 0.15f;
        for (const auto& s : spots_) fogLight += s.inten * 0.06f;
        fogLight += strobe_ * 0.8f;
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* row = &c.px[size_t(y) * W];
                const float vy = (H * 0.5f - y) / F;
                for (int x = 0; x < W; ++x) {
                    V3 d = (R_ * ((x - hsh - W * 0.5f) / F) + U_ * vy + F_).norm();
                    V3 n;
                    float th = roomHit(eye, d, n);
                    int what = 0;  // 0 room, 1 booth, 2/3 speakers, 4 ball
                    for (const auto& b : boxes_) {
                        float tb;
                        V3 nb;
                        if (slab(eye, d, b, tb, nb) && tb < th) { th = tb; n = nb; what = b.id; }
                    }
                    {  // mirror ball
                        V3 oc = eye - kBall;
                        float bq = oc.dot(d), cq = oc.dot(oc) - kBallR * kBallR, disc = bq * bq - cq;
                        if (disc > 0) {
                            float tb = -bq - std::sqrt(disc);
                            if (tb > 0 && tb < th) { th = tb; what = 4; n = (eye + d * tb - kBall) * (1.f / kBallR); }
                        }
                    }
                    const V3 P = eye + d * th;
                    Rgb col{};
                    if (what == 4) {  // mirror ball: facets, grout, glints
                        float ca = std::cos(ballAng_), sa = std::sin(ballAng_);
                        V3 m{n.x * ca - n.z * sa, n.y, n.x * sa + n.z * ca};
                        float el = std::asin(std::clamp(m.y, -1.f, 1.f)), az = std::atan2(m.x, m.z);
                        float fe = (el + 1.5708f) / 3.1416f * 16.f;
                        int ie = int(fe);
                        int na = std::max(1, int(32.f * std::cos((ie + 0.5f) / 16.f * 3.1416f - 1.5708f)));
                        float fa = (az + 3.1416f) / kTau * na;
                        int ia = int(fa);
                        float gx = fract(fa), gy = fract(fe);
                        float grout = smoothstep(0.f, 0.12f, std::min(std::min(gx, 1 - gx), std::min(gy, 1 - gy)));
                        float g = hash2(ia + 17 * ie, ie + int(ballAng_ * 3.f));
                        V3 rf = d - n * (2.f * d.dot(n));
                        float sky = std::max(0.f, -rf.y);  // facets that mirror the lit floor/room
                        Rgb glint = spots_[size_t(ia + ie) % kSpots].col;
                        col = Rgb{40, 40, 48} * (0.4f + 0.6f * sky) + glint * (0.9f * ballLight_ * (g > 0.82f ? 1.f : 0.f)) +
                              Rgb{230, 230, 255} * (ballLight_ * 0.35f * g * g);
                        col = col * grout;
                    } else {
                        float alb = what ? 0.03f : n.y > 0.5f ? 0.1f : n.y < -0.5f ? 0.04f : 0.07f;
                        Rgb light = Rgb{4, 4, 7};
                        for (const auto& s : spots_) {  // moving-head pools
                            V3 lv = P - s.pos;
                            float dist = lv.len();
                            V3 l = lv * (1.f / dist);
                            float ca = l.dot(s.dir);
                            if (ca < 0.975f) continue;
                            float cone = smoothstep(0.975f, 0.992f, ca);
                            float lam = std::max(0.f, -n.dot(l));
                            light = light + s.col * (cone * lam * s.inten * 9.f / (1.f + 0.06f * dist * dist));
                        }
                        // mirror-ball specks
                        V3 bd = P - kBall;
                        float bl = bd.len();
                        bd = bd * (1.f / bl);
                        float ca = std::cos(ballAng_), sa = std::sin(ballAng_);
                        V3 m{bd.x * ca - bd.z * sa, bd.y, bd.x * sa + bd.z * ca};
                        float el = std::asin(std::clamp(m.y, -1.f, 1.f)), az = std::atan2(m.x, m.z);
                        float fe = (el + 1.5708f) / 3.1416f * 40.f;
                        int ie = int(fe);
                        float elc = (ie + 0.5f) / 40.f * 3.1416f - 1.5708f;
                        int na = std::max(1, int(80.f * std::cos(elc)));
                        float fa = (az + 3.1416f) / kTau * na;
                        int ia = int(fa);
                        float hs = hash2(ia * 3 + ie * 101, ie);
                        if (hs < 0.55f && el < 0.5f) {
                            float de = (fe - ie - 0.5f) * (3.1416f / 40.f), da = (fa - ia - 0.5f) * (kTau / na) * std::cos(el);
                            float rs = 0.009f + 0.006f * hash2(ie, ia);
                            float spk = std::exp(-(de * de + da * da) / (rs * rs)) * std::max(0.f, -n.dot(bd));
                            light = light + Rgb{235, 235, 255} * (spk * ballLight_ * 9.f * (0.5f + hs));
                        }
                        light = light + tileAvg_ * (60.f * std::exp(-P.y * 1.2f) * (n.y > 0.5f ? 0.f : 1.f));
                        light = light + Rgb{255, 255, 255} * (strobe_ * 6.f);
                        col = light * alb;
                        if (what == 0 && n.y > 0.5f && std::fabs(P.x) < 4.f && P.z > -3.f && P.z < 5.f) {  // LED floor
                            float fx = P.x + 4.f, fz = P.z + 3.f;
                            int i = std::min(kTiles - 1, int(fx)), j = std::min(kTiles - 1, int(fz));
                            float e = std::min(std::min(fract(fx), 1 - fract(fx)), std::min(fract(fz), 1 - fract(fz)));
                            float inner = smoothstep(0.02f, 0.12f, e);
                            Rgb tc = tileCol_[j * kTiles + i];
                            col = col * 0.7f + tc * (150.f * (0.2f + 0.8f * inner));
                        } else if (what == 0 && n.z < -0.5f && std::fabs(P.x) < 3.2f && P.y > 1.6f && P.y < 3.4f) {  // light organ
                            float lx = (P.x + 3.2f) / 1.6f, ly = (P.y - 1.6f) / 0.6f;
                            int ci = std::min(3, int(lx)), ri = std::min(2, int(ly));
                            float dx = fract(lx) - 0.5f, dy = (fract(ly) - 0.5f) * 0.6f / 1.6f * 2.6f;
                            float r = std::sqrt(dx * dx + dy * dy);
                            float on = smoothstep(ri / 3.f - 0.05f, ri / 3.f + 0.12f, lampLv[ci]);
                            float lamp = 1.f - smoothstep(0.17f, 0.21f, r);
                            float rim = std::exp(-((r - 0.23f) * (r - 0.23f)) / 0.0006f) * 0.25f;
                            col = col + lampCol[ci] * (lamp * (0.06f + 1.1f * on) * (1.f - 0.5f * r) + rim * 0.3f);
                        } else if ((what == 2 || what == 3) && n.z < -0.5f) {  // speaker cones pulse with the bass
                            const Box& b = boxes_[what - 1];
                            float cx = (b.lo.x + b.hi.x) * 0.5f;
                            for (float cyw : {0.65f, 1.75f}) {
                                float dx = P.x - cx, dy = P.y - cyw, r = std::sqrt(dx * dx + dy * dy);
                                float cone = std::fabs(std::sin(r * 40.f - a.bass * 4.f)) * (r < 0.5f ? 1.f : 0.f);
                                col = col + Rgb{25, 25, 30} * cone + tileAvg_ * (40.f * (r < 0.5f));
                                float ringd = std::fabs(r - 0.52f);
                                col = col + bright_of(*palp_, colShift_ + 0.6f) * (std::exp(-ringd * ringd / 0.0004f) * (0.3f + 0.7f * a.bass));
                            }
                        }
                    }
                    // --- haze: beams of the moving heads, general glow
                    for (const auto& s : spots_) {
                        float ub, rad;
                        V3 pb;
                        float g = beam_glow(eye, d, th, s.pos, s.dir, s.len, 0.06f, 0.2f, ub, rad, pb);
                        if (g <= 0) continue;
                        float fz = fog_.at((pb.x + pb.z * 0.5f) * 9.f + ft * 2.5f, (pb.y * 1.3f + pb.z * 0.4f) * 9.f - ft * 1.5f);
                        float k = g * s.inten * (0.2f + 1.1f * fz * fz) * (0.35f + 0.65f * std::exp(-ub * 0.1f)) * (0.2f / rad + 0.7f);
                        col = col + s.col * (0.42f * k);
                    }
                    float haze = fog_.at(x * fogScale + ft * 4.f, y * fogScale) * (1.f - std::exp(-th * 0.04f));
                    col = col + (tileAvg_ * 30.f + Rgb{180, 180, 220} * fogLight) * (haze * 0.35f);
                    row[x] = pack(col);
                }
            }
        });
    }
    static float avg(const Analysis& a, int b0, int b1) {
        float s = 0;
        for (int b = b0; b < b1; ++b) s += a.bands[b];
        return s / float(b1 - b0);
    }
    const Palette* palp_ = nullptr;
    Canvas lo_;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        Fo_ = h * 0.78f;
        fog_ = NoiseTex::make(256, 5, 1201);
        boxes_[0] = {{-2.3f, 0.f, 7.2f}, {2.3f, 1.1f, 8.4f}, 1};
        boxes_[1] = {{-6.2f, 0.f, 7.7f}, {-4.8f, 2.5f, 8.8f}, 2};
        boxes_[2] = {{4.8f, 0.f, 7.7f}, {6.2f, 2.5f, 8.8f}, 3};
        for (int i = 0; i < kSpots; ++i) {
            Spot& s = spots_[i];
            s.pos = {-5.f + 2.f * i, 4.15f, i % 2 ? 4.5f : 0.5f};
            s.pan = s.tpan = 0; s.tilt = s.ttilt = 0.4f; s.inten = 0.5f;
        }
        lasers_[0].pos = {-1.6f, 1.25f, 7.9f};
        lasers_[1].pos = {1.6f, 1.25f, 7.9f};
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        palp_ = &pal;
        if (v.primary && dt > 0) update(a, pal, t, float(dt));
        // real stereo: two cameras, converged at 5 m (the picture plane), infinity at the full separation
        const float base = v.sep * 5.f / Fo_;
        const V3 eye = C_ + R_ * (v.eye * base * 0.5f);
        const float hsh = v.shift(1.f);
        // ray budget per frame: ~0.95 MPixel; in 3D both eyes share it (otherwise 1080p 3D is too slow)
        const float budget = v.sep != 0 ? 330000.f : 950000.f;
        const float scale = std::min(1.f, std::sqrt(budget / float(w_ * h_)));
        if (scale >= 0.99f) {
            trace(c, w_, h_, Fo_, a, t, v, eye);
        } else {  // big outputs: trace fewer rays, scale up
            const int W = int(w_ * scale), H = int(h_ * scale);
            if (lo_.w != W || lo_.h != H) lo_.resize(W, H);
            trace(lo_, W, H, Fo_ * scale, a, t, v, eye);
            const float sx = float(W) / w_, sy = float(H) / h_;
            parallel_rows(h_, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y)
                    for (int x = 0; x < w_; ++x) c.px[size_t(y) * w_ + x] = lo_.sample((x + 0.5f) * sx - 0.5f, (y + 0.5f) * sy - 0.5f);
            });
        }
        const float ft = float(t);

        // truss with the moving heads; lenses flare when they point at the camera
        for (float z : {0.5f, 4.5f}) {
            line3(c, {-6.5f, 4.2f, z}, {6.5f, 4.2f, z}, eye, hsh, 2.f * u_ + 0.5f, Rgb{50, 50, 60});
            line3(c, {-6.5f, 4.35f, z}, {6.5f, 4.35f, z}, eye, hsh, 2.f * u_ + 0.5f, Rgb{45, 45, 55});
        }
        for (const auto& s : spots_) {
            float sx, sy, z;
            if (!project(s.pos, eye, hsh, sx, sy, z)) continue;
            c.splat(sx, sy, 0.25f / z * Fo_, Rgb{30, 30, 36});
            V3 toCam = (eye - s.pos).norm();
            float face = std::pow(std::max(0.f, s.dir.dot(toCam)), 24.f);
            c.splat(sx, sy, (0.08f + 0.7f * face) / z * Fo_, s.col * (0.6f * s.inten + 0.8f * face * s.inten));
            if (face > 0.05f) c.splat(sx, sy, 2.2f / z * Fo_ * face, s.col * (0.25f * face * s.inten));
        }
        // lasers: fans from the DJ booth
        if (laserOn_ > 0.03f) {
            for (const auto& L : lasers_) {
                const int nb = 5;
                for (int k = 0; k < nb; ++k) {
                    float ang = (k - (nb - 1) * 0.5f) / ((nb - 1) * 0.5f) * L.spread + 0.25f * std::sin(ft * 0.6f + L.pos.x);
                    V3 dir = V3{std::sin(ang), L.rot, -std::cos(ang)}.norm();
                    V3 n;
                    float len = roomHit(L.pos, dir, n);
                    V3 end = L.pos + dir * len;
                    float flick = 0.75f + 0.25f * std::sin(ft * 31.f + k * 2.f);
                    line3(c, L.pos, end, eye, hsh, 4.f * u_ + 0.6f, L.col * (0.1f * laserOn_ * flick));
                    line3(c, L.pos, end, eye, hsh, 0.7f * u_ + 0.3f, (L.col * 0.6f + Rgb{255, 255, 255} * 0.4f) * (0.8f * laserOn_ * flick));
                    float ex, ey, ez;
                    if (project(end, eye, hsh, ex, ey, ez)) c.splat(ex, ey, 0.12f / ez * Fo_ + 1.5f, L.col * (0.9f * laserOn_));
                }
                float sx, sy, z;
                if (project(L.pos, eye, hsh, sx, sy, z)) c.splat(sx, sy, 0.15f / z * Fo_, L.col * laserOn_);
            }
        }
        // chaser lights: along the top of the back wall and the front of the booth
        auto chaser = [&](V3 p0, V3 p1, int n, float size, float hue) {
            for (int k = 0; k < n; ++k) {
                float p = fract((chase_ - k) / n * 2.f);  // two running lights per row
                float lv = std::pow(1.f - p, 5.f) * 1.3f + 0.18f;
                V3 bp = p0 + (p1 - p0) * (float(k) / (n - 1));
                float sx, sy, zz;
                if (!project(bp, eye, hsh, sx, sy, zz)) continue;
                Rgb col = bright_of(pal, hue + colShift_ + (k % 4) * 0.08f);
                c.splat(sx, sy, size / zz * Fo_ * (1.f + 1.5f * lv), col * (0.3f * lv));
                c.splat(sx, sy, size * 0.4f / zz * Fo_ + 1.f, (col * 0.5f + Rgb{255, 255, 255} * 0.5f) * std::min(1.f, lv));
            }
        };
        chaser({-6.6f, 4.3f, kZ1 - 0.05f}, {6.6f, 4.3f, kZ1 - 0.05f}, 28, 0.14f, 0.1f);
        chaser({-2.2f, 1.0f, 7.15f}, {2.2f, 1.0f, 7.15f}, 16, 0.1f, 0.6f);
        chaser({-2.2f, 0.12f, 7.15f}, {2.2f, 0.12f, 7.15f}, 16, 0.1f, 0.9f);
        chaser({-6.95f, 3.1f, -7.5f}, {-6.95f, 3.1f, 8.5f}, 34, 0.12f, 0.3f);
        chaser({6.95f, 3.1f, -7.5f}, {6.95f, 3.1f, 8.5f}, 34, 0.12f, 0.3f);
        // light-organ lamps glow into the room
        {
            const float lv[4] = {a.bass, avg(a, 12, 26), avg(a, 26, 42), a.treble};
            const Rgb lc[4] = {{255, 40, 30}, {255, 190, 30}, {60, 255, 80}, {60, 120, 255}};
            for (int ci = 0; ci < 4; ++ci)
                for (int ri = 0; ri < 3; ++ri) {
                    float on = smoothstep(ri / 3.f - 0.05f, ri / 3.f + 0.12f, lv[ci]);
                    if (on < 0.05f) continue;
                    float sx, sy, z;
                    if (project({-3.2f + 1.6f * (ci + 0.5f), 1.6f + 0.6f * (ri + 0.5f), kZ1 - 0.02f}, eye, hsh, sx, sy, z))
                        c.splat(sx, sy, 0.6f / z * Fo_, lc[ci] * (0.25f * on));
                }
        }
        // the mirror ball's pin spot glow
        {
            float sx, sy, z;
            if (project(kBall, eye, hsh, sx, sy, z)) c.splat(sx, sy, 1.1f / z * Fo_, Rgb{200, 200, 255} * (0.1f * ballLight_));
        }
    }
};

// ================================================================== Code-Regen ===

class CodeRain : public Effect {
    struct Stream { int col; float head, speed, len, hot; };
    struct Layer {
        Layer(float c, float d, float b, float s, float de) : cellK(c), depth(d), bright(b), speedK(s), density(de) {}
        float cellK, depth, bright, speedK, density;
        float cell = 10;
        int cols = 0, rows = 0, atlas = 0;
        std::vector<unsigned char> glyph;  // per cell: glyph index (bit 7: mirrored)
        std::vector<float> lit;            // per cell brightness this frame
        std::vector<float> hot;            // per cell: white-hot share
        std::vector<Stream> streams;
    };
    struct Atlas { GrayImage img; std::vector<std::pair<int, int>> g; };
    struct Ring { float age, power; };

    int w_ = 0, h_ = 0;
    float u_ = 1;
    Atlas atlas_[2];
    Layer layers_[4] = {{1 / 70.f, 1.f, 0.38f, 0.6f, 0.55f}, {1 / 48.f, 0.55f, 0.6f, 0.8f, 0.45f},
                        {1 / 34.f, 0.1f, 0.85f, 1.f, 0.35f}, {1 / 22.f, -0.4f, 1.f, 1.3f, 0.13f}};
    std::vector<Ring> rings_;
    std::vector<float> mask_;  // shape mask on the front layer
    BeatPlanner tempo_;
    int shape_ = 0, beats_ = 0;
    float rotA_ = 0, rotB_ = 0, rotV_ = 0.4f, freeze_ = 0, hyper_ = 0, flash_ = 0, shapeOn_ = 0;

    void respawn(Layer& L, Stream& s, bool anywhere) {
        s.col = int(frand(0, float(L.cols) - 0.01f));
        s.len = frand(6.f, 26.f);
        s.head = anywhere ? frand(-float(L.rows) * 0.5f, float(L.rows)) : -frand(0, 8.f);
        s.speed = frand(6.f, 15.f) * L.speedK;
        s.hot = 0;
    }
    void setup(Layer& L) {
        L.cell = std::max(4.f, h_ * L.cellK);
        L.cols = int(w_ / L.cell) + 4;
        L.rows = int(h_ / L.cell) + 2;
        L.atlas = L.cell > h_ / 40.f ? 0 : 1;
        size_t n = size_t(L.cols) * L.rows;
        L.glyph.resize(n);
        int ng = std::max(1, int(atlas_[L.atlas].g.size()));
        for (auto& g : L.glyph) g = (unsigned char)(int(frand(0, ng - 0.01f)) | (frand() < 0.5f ? 0x80 : 0));
        L.lit.assign(n, 0.f);
        L.hot.assign(n, 0.f);
        L.streams.resize(size_t(std::max(1.f, L.cols * L.density)));
        for (auto& s : L.streams) respawn(L, s, true);
    }
    // 3D figures for the front layer: edges as point pairs
    void shapeEdges(std::vector<V3>& e) const {
        e.clear();
        auto add = [&](V3 a, V3 b) { e.push_back(a); e.push_back(b); };
        switch (shape_ % 4) {
        case 0: {  // cube
            for (int i = 0; i < 8; ++i)
                for (int b = 0; b < 3; ++b) {
                    int j = i ^ (1 << b);
                    if (j > i) add({i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, i & 4 ? 1.f : -1.f}, {j & 1 ? 1.f : -1.f, j & 2 ? 1.f : -1.f, j & 4 ? 1.f : -1.f});
                }
            break;
        }
        case 1: {  // octahedron
            V3 p[6] = {{1.4f, 0, 0}, {-1.4f, 0, 0}, {0, 1.4f, 0}, {0, -1.4f, 0}, {0, 0, 1.4f}, {0, 0, -1.4f}};
            for (int i = 0; i < 6; ++i)
                for (int j = i + 1; j < 6; ++j)
                    if (j != (i ^ 1)) add(p[i], p[j]);
            break;
        }
        case 2: {  // torus
            const int A = 14, B = 7;
            for (int i = 0; i < A; ++i)
                for (int j = 0; j < B; ++j) {
                    auto pt = [&](int ii, int jj) {
                        float u = kTau * ii / A, vv = kTau * jj / B;
                        return V3{(1.1f + 0.45f * std::cos(vv)) * std::cos(u), 0.45f * std::sin(vv), (1.1f + 0.45f * std::cos(vv)) * std::sin(u)};
                    };
                    add(pt(i, j), pt(i + 1, j));
                    add(pt(i, j), pt(i, j + 1));
                }
            break;
        }
        default: {  // globe
            const int A = 12, B = 6;
            for (int i = 0; i < A; ++i)
                for (int j = 0; j <= B; ++j) {
                    auto pt = [&](int ii, int jj) {
                        float u = kTau * ii / A, th = 3.1416f * jj / B;
                        return V3{std::sin(th) * std::cos(u) * 1.4f, std::cos(th) * 1.4f, std::sin(th) * std::sin(u) * 1.4f};
                    };
                    if (j < B) add(pt(i, j), pt(i, j + 1));
                    if (j > 0 && j < B) add(pt(i, j), pt(i + 1, j));
                }
        }
        }
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        const char* chars = "0 1 2 3 4 5 6 7 8 9 A C E F H K L M N P R T U V X Y Z + < > = * # $ & ? @ ¥ § Ω Δ Σ Ψ λ π";
        atlas_[0].img = render_text(chars, std::max(8, int(h / 22.f)));
        atlas_[1].img = render_text(chars, std::max(8, int(h / 46.f)));
        for (auto& at : atlas_) at.g = split_glyphs(at.img);
        for (auto& L : layers_) setup(L);
        rings_.clear();
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        Layer& front = layers_[3];
        if (v.primary && dt > 0) {
            tempo_.tempo(a, t);
            bool drop = false, brk = false;
            for (int i = 0; i < a.drops_n; ++i) {
                drop |= a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - dt < a.drop_impact[i];
                brk |= t >= a.drop_break[i] && (a.drop_impact[i] < 0 || t < a.drop_impact[i]);
            }
            freeze_ += ((brk ? 1.f : 0.f) - freeze_) * std::min(1.f, fdt * 3.f);
            hyper_ = std::max(hyper_ * std::pow(0.1f, fdt), drop ? 1.f : 0.f);
            flash_ = std::max(flash_ * std::pow(0.02f, fdt), drop ? 1.f : a.beat ? 0.35f * a.beat_strength : 0.f);
            if (a.beat) {
                ++beats_;
                rings_.push_back({0, 0.4f + 0.6f * a.beat_strength});
                if (beats_ % 32 == 0) shape_++;
                rotV_ = 0.4f + 2.5f * a.beat_strength;
            }
            if (drop) { rings_.push_back({0, 1.6f}); shape_++; }
            shapeOn_ += ((a.level > 0.35f || brk ? 1.f : 0.f) - shapeOn_) * std::min(1.f, fdt * 1.2f);
            rotV_ += (0.4f - rotV_) * std::min(1.f, fdt * 2.f);
            rotA_ += fdt * rotV_;
            rotB_ += fdt * rotV_ * 0.63f;
            for (auto& r : rings_) r.age += fdt;
            rings_.erase(std::remove_if(rings_.begin(), rings_.end(), [](const Ring& r) { return r.age > 2.f; }), rings_.end());
            const float drive = (1.f + 0.7f * a.bass + 3.f * hyper_) * (1.f - 0.85f * freeze_) * std::clamp(tempo_.bpm() / 120.f, 0.7f, 1.5f);
            for (auto& L : layers_) {
                int ng = std::max(1, int(atlas_[L.atlas].g.size()));
                for (auto& s : L.streams) {
                    s.head += s.speed * drive * fdt;
                    s.hot = std::max(s.hot * std::pow(0.02f, fdt), a.beat ? a.beat_strength : 0.f);
                    if (s.head - s.len > L.rows) respawn(L, s, false);
                }
                // glyphs flicker: a few cells change every frame
                int changes = int(L.glyph.size() * fdt * (0.6f + 2.f * a.treble));
                for (int i = 0; i < changes; ++i) {
                    size_t k = size_t(frand(0, float(L.glyph.size()) - 0.01f));
                    L.glyph[k] = (unsigned char)(int(frand(0, ng - 0.01f)) | (frand() < 0.5f ? 0x80 : 0));
                }
                if (drop) for (auto& s : L.streams) { s.head = frand(-float(L.rows), 0.f); s.speed *= 1.2f; }
            }
            // extra streams on strong beats in the front layer
            if (a.beat && a.beat_strength > 0.6f)
                for (int i = 0; i < 2; ++i) respawn(front, front.streams[size_t(frand(0, front.streams.size() - 0.01f))], false);
        }

        // --- brightness per cell
        const float sway = std::sin(ft * 0.21f) * 0.6f + std::sin(ft * 0.077f) * 0.4f;
        const float cx = w_ * 0.5f, cy = h_ * 0.5f;
        for (int li = 0; li < 4; ++li) {
            Layer& L = layers_[li];
            std::fill(L.lit.begin(), L.lit.end(), 0.f);
            std::fill(L.hot.begin(), L.hot.end(), 0.f);
            for (const auto& s : L.streams) {
                int hr = int(std::floor(s.head));
                for (int r = std::max(0, hr - int(s.len)); r <= std::min(L.rows - 1, hr); ++r) {
                    float b = 1.f - (s.head - r) / s.len;
                    size_t k = size_t(r) * L.cols + s.col;
                    L.lit[k] = std::max(L.lit[k], 0.15f + 0.85f * b * b);
                    if (r == hr) L.hot[k] = std::max(L.hot[k], 0.55f + 0.45f * s.hot);
                }
            }
        }
        // front layer: spectrum rising from the bottom, rotating 3D figure
        {
            Layer& L = front;
            for (int col = 0; col < L.cols; ++col) {
                float bv = band_at(a, float(col) / L.cols);
                int top = int(L.rows * (1.f - 0.3f * bv));
                for (int r = std::max(0, top); r < L.rows; ++r) {
                    size_t k = size_t(r) * L.cols + col;
                    float fade = std::exp(-(r - top) * 0.45f);  // bright cap, fading downwards
                    L.lit[k] = std::max(L.lit[k], (0.08f + 0.7f * bv) * fade);
                    if (r == top) L.hot[k] = std::max(L.hot[k], 0.6f * bv);
                }
            }
            if (shapeOn_ > 0.02f) {
                mask_.assign(size_t(L.cols) * L.rows, 0.f);
                std::vector<V3> e;
                shapeEdges(e);
                const float S = h_ * 0.2f * (1.f + 0.18f * a.bass + 0.25f * hyper_);
                const float ca = std::cos(rotA_), sa = std::sin(rotA_), cb = std::cos(rotB_), sb = std::sin(rotB_);
                auto proj = [&](V3 p, float& x, float& y) {
                    float x1 = p.x * ca + p.z * sa, z1 = -p.x * sa + p.z * ca;
                    float y2 = p.y * cb - z1 * sb, z2 = p.y * sb + z1 * cb;
                    float k = 4.f / (4.f + z2);
                    x = cx + x1 * S * k;
                    y = cy + y2 * S * k;
                };
                const float ox = cx - (L.cols * L.cell) * 0.5f;
                for (size_t i = 0; i + 1 < e.size(); i += 2) {
                    float x0, y0, x1, y1;
                    proj(e[i], x0, y0);
                    proj(e[i + 1], x1, y1);
                    int n = int(std::hypot(x1 - x0, y1 - y0) / (L.cell * 0.5f)) + 1;
                    for (int s = 0; s <= n; ++s) {
                        float q = float(s) / n;
                        int col = int((x0 + (x1 - x0) * q - ox) / L.cell), r = int((y0 + (y1 - y0) * q) / L.cell);
                        if (col >= 0 && col < L.cols && r >= 0 && r < L.rows) mask_[size_t(r) * L.cols + col] = 1.f;
                    }
                }
                for (size_t k = 0; k < mask_.size(); ++k)
                    if (mask_[k] > 0) {
                        L.lit[k] = std::max(L.lit[k], shapeOn_ * (0.7f + 0.3f * a.beat_env));
                        L.hot[k] = std::max(L.hot[k], shapeOn_ * 0.35f * (0.5f + a.beat_env));
                    }
            }
        }

        // --- draw: dark background, then the layers far to near, additive
        const Rgb bgTop = bright_of(pal, 0.35f, 10.f), headCol{235, 255, 240};
        Rgb lcol[4];
        for (int li = 0; li < 4; ++li) lcol[li] = bright_of(pal, 0.33f + 0.04f * li, 255.f);
        struct Geo { float cell, ox, oy; };
        Geo geo[4];
        for (int li = 0; li < 4; ++li) {
            const Layer& L = layers_[li];
            float zoom = 1.f + (0.05f * a.beat_env + 0.12f * hyper_) * (1.f - L.depth) * 0.5f;
            float cell = L.cell * zoom;
            float ox = cx - (L.cols * L.cell) * 0.5f, oy = 0;
            ox = cx - (cx - ox) * zoom + sway * (1.f - L.depth) * w_ * 0.02f + v.shift(L.depth);
            oy = cy - (cy - oy) * zoom;
            geo[li] = {cell, ox, oy};
        }
        const float ringR = std::hypot(cx, cy);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* row = &c.px[size_t(y) * w_];
                const float gy = float(y) / h_;
                const Rgb bg = bgTop * (1.f - gy) + Rgb{0, 0, 0};
                for (int x = 0; x < w_; ++x) row[x] = pack(bg);
                for (int li = 0; li < 4; ++li) {
                    const Layer& L = layers_[li];
                    const Geo& G = geo[li];
                    const Atlas& at = atlas_[L.atlas];
                    if (at.g.empty()) continue;
                    float fyc = (y + 0.5f - G.oy) / G.cell;
                    int r = int(std::floor(fyc));
                    if (r < 0 || r >= L.rows) continue;
                    const float fy = fyc - r;
                    const float sc = (G.cell * 0.88f) / at.img.h;  // glyph scale
                    const float gyy = (fy * G.cell - G.cell * 0.06f) / sc;
                    if (gyy < 0 || gyy >= at.img.h) continue;
                    for (int col = 0; col < L.cols; ++col) {
                        size_t k = size_t(r) * L.cols + col;
                        float b = L.lit[k];
                        if (b < 0.02f) continue;
                        float x0 = G.ox + col * G.cell;
                        if (x0 >= w_ || x0 + G.cell < 0) continue;
                        // rings sweeping out from the centre
                        float dx = x0 + G.cell * 0.5f - cx, dy = y - cy, dist = std::sqrt(dx * dx + dy * dy) / ringR;
                        float boost = 0;
                        for (const auto& rg : rings_) {
                            float q = (dist - rg.age * 0.7f) / 0.05f;
                            if (q > -3 && q < 3) boost += std::exp(-q * q) * rg.power * (1.f - rg.age / 2.f);
                        }
                        float hot = std::min(1.f, L.hot[k] + boost * 0.6f);
                        b = std::min(1.6f, b + boost * 0.8f);
                        const unsigned char gv = L.glyph[k];
                        const auto& gl = at.g[size_t(gv & 0x7f) % at.g.size()];
                        const float gw = float(gl.second - gl.first);
                        const bool mir = gv & 0x80;
                        Rgb gc = (lcol[li] * (1.f - hot) + headCol * hot) * (b * L.bright * (1.f + flash_ * 0.5f));
                        int xa = std::max(0, int(x0)), xb = std::min(w_ - 1, int(x0 + G.cell));
                        const float gx0 = (G.cell - gw * sc) * 0.5f;
                        for (int x = xa; x <= xb; ++x) {
                            float gx = (x + 0.5f - x0 - gx0) / sc;
                            if (gx < 0 || gx >= gw) continue;
                            float u = mir ? gl.second - 1 - gx : gl.first + gx;
                            float cov = at.img.sample(u, gyy);
                            if (cov <= 0.02f) continue;
                            Rgb o = unpack(row[x]);
                            row[x] = pack(o + gc * cov);
                        }
                    }
                }
            }
        });
        // glow around the stream heads of the near layers
        for (int li = 2; li < 4; ++li) {
            const Layer& L = layers_[li];
            const Geo& G = geo[li];
            for (const auto& s : L.streams) {
                int hr = int(std::floor(s.head));
                if (hr < 0 || hr >= L.rows) continue;
                float x = G.ox + (s.col + 0.5f) * G.cell, y = G.oy + (hr + 0.5f) * G.cell;
                c.splat(x, y, G.cell * (1.2f + s.hot), lcol[li] * (0.12f + 0.25f * s.hot));
            }
        }
    }
};

}  // namespace

std::unique_ptr<Effect> make_disco() { return std::make_unique<Disco>(); }
std::unique_ptr<Effect> make_coderain() { return std::make_unique<CodeRain>(); }

}  // namespace visualtv::viz::fx
