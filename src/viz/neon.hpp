// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Shared by the neon line effects (effects_line.cpp "Eine Linie", effects_beasts.cpp "Feuertiere"): 2D points,
// Catmull-Rom curves, the neon halo (bloom) and the kestrel's shape.
#include "viz/canvas.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace visualtv::viz::fx::neon {

struct P2 {
    float x, y;
};
inline P2 operator+(P2 a, P2 b) { return {a.x + b.x, a.y + b.y}; }
inline P2 operator-(P2 a, P2 b) { return {a.x - b.x, a.y - b.y}; }
inline P2 operator*(P2 a, float k) { return {a.x * k, a.y * k}; }

// Catmull-Rom through all control points (the first one itself is not added – the curve continues a stroke)
inline void catmull_rom(std::vector<P2>& out, const std::vector<P2>& c, int per = 6) {
    for (size_t i = 0; i + 1 < c.size(); ++i) {
        const P2 p0 = c[i ? i - 1 : 0], p1 = c[i], p2 = c[i + 1], p3 = c[i + 2 < c.size() ? i + 2 : i + 1];
        for (int k = 1; k <= per; ++k) {
            const float t = float(k) / float(per), t2 = t * t, t3 = t2 * t;
            out.push_back({0.5f * (2 * p1.x + (-p0.x + p2.x) * t + (2 * p0.x - 5 * p1.x + 4 * p2.x - p3.x) * t2 + (-p0.x + 3 * p1.x - 3 * p2.x + p3.x) * t3),
                           0.5f * (2 * p1.y + (-p0.y + p2.y) * t + (2 * p0.y - 5 * p1.y + 4 * p2.y - p3.y) * t2 + (-p0.y + 3 * p1.y - 3 * p2.y + p3.y) * t3)});
        }
    }
}

// The neon halo: `small` (a quarter of the output's resolution, the lines drawn into it once more) is blurred – two
// sliding box passes each way, radius R (in small pixels) – and added onto `c`, times `gain`.
inline void bloom_add(const Canvas& small, Canvas& c, std::vector<float>& f, int R, float gain) {
    const int W = small.w, Hh = small.h;
    if (W < 2 || Hh < 2) return;
    f.resize(size_t(W) * size_t(Hh) * 3);
    for (size_t i = 0; i < size_t(W) * size_t(Hh); ++i) {
        const Rgb q = unpack(small.px[i]);
        f[i * 3] = q.r; f[i * 3 + 1] = q.g; f[i * 3 + 2] = q.b;
    }
    std::vector<float> line(size_t(std::max(W, Hh)) * 3);
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < Hh; ++y) {  // horizontal
            float* row = &f[size_t(y) * size_t(W) * 3];
            std::copy(row, row + W * 3, line.begin());
            for (int ch = 0; ch < 3; ++ch) {
                float acc = 0;
                for (int x = -R; x <= R; ++x) acc += line[size_t(std::clamp(x, 0, W - 1)) * 3 + size_t(ch)];
                for (int x = 0; x < W; ++x) {
                    row[x * 3 + ch] = acc / float(2 * R + 1);
                    acc += line[size_t(std::min(W - 1, x + R + 1)) * 3 + size_t(ch)] - line[size_t(std::max(0, x - R)) * 3 + size_t(ch)];
                }
            }
        }
        for (int x = 0; x < W; ++x) {  // vertical
            for (int y = 0; y < Hh; ++y)
                for (int ch = 0; ch < 3; ++ch) line[size_t(y) * 3 + size_t(ch)] = f[(size_t(y) * size_t(W) + size_t(x)) * 3 + size_t(ch)];
            for (int ch = 0; ch < 3; ++ch) {
                float acc = 0;
                for (int y = -R; y <= R; ++y) acc += line[size_t(std::clamp(y, 0, Hh - 1)) * 3 + size_t(ch)];
                for (int y = 0; y < Hh; ++y) {
                    f[(size_t(y) * size_t(W) + size_t(x)) * 3 + size_t(ch)] = acc / float(2 * R + 1);
                    acc += line[size_t(std::min(Hh - 1, y + R + 1)) * 3 + size_t(ch)] - line[size_t(std::max(0, y - R)) * 3 + size_t(ch)];
                }
            }
        }
    }
    const float sx = float(W) / float(c.w), sy = float(Hh) / float(c.h);
    parallel_rows(c.h, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            const float fy = std::clamp((float(y) + 0.5f) * sy - 0.5f, 0.f, float(Hh - 1));
            const int iy = std::min(int(fy), Hh - 2);
            const float wy = fy - float(iy);
            Pixel* o = &c.px[size_t(y) * size_t(c.w)];
            for (int x = 0; x < c.w; ++x) {
                const float fx = std::clamp((float(x) + 0.5f) * sx - 0.5f, 0.f, float(W - 1));
                const int ix = std::min(int(fx), W - 2);
                const float wx = fx - float(ix);
                const float* p00 = &f[(size_t(iy) * size_t(W) + size_t(ix)) * 3];
                const float* p01 = p00 + 3;
                const float* p10 = p00 + size_t(W) * 3;
                const float* p11 = p10 + 3;
                float add[3];
                for (int ch = 0; ch < 3; ++ch)
                    add[ch] = ((p00[ch] * (1 - wx) + p01[ch] * wx) * (1 - wy) + (p10[ch] * (1 - wx) + p11[ch] * wx) * wy) * gain;
                const Rgb q = unpack(o[x]);
                o[x] = pack(q.r + add[0], q.g + add[1], q.b + add[2]);
            }
        }
    });
}

// A hovering kestrel (Rüttelflug) seen from the front, in its own units (about 2 wide: wing tips at x ≈ ±1, the
// tail hanging down to y ≈ -0.6, the head at y ≈ 0.29). down: the wing beat, 0 up … 1 down (the wings turn down
// about the shoulders, foreshortened as they sweep forward); look: the head turned (-1 … 1). The parts are ordered
// so that they chain into one outline: left wing tip → upper edge → head → right upper edge → right tip → … → tail
// → … → left trailing edge → left tip.
struct Kestrel {
    std::vector<P2> leftLead, head, rightLead;          // the upper outline (left tip → right tip)
    std::vector<P2> rightTip, rightTrail, flankR, legR; // right wing tip (fingers), trailing edge, flank, leg with talons
    std::vector<P2> tail;                               // the fanned tail from its right corner to the left one
    std::vector<P2> legL, flankL, leftTrail, leftTip;   // and back up the left side to the left tip
    std::vector<P2> beak;                               // from between the eyes down round the hook and back
    P2 neckL, neckR, shR, eyeL, eyeR;
    float eyeRadius = 0.022f;
};

inline Kestrel kestrel_hover(float down, float look, float amp = 0.95f) {
    Kestrel k;
    const float kPi = 3.14159265f;
    auto W = [&](P2 q, P2 sh, float dir) {  // a wing point turned about its shoulder (left wing: anticlockwise = down)
        const float a = dir * amp * down;
        const float fs = 1.f - 0.25f * std::sin(down * kPi);
        const P2 r{(q.x - sh.x) * fs, (q.y - sh.y) * (1.f - 0.1f * down)};
        return P2{sh.x + r.x * std::cos(a) - r.y * std::sin(a), sh.y + r.x * std::sin(a) + r.y * std::cos(a)};
    };
    const P2 shL{-0.13f, 0.17f}, shR{0.12f, 0.17f};
    k.shR = shR;
    k.neckL = {-0.08f, 0.17f};
    k.neckR = {0.08f, 0.17f};
    for (const P2& q : {P2{-1.0f, 0.36f}, P2{-0.85f, 0.4f}, P2{-0.62f, 0.42f}, P2{-0.47f, 0.42f}, P2{-0.33f, 0.33f}, P2{-0.2f, 0.23f}, shL})
        k.leftLead.push_back(W(q, shL, 1.f));
    for (const P2& q : {shR, P2{0.19f, 0.24f}, P2{0.29f, 0.36f}, P2{0.44f, 0.41f}, P2{0.62f, 0.4f}, P2{0.8f, 0.36f}, P2{0.93f, 0.33f}})
        k.rightLead.push_back(W(q, shR, -1.f));
    const float hx = 0.03f * look;
    k.head = {{-0.08f, 0.17f}, {-0.1f + hx, 0.22f}, {-0.07f + hx, 0.27f}, {0.f + hx, 0.29f}, {0.07f + hx, 0.27f}, {0.1f + hx, 0.22f}, {0.08f, 0.17f}};
    k.eyeL = {-0.04f + hx * 1.3f, 0.215f};
    k.eyeR = {0.045f + hx * 1.3f, 0.215f};
    k.beak = {{0.f + hx * 1.4f, 0.215f}, {0.f + hx * 1.5f, 0.18f}, {-0.025f + hx * 1.5f, 0.17f}, {0.f + hx * 1.6f, 0.13f},
              {0.012f + hx * 1.6f, 0.145f}, {0.025f + hx * 1.5f, 0.17f}, {0.f + hx * 1.5f, 0.18f}, {0.f + hx * 1.4f, 0.215f}};
    for (const P2& q : {P2{0.95f, 0.28f}, P2{0.9f, 0.27f}, P2{0.94f, 0.22f}, P2{0.87f, 0.21f}, P2{0.9f, 0.16f}, P2{0.82f, 0.15f}})
        k.rightTip.push_back(W(q, shR, -1.f));
    for (const P2& q : {P2{0.82f, 0.15f}, P2{0.7f, 0.09f}, P2{0.55f, 0.03f}, P2{0.4f, -0.04f}, P2{0.26f, -0.1f}, P2{0.16f, -0.1f}})
        k.rightTrail.push_back(W(q, shR, -1.f));
    k.flankR = {{0.16f, -0.1f}, {0.13f, -0.2f}, {0.12f, -0.24f}};
    k.legR = {{0.09f, -0.26f}, {0.08f, -0.38f}, {0.1f, -0.42f}, {0.08f, -0.38f}, {0.06f, -0.43f}, {0.08f, -0.38f}, {0.09f, -0.26f}, {0.12f, -0.24f}};
    const float fan = 1.f + 0.06f * down;
    k.tail.push_back({0.24f, -0.42f});
    for (int i = 0; i <= 12; ++i) {
        const float a = -0.6f * fan + 1.2f * fan * float(i) / 12.f;  // −34° … +34° about straight down
        const float r = (i % 2) ? 0.37f : 0.4f;                       // each feather's rounded tip
        k.tail.push_back({r * std::sin(-a), -0.2f - r * std::cos(a)});
    }
    k.tail.push_back({-0.24f, -0.42f});
    k.tail.push_back({-0.12f, -0.24f});
    k.legL = {{-0.09f, -0.26f}, {-0.08f, -0.38f}, {-0.1f, -0.42f}, {-0.08f, -0.38f}, {-0.06f, -0.43f}, {-0.08f, -0.38f}, {-0.09f, -0.26f}, {-0.12f, -0.24f}};
    k.flankL = {{-0.12f, -0.24f}, {-0.14f, -0.2f}, {-0.17f, -0.1f}};
    for (const P2& q : {P2{-0.17f, -0.1f}, P2{-0.28f, -0.1f}, P2{-0.43f, -0.04f}, P2{-0.6f, 0.03f}, P2{-0.76f, 0.09f}, P2{-0.88f, 0.15f}})
        k.leftTrail.push_back(W(q, shL, 1.f));
    for (const P2& q : {P2{-0.88f, 0.15f}, P2{-0.97f, 0.17f}, P2{-0.93f, 0.21f}, P2{-1.0f, 0.23f}, P2{-0.96f, 0.28f}, P2{-1.02f, 0.3f}, P2{-1.0f, 0.36f}})
        k.leftTip.push_back(W(q, shL, 1.f));
    return k;
}

}  // namespace visualtv::viz::fx::neon
