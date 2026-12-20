// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Scenic visualizations: nebula flight, ringed planet, aurora, laser show, ocean, kaleidoscope.
#include "viz/fxutil.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace visualtv::viz::fx {

namespace {

// ------------------------------------------------------------- Nebula flight ---
// Layers of coloured gas at different depths drift towards the camera and are recycled
// far away; the bass speeds up the flight and lights the clouds from the inside.
class Nebula : public Effect {
    struct Layer { float z, rot, ox, oy, hue; };
    struct Star { float x, y, z; };
    int w_ = 0, h_ = 0;
    Canvas small_;
    NoiseTex n1_, n2_;
    std::vector<Layer> layers_;
    std::vector<Star> stars_;
    float glow_ = 0;
    static constexpr float kFar = 8.f;

    Layer fresh(float z) { return {z, frand(0, kTau), frand(0, 256), frand(0, 256), frand(0, 1)}; }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        n1_ = NoiseTex::make(256, 5, 201);
        n2_ = NoiseTex::make(256, 4, 202);
        layers_.clear();
        for (int i = 0; i < 8; ++i) layers_.push_back(fresh(kFar * (i + 0.5f) / 8.f));
        stars_.clear();
        for (int i = 0; i < 500; ++i) stars_.push_back({frand(-1, 1), frand(-1, 1), frand(0.1f, 1)});
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        const float speed = 0.5f + 2.4f * a.bass + 1.8f * a.beat_env;
        if (v.primary && dt > 0) {
            for (auto& l : layers_) {
                l.z -= speed * fdt;
                l.rot += fdt * 0.05f;
                if (l.z < 0.25f) l = fresh(l.z + kFar);
            }
            for (auto& s : stars_) {
                s.z -= speed * fdt * 0.12f;
                if (s.z < 0.05f) s = {frand(-1, 1), frand(-1, 1), 1.f};
            }
            glow_ = std::max(glow_ * std::pow(0.08f, fdt), a.beat ? 0.4f + 0.6f * a.beat_strength : 0.f);
        }
        std::vector<Layer> ls = layers_;
        std::sort(ls.begin(), ls.end(), [](const Layer& x, const Layer& y) { return x.z > y.z; });  // far → near
        struct Prep { float z, cr, sr, ox, oy, a, sh; Rgb col; };
        std::vector<Prep> prep;
        for (auto& l : ls) {
            // fade in far away, fade out just before the camera flies through
            float alpha = (1.f - smoothstep(kFar * 0.7f, kFar, l.z)) * smoothstep(0.25f, 1.1f, l.z);
            float light = 0.35f + 0.7f * a.bass + 0.8f * glow_;
            prep.push_back({l.z, std::cos(l.rot), std::sin(l.rot), l.ox, l.oy, alpha,
                            v.shift(std::clamp(l.z / 3.f - 0.5f, -0.9f, 1.f)) * 0.5f, pal(l.hue + ft * 0.01f) * light});
        }
        const int W = small_.w, H = small_.h;
        const float cx = W * 0.5f, cy = H * 0.5f, inv = 1.f / H;
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                for (int x = 0; x < W; ++x) {
                    Rgb col{3, 2, 8};
                    for (const auto& p : prep) {
                        if (p.a <= 0.01f) continue;
                        float u = (x - cx - p.sh) * inv * p.z * 0.9f, vv = (y - cy) * inv * p.z * 0.9f;
                        float ru = u * p.cr - vv * p.sr, rv = u * p.sr + vv * p.cr;
                        float d = n1_.at(ru * 90.f + p.ox, rv * 90.f + p.oy);
                        float d2 = n2_.at(ru * 210.f + p.oy, rv * 210.f + p.ox);
                        float dens = smoothstep(0.52f, 0.95f, d * 0.7f + d2 * 0.3f) * p.a;
                        if (dens <= 0.002f) continue;
                        float k = dens * 0.45f;
                        // nearer clouds partly hide the ones behind them
                        col = col * (1.f - k * 0.7f) + p.col * (k * (0.45f + 0.5f * d2));
                    }
                    out[x] = pack(col);
                }
            }
        });
        upscale2(small_, c);
        const float ocx = w_ * 0.5f, ocy = h_ * 0.5f, f = h_ * 0.5f, u = h_ / 1080.f;
        for (const auto& s : stars_) {
            float near = 1.f - s.z;
            c.splat(ocx + s.x / s.z * f + v.shift(2 * s.z - 1), ocy + s.y / s.z * f, (0.8f + 1.6f * near) * u,
                    Rgb{220, 225, 255} * (0.2f + 0.8f * near * near));
        }
    }
};

// ---------------------------------------------------------- Ringed planet ---
class Planet : public Effect {
    struct RP { float r, a, y, b, size; };
    struct Moon { float orbit, speed, phase, size, hue, incl; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    NoiseTex tex_, neb_;
    std::vector<RP> ring_;
    std::vector<Moon> moons_;
    float spin_ = 0, ringRot_ = 0, pulse_ = -1, pulseStr_ = 0;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        tex_ = NoiseTex::make(256, 5, 301);
        neb_ = NoiseTex::make(256, 5, 302);
        ring_.clear();
        for (int i = 0; i < 11000; ++i) {
            float r = frand(1.4f, 2.5f);
            if (r > 1.92f && r < 2.0f) r += 0.12f;  // a gap like the Cassini division
            ring_.push_back({r, frand(0, kTau), frand(-0.012f, 0.012f), frand(0.4f, 1.f), frand(0.8f, 1.6f)});
        }
        moons_ = {{3.1f, 0.35f, 0.f, 0.11f, 0.3f, 0.12f}, {3.9f, 0.22f, 2.f, 0.07f, 0.7f, -0.08f}, {4.7f, 0.15f, 4.f, 0.09f, 0.5f, 0.2f}};
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            spin_ += fdt * (0.05f + 0.15f * a.mid);
            ringRot_ += fdt * (0.08f + 0.35f * a.mid + 0.3f * a.beat_env);
            if (a.beat) { pulse_ = 1.3f; pulseStr_ = a.beat_strength; }
            if (pulse_ >= 0) { pulse_ += fdt * 1.4f; if (pulse_ > 2.7f) pulse_ = -1; }
        }
        const float R = h_ * 0.2f * (1.f + 0.03f * a.bass);
        const float cx = w_ * 0.5f, cy = h_ * 0.5f;
        const float incl = 0.32f + 0.05f * std::sin(ft * 0.1f), si = std::sin(incl), ci = std::cos(incl);
        // background: nebula + stars (far behind)
        const float bg = v.shift(1.f), ns = 256.f / (h_ * 1.3f);
        Rgb nc = pal(0.65f + ft * 0.005f);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &c.px[size_t(y) * w_];
                for (int x = 0; x < w_; ++x) {
                    float bx = x - bg;
                    float n = neb_.at(bx * ns + ft * 1.2f, y * ns);
                    Rgb col = Rgb{2, 2, 6} + nc * (0.09f * smoothstep(0.5f, 1.f, n)) +
                              Rgb{220, 225, 255} * star_field(bx, float(y), 8.f * u_ + 4.f);
                    out[x] = pack(col);
                }
            }
        });
        // ring particles: z > 0 behind the planet, z < 0 in front
        auto drawRing = [&](bool behind) {
            for (const auto& p : ring_) {
                float ang = p.a + ringRot_ * 1.6f / std::pow(p.r, 1.5f);  // inner particles orbit faster
                float X = std::cos(ang) * p.r, Z = std::sin(ang) * p.r;
                float sy = cy + (Z * si + p.y) * R, depth = Z * ci;
                if ((depth > 0) != behind) continue;
                float sx = cx + X * R + v.shift(std::clamp(depth * 0.35f, -0.9f, 0.9f));
                float bv = band_lin(a, (p.r - 1.4f) / 1.1f);  // radius → frequency band
                float br = p.b * (0.35f + 1.1f * bv);
                if (pulse_ >= 0) br += std::exp(-std::pow((p.r - pulse_) / 0.06f, 2.f)) * pulseStr_ * 1.6f;
                c.splat(sx, sy, p.size * u_ * 1.6f, pal(0.08f + (p.r - 1.4f) * 0.25f) * (br * 1.6f));
            }
        };
        auto drawMoons = [&](bool behind) {
            for (const auto& m : moons_) {
                float ang = m.phase + ft * m.speed;
                float X = std::cos(ang) * m.orbit, Z = std::sin(ang) * m.orbit;
                float depth = Z * ci;
                if ((depth > 0) != behind) continue;
                float sx = cx + X * R + v.shift(std::clamp(depth * 0.25f, -0.9f, 0.9f)), sy = cy + (Z * si + m.incl * X) * R;
                float mr = m.size * R;
                Rgb mc = pal(m.hue) * 0.6f + Rgb{110, 110, 120};
                for (int yy = int(sy - mr) - 1; yy <= int(sy + mr) + 1; ++yy)
                    for (int xx = int(sx - mr) - 1; xx <= int(sx + mr) + 1; ++xx) {
                        float nx = (xx - sx) / mr, ny = (yy - sy) / mr, r2 = nx * nx + ny * ny;
                        if (r2 >= 1 || xx < 0 || yy < 0 || xx >= w_ || yy >= h_) continue;
                        float nz = std::sqrt(1 - r2);
                        float lit = std::max(0.05f, -0.6f * nx - 0.3f * ny + 0.74f * nz);
                        c.px[size_t(yy) * w_ + xx] = pack(mc * lit);
                    }
            }
        };
        drawMoons(true);
        drawRing(true);
        // the planet: banded gas giant, lit from the upper left, atmosphere rim
        const float ps = v.shift(0.f);
        const float Lx = -0.6f, Ly = -0.35f, Lz = 0.72f;
        // box around the planet *including* its atmosphere glow (exp(-(d-1)*30) fades out at d ≈ 1.16)
        const float box = R * 1.17f + 2.f, pcx = cx + ps;
        int y0 = std::max(0, int(cy - box)), y1 = std::min(h_, int(cy + box) + 1);
        const int x0 = std::max(0, int(pcx - box)), x1 = std::min(w_, int(pcx + box) + 1);
        parallel_rows(y1 - y0, [&](int r0, int r1) {
            for (int y = y0 + r0; y < y0 + r1; ++y) {
                Pixel* out = &c.px[size_t(y) * w_];
                for (int x = x0; x < x1; ++x) {
                    float nx = (x - cx - ps) / R, ny = (y - cy) / R, r2 = nx * nx + ny * ny;
                    if (r2 >= 1.f) {
                        float rim = std::exp(-(std::sqrt(r2) - 1.f) * 30.f);  // atmosphere glow outside
                        if (rim > 0.01f) {
                            Rgb o = unpack(out[x]);
                            Rgb g = pal(0.5f) * (rim * 0.5f);
                            out[x] = pack(o.r + g.r, o.g + g.g, o.b + g.b);
                        }
                        continue;
                    }
                    float nz = std::sqrt(1.f - r2);
                    float lat = std::asin(std::clamp(ny, -1.f, 1.f)), lon = std::atan2(nx, nz) + spin_;
                    float band = tex_.at(lon * 40.f, lat * 160.f + std::sin(lon * 3.f) * 4.f);
                    float stripes = 0.5f + 0.5f * std::sin(lat * 18.f + band * 4.f);
                    float lit = std::max(0.02f, nx * Lx + ny * Ly + nz * Lz);
                    Rgb col = pal(0.05f + 0.35f * stripes + 0.1f * band) * (lit * (0.75f + 0.35f * a.bass));
                    col = col + pal(0.5f) * (std::pow(1.f - nz, 3.f) * 0.6f);  // atmosphere at the limb
                    out[x] = pack(col);
                }
            }
        });
        drawRing(false);
        drawMoons(false);
    }
};

// ----------------------------------------------------------------- Aurora ---
class Aurora : public Effect {
    int w_ = 0, h_ = 0;
    float u_ = 1;
    Canvas small_;
    NoiseTex n_;
    std::vector<float> ridge_;
    float flow_ = 0, glow_ = 0;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        n_ = NoiseTex::make(256, 5, 401);
        NoiseTex m = NoiseTex::make(256, 5, 402);
        ridge_.resize(size_t(small_.w));
        for (int x = 0; x < small_.w; ++x) ridge_[size_t(x)] = 0.05f + 0.12f * m.at(x * 256.f / small_.w * 0.8f, 20.f);
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            flow_ += fdt * (0.25f + 0.9f * a.mid);
            glow_ = std::max(glow_ * std::pow(0.1f, fdt), a.beat ? 0.3f + 0.7f * a.beat_strength : 0.f);
        }
        const int W = small_.w, H = small_.h;
        const float horizon = H * 0.7f;
        const float auroraShift = v.shift(0.8f) * 0.5f, mountShift = v.shift(0.25f) * 0.5f;
        const float power = 0.45f + 1.1f * a.mid + 0.5f * glow_;
        // sky colour (incl. aurora) at a point – also used for the lake reflection
        auto sky = [&](float x, float y) {
            float vy = y / horizon;
            Rgb col = Rgb{2, 4, 14} * (1 - vy) + Rgb{8, 12, 28} * vy;
            float ax = x - auroraShift;
            for (int k = 0; k < 3; ++k) {
                float base = H * (0.34f + 0.09f * k) + H * 0.07f * std::sin(ax / W * kTau * 1.1f + flow_ * 0.7f + k * 1.7f) +
                             H * 0.05f * (n_.at(ax / W * 90.f + k * 50.f, flow_ * 8.f) - 0.5f);
                float above = base - y;
                if (above < -H * 0.02f) continue;
                float fall = std::exp(-std::max(0.f, above) / (H * (0.11f + 0.05f * k))) * smoothstep(-H * 0.02f, 0.f, above);
                float rays = n_.at(ax / W * 260.f + flow_ * 25.f * (k + 1), k * 70.f + flow_ * 3.f);
                rays = rays * rays * 1.6f;
                float spec = 0.6f + 0.8f * band_at(a, ax / W);
                float I = fall * rays * spec * power * (k == 0 ? 1.f : 0.7f);
                col = col + pal(0.30f + 0.12f * k + std::max(0.f, above) / H * 0.9f) * (I * 0.9f);
            }
            return col;
        };
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                for (int x = 0; x < W; ++x) {
                    Rgb col;
                    if (y < horizon) {
                        col = sky(float(x), float(y));
                        int mx = std::clamp(int(x - mountShift), 0, W - 1);
                        if (y > horizon - ridge_[size_t(mx)] * H) col = Rgb{3, 4, 8} + col * 0.06f;  // mountains
                    } else {
                        // lake: rippled mirror image of mountains + sky
                        float ry = 2.f * horizon - y;
                        float rip = std::sin(y * 0.9f + ft * 3.f) * (1.5f + 3.f * a.bass);
                        float rx = x + rip;
                        int mx = std::clamp(int(rx - mountShift), 0, W - 1);
                        col = (ry > horizon - ridge_[size_t(mx)] * H) ? Rgb{2, 3, 6} : sky(rx, ry) * 0.55f;
                        col = col * (0.85f - 0.4f * (y - horizon) / (H - horizon));
                    }
                    out[x] = pack(col);
                }
            }
        });
        upscale2(small_, c);
        for (int i = 0; i < 260; ++i) {  // stars (fixed positions)
            float sx = hash2(i, 1) * w_, sy = hash2(i, 2) * h_ * 0.55f;
            float tw = 0.5f + 0.5f * std::sin(ft * (1.f + hash2(i, 3) * 3.f) + i);
            c.splat(sx + v.shift(1.f), sy, 1.2f * u_, Rgb{210, 220, 255} * (0.3f * tw));
        }
    }
};

// -------------------------------------------------------------- Laser show ---
class Lasers : public Effect {
    struct Beam { float ox, oy, ex, ey, d0, d1; Rgb col; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    NoiseTex fog_;
    BeatPlanner tempo_;
    BeatMotion move_;
    int pattern_ = 0, beats_ = 0;
    float sweep_ = 0, flash_ = 0, hue_ = 0, chop_ = 0, hold_ = 0, sheet_ = 0;
    std::vector<Beam> beams_;

    // beam angle (radians, 0 = right, -π/2 = up) of beam i of K for pattern `pat` in pose `pose`
    static float poseAngle(int pat, int pose, int i, int K) {
        const float f = K > 1 ? float(i) / (K - 1) - 0.5f : 0.f;
        switch (pat) {
        case 0: {  // fan from the stage: opens, closes, leans left/right
            static const float lean[4] = {0.f, -0.4f, 0.f, 0.4f}, spread[4] = {1.5f, 0.5f, 0.9f, 0.5f};
            return -kTau / 4 + lean[pose & 3] + f * spread[pose & 3];
        }
        case 1:  // crossing fans from the corners (sign handled by the caller)
            return 0.25f + (f + 0.5f) * 0.9f + ((pose & 1) ? 0.35f : -0.15f);
        case 2:  // tunnel: steps around by half a beam spacing
            return kTau * i / K + pose * (kTau / K) * 0.5f;
        case 3:  // scanners: every beam jumps to its own new target
            return kTau / 4 + (hash2(pose * 7 + i, i * 13 + 3) - 0.5f) * 1.3f;
        default:  // laser sheet: a wide fan towards the audience, its height steps
            return -kTau / 4 + f * 2.9f;
        }
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        fog_ = NoiseTex::make(256, 5, 501);
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            tempo_.tempo(a, t);
            const float bpm = tempo_.bpm();
            move_.snap = pattern_ == 2 || pattern_ == 3 ? 0.55f : 0.f;
            move_.update(a, t, tempo_.period, bpm > 125 ? 2 : 1);  // the new pose is reached exactly on a beat
            sweep_ += fdt * (0.3f + 0.8f * a.mid);
            hue_ += fdt * 0.02f;
            flash_ = std::max(flash_ * std::pow(0.02f, fdt), a.beat ? a.beat_strength : 0.f);
            bool drop = false;
            for (int i = 0; i < a.drops_n; ++i) drop |= a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - dt < a.drop_impact[i];
            if (a.beat && ++beats_ % 16 == 0) pattern_ = (pattern_ + 1 + int(frand(0, 2.99f))) % 4;
            if (drop) { pattern_ = (pattern_ + 2) % 4; sheet_ = 1.f; }
            // bright beats (hi-hat, snare) chop the beams, a held bass keeps them on and lays a sheet
            float tone = std::clamp(a.treble / (a.bass + a.treble + 1e-3f), 0.f, 1.f);
            if (a.beat && tone > 0.55f) chop_ = 1.f;
            chop_ *= std::pow(0.004f, fdt);
            float held = 0;
            for (int i = 0; i < a.upcoming_n; ++i)
                if (std::fabs(a.upcoming_t[i] - t) < 0.15) held = std::max(held, a.upcoming_len[i]);
            for (int i = 0; i < a.upcoming_n && i < 1; ++i)
                if (a.upcoming_t[i] < t && t < a.upcoming_t[i] + a.upcoming_len[i]) held = std::max(held, a.upcoming_len[i]);
            hold_ += ((held > 0.7f ? 1.f : 0.f) - hold_) * std::min(1.f, fdt * 6.f);
            sheet_ = std::max(sheet_ * std::pow(0.25f, fdt), hold_ * 0.8f);
        }
        // --- beams of the current pattern, moving from the last pose to the next one
        const float pr = move_.progress(t);
        auto ang = [&](int pat, int i, int K) {
            float a0 = poseAngle(pat, move_.pose - 1, i, K), a1 = poseAngle(pat, move_.pose, i, K);
            if (pat == 3 || pat == 0) a0 += 0.05f * std::sin(sweep_ + i);
            return a0 + (a1 - a0) * pr;
        };
        const float chopOn = chop_ > 0.05f ? (std::fmod(ft * 14.f, 1.f) < 0.5f ? 1.f : 0.15f) : 1.f;
        const float bright = (0.6f + 0.7f * a.level + 0.8f * flash_ + 0.5f * hold_) * chopOn;
        const float L = h_ * 1.7f;
        beams_.clear();
        auto add = [&](float ox, float oy, float an, Rgb col, float d0, float d1) {
            beams_.push_back({ox, oy, ox + std::cos(an) * L, oy + std::sin(an) * L, d0, d1, col});
        };
        const int K = 12;
        switch (pattern_) {
        case 0:
            for (int i = 0; i < K; ++i) add(w_ * 0.5f, h_ * 1.02f, ang(0, i, K), pal(hue_ + (float(i) / K - 0.5f) * 0.4f) * bright, 0.4f, -0.2f);
            break;
        case 1:
            for (int side = 0; side < 2; ++side)
                for (int i = 0; i < K / 2; ++i) {
                    float an = ang(1, i, K / 2);
                    an = side ? -kTau / 4 - an : -kTau / 4 + an;
                    add(side ? w_ * 0.98f : w_ * 0.02f, h_ * 1.01f, an, pal(hue_ + side * 0.5f + i * 0.04f) * bright, 0.3f, 0.f);
                }
            break;
        case 2:
            for (int i = 0; i < K * 2; ++i) add(w_ * 0.5f, h_ * 0.5f, ang(2, i, K * 2), pal(hue_ + float(i) / (K * 2)) * bright, 1.f, -0.9f);
            break;
        default:
            for (int i = 0; i < 6; ++i) add(w_ * (0.1f + 0.16f * i), -h_ * 0.02f, ang(3, i, 6), pal(hue_ + i * 0.08f) * bright, 0.5f, -0.3f);
        }
        if (sheet_ > 0.03f) {  // laser sheet over the audience: many beams close together, the height steps on the beats
            const int S = 28;
            float lift = 0.12f * std::sin(move_.pose * 1.7f) * (1 - pr) + 0.12f * std::sin((move_.pose + 1) * 1.7f) * pr;
            for (int i = 0; i < S; ++i) {
                float an = poseAngle(4, 0, i, S);
                float x = std::cos(an), y = std::sin(an) * (0.18f + lift);
                beams_.push_back({w_ * 0.5f, h_ * 0.45f, w_ * 0.5f + x * L, h_ * 0.45f - y * L * -1.f, 0.6f, -1.f,
                                  pal(hue_ + 0.5f) * (0.55f * sheet_ * chopOn)});
            }
        }
        // --- per pixel: haze, beams with a soft halo that shows the fog's structure
        struct SB { float ox, oy, dx, dy, len; Rgb col; };
        std::vector<SB> sb;
        for (const auto& b : beams_) {
            float ox = b.ox + v.shift(b.d0), ex = b.ex + v.shift(b.d1);
            float dx = ex - ox, dy = b.ey - b.oy, l = std::sqrt(dx * dx + dy * dy);
            sb.push_back({ox, b.oy, dx / l, dy / l, l, b.col});
        }
        Rgb amb = pal(hue_) * std::min(0.16f, 0.04f + 0.06f * a.level + 0.1f * flash_);
        const float fs = 256.f / (h_ * 0.9f), bg = v.shift(0.9f);
        const float wc = 1.3f * u_ + 0.4f, wh = 16.f * u_;
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &c.px[size_t(y) * w_];
                for (int x = 0; x < w_; ++x) {
                    float f = fog_.at((x - bg) * fs + ft * 6.f, y * fs * 1.6f + ft * 2.f);
                    Rgb col = Rgb{3, 2, 6} + amb * (f * f * 2.2f);
                    for (const auto& b : sb) {
                        float vx = x - b.ox, vy = y - b.oy;
                        float along = vx * b.dx + vy * b.dy;
                        if (along < 0 || along > b.len) continue;
                        float perp = std::fabs(vx * b.dy - vy * b.dx);
                        float hw = wh * (0.4f + 1.2f * along / b.len);
                        if (perp > hw * 2.2f) continue;
                        float q = perp / hw, qc = perp / (wc * (1.f + along / b.len));
                        float fall = 1.f - 0.55f * along / b.len;
                        float k = (qc < 3.f ? std::exp(-qc * qc) * 0.9f : 0.f) + std::exp(-q * q) * (0.05f + 0.35f * f * f);
                        col = col + b.col * (k * fall);
                    }
                    out[x] = pack(col);
                }
            }
        });
        // emitters
        for (const auto& b : sb) c.splat(b.ox, b.oy, 14.f * u_, b.col * 0.5f);
    }
};

// ------------------------------------------------------------------ Ocean ---
// Moonlit sea with real wave heights (column-wise height-field ray march, so crests hide what lies
// behind them): a rolling swell that grows with the bass, and big breakers that roll in from the
// horizon and break right in front of the camera exactly on a beat – with foam and spray.
class Ocean : public Effect {
    int w_ = 0, h_ = 0;
    float u_ = 1;
    float time_ = 0, swell_ = 0.3f, glitter_ = 0, bob_ = 0;
    NoiseTex foamTex_;
    struct Front { double T, key; float s, tone, slope, len; };
    struct Spray { float x, y, vx, vy, life, max, z; };
    BeatPlanner planner_;
    std::vector<Front> fronts_;
    std::vector<Spray> spray_;
    static constexpr float kWaveSpeed = 8.f, kBreakZ = 3.2f, kFlight = 2.0f;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        fronts_.clear(); spray_.clear();
        foamTex_ = NoiseTex::make(256, 5, 707);
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        const float horizon = h_ * 0.45f, cx = w_ * 0.5f, F = h_ * 1.0f;
        if (v.primary && dt > 0) {
            time_ += fdt;
            float held = 0;
            for (auto& f : fronts_) {
                int i = BeatPlanner::find(a, f.key);
                if (i >= 0) f.len = std::max(f.len, a.upcoming_len[i]);
                if (t >= f.T && t < f.T + f.len) held = std::max(held, f.len);
                if (f.T <= t && f.T > t - dt) {  // the breaker crashes: spray along its crest, glitter
                    float yb = horizon + 0.6f * F / kBreakZ;
                    int n = int(80 + 160 * f.s * (f.tone < 0.4f ? 1.3f : 0.7f));
                    for (int k = 0; k < n; ++k)
                        spray_.push_back({frand(-0.1f, 1.1f) * w_, yb + frand(-0.04f, 0.06f) * h_, frand(-0.08f, 0.08f) * h_,
                                          -frand(0.3f, 1.0f) * h_ * (0.6f + f.s), 0, frand(0.7f, 1.3f), frand(-0.8f, -0.3f)});
                    glitter_ = std::max(glitter_, 0.4f + 0.6f * f.tone);
                }
            }
            float target = 0.35f + 0.9f * a.bass + (held > 0.4f ? 0.6f : 0.f);  // a held bass: a long heavy swell
            swell_ += (target - swell_) * std::min(1.f, fdt * 2.f);
            bob_ += fdt * (0.6f + 0.4f * swell_);
            planner_.plan(a, t, kFlight, [&](double T, float s, float len, float tone, double key) {
                fronts_.push_back({T, key, s, tone, frand(-0.18f, 0.18f), len});
            });
            fronts_.erase(std::remove_if(fronts_.begin(), fronts_.end(), [&](const Front& f) { return t > f.T + 1.5 + f.len; }), fronts_.end());
            for (auto& p : spray_) { p.life += fdt; p.x += p.vx * fdt; p.y += p.vy * fdt; p.vy += h_ * 1.4f * fdt; }
            spray_.erase(std::remove_if(spray_.begin(), spray_.end(), [](const Spray& p) { return p.life >= p.max; }), spray_.end());
            glitter_ *= std::pow(0.08f, fdt);
        }
        const float camH = 1.8f + 0.25f * swell_ * std::sin(bob_);  // the camera rides the swell
        const float mx = w_ * 0.5f + v.shift(1.f), my = h_ * 0.18f, mr = h_ * 0.06f;
        Rgb skyTop = Rgb{2, 3, 12} + pal(0.6f) * 0.03f, skyHz = pal(0.55f) * 0.18f + Rgb{10, 14, 30};
        const Rgb moonCol{255, 248, 225};
        const Rgb deep = pal(0.6f) * 0.07f + Rgb{1, 5, 12}, crestCol = pal(0.5f) * 0.22f + Rgb{10, 40, 50};
        float mdx = 0, mdy = (horizon - my) / F, mdz = 1.f;
        float ml = std::sqrt(mdx * mdx + mdy * mdy + mdz * mdz);
        mdy /= ml; mdz /= ml;
        struct Wave { float kx, kz, w, a; };
        const std::array<Wave, 5> waves = {{{0.45f, 0.35f, 0.9f, 0.32f}, {-0.35f, 0.5f, 0.8f, 0.24f}, {0.2f, 1.1f, 1.6f, 0.08f},
                                             {1.3f, 0.9f, 2.2f, 0.04f}, {-1.0f, 1.9f, 2.8f, 0.025f}}};
        // fine ripples of a light breeze: only tilt the normals (the old look of the sea)
        const std::array<Wave, 5> ripples = {{{0.9f, 0.6f, 1.3f, 0.10f}, {-0.7f, 0.9f, 1.1f, 0.08f}, {0.3f, 1.7f, 2.0f, 0.04f},
                                              {1.9f, 1.2f, 2.6f, 0.025f}, {-1.4f, 2.6f, 3.1f, 0.018f}}};
        const float amp = swell_, tt = time_;
        // breakers for this frame: crest distance, height, width
        struct FW { float zc, A, wdt, slope, foam; };
        std::vector<FW> fw;
        for (const auto& f : fronts_) {
            float tau = float(f.T - t);
            float zc = kBreakZ + kWaveSpeed * tau;
            if (zc > 40.f || zc < -2.f) continue;
            float A = (0.3f + 0.6f * f.s) * (f.tone < 0.4f ? 1.2f : 0.6f) * std::min(1.f, (40.f - zc) / 10.f);
            A *= 1.f + 0.5f * (1.f - smoothstep(kBreakZ, 12.f, zc));  // shoaling: grows as it comes close
            if (tau < 0) A *= std::max(0.f, 1.f + tau / 0.9f);  // broken: collapses
            float foam = (1.f - smoothstep(kBreakZ + 1.f, 10.f, zc)) * (tau < 0 ? std::max(0.f, 1.f + tau / 1.2f) : 1.f);
            fw.push_back({zc, A, 1.1f + std::min(f.len, 1.5f) * 2.f, f.slope, foam});
        }
        auto height = [&](float X, float z, float& gx, float& gz, float& foam, bool detail) {
            float H = 0;
            gx = gz = 0;
            foam = 0;
            if (detail)
                for (const auto& wv : ripples) {
                    float c0 = std::cos(wv.kx * X + wv.kz * z - wv.w * tt) * wv.a * (0.6f + 0.5f * amp);
                    gx += c0 * wv.kx;
                    gz += c0 * wv.kz;
                }
            for (const auto& wv : waves) {
                float ph = wv.kx * X + wv.kz * z - wv.w * tt;
                float A = wv.a * amp;
                H += std::sin(ph) * A;
                float c0 = std::cos(ph) * A;
                gx += c0 * wv.kx;
                gz += c0 * wv.kz;
            }
            for (const auto& f : fw) {
                float q = (z + X * f.slope - f.zc) / f.wdt;
                if (q < -2.5f || q > 3.f) continue;
                float qs = q < 0 ? q * 1.9f : q;  // steep face towards the camera, long back
                float e = std::exp(-qs * qs) * f.A;
                H += e;
                float dh = e * (-2.f * qs * (q < 0 ? 1.9f : 1.f) / f.wdt);
                gz += dh;
                gx += dh * f.slope;
                if (detail && f.foam > 0 && qs > -0.35f && qs < 0.6f) {  // white water only along the breaking edge
                    float n = foamTex_.at(X * 22.f + tt * 6.f, z * 22.f) * 0.65f + foamTex_.at(X * 55.f - tt * 9.f, z * 55.f + 40.f) * 0.35f;
                    foam = std::max(foam, f.foam * std::exp(-qs * qs * 5.f) * smoothstep(0.42f, 0.75f, n) * std::min(1.f, f.A * 1.3f));
                }
            }
            return H;
        };
        // --- sky
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &c.px[size_t(y) * w_];
                float vy = std::min(1.f, float(y) / horizon);
                Rgb sky = skyTop * (1 - vy * vy) + skyHz * (vy * vy);
                for (int x = 0; x < w_; ++x) {
                    Rgb col = sky;
                    if (y < horizon) {
                        float dx = x - mx, dy = y - my, d = std::sqrt(dx * dx + dy * dy);
                        col = col + moonCol * (0.25f * std::exp(-(d - mr) / (h_ * 0.06f)) * (d > mr ? 1.f : 0.f)) +
                              Rgb{220, 225, 255} * star_field(x - v.shift(1.f), float(y), 9.f * u_ + 4.f, 0.05f) * (1 - vy);
                        if (d < mr) col = moonCol * (0.9f + 0.1f * (1.f - d / mr));
                    }
                    out[x] = pack(col);
                }
            }
        });
        // --- sea: every column marches from the camera to the horizon; nearer crests cover farther water
        const float glit = glitter_;
        auto shade = [&](float X, float z) {  // full detail colour of the water at (X, z)
            float gx, gz, foam;
            float H = height(X, z, gx, gz, foam, true);
            float nx = -gx, ny = 1.f, nz = -gz;
            float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
            nx /= nl; ny /= nl; nz /= nl;
            float vx = X, vy = H - camH, vz = z;
            float vl = std::sqrt(vx * vx + vy * vy + vz * vz);
            vx /= vl; vy /= vl; vz /= vl;
            float dn = vx * nx + vy * ny + vz * nz;
            float rx = vx - 2 * dn * nx, ry = vy - 2 * dn * ny, rz = vz - 2 * dn * nz;
            float fres = 0.04f + 0.96f * std::pow(1.f - std::max(0.f, -dn), 5.f);
            float spec = std::pow(std::max(0.f, rx * mdx + ry * mdy + rz * mdz), 180.f);
            Rgb skyR = skyHz * (1.f - std::max(0.f, ry) * 0.5f);
            float lift = std::clamp(H / (0.8f + amp), 0.f, 1.f);  // high water glows a little (light through the crest)
            Rgb col = deep * (1 - fres) + skyR * fres + crestCol * (lift * lift * 0.6f) + moonCol * (spec * (3.5f + 8.f * glit)) +
                      pal(0.55f) * (0.05f * std::max(0.f, ny - 0.9f) * a.treble) + Rgb{190, 202, 222} * (foam * 0.8f);
            float fogk = std::exp(-z / 55.f);
            return pack(col * fogk + skyHz * (1 - fogk));
        };
        parallel_rows(w_, [&](int x0, int x1) {
            for (int x = x0; x < x1; ++x) {
                int top = h_;  // rows [top, h) are painted
                float zPrev = 0.9f, syPrev = float(h_);
                for (float z = 0.9f; z < 80.f && top > 0; z += 0.015f + z * 0.006f) {
                    float sh = v.shift(std::clamp(1.f - 4.f / z, -0.7f, 1.f));
                    float X = (x + 0.5f - cx - sh) * z / F;
                    float gx, gz, foam;
                    float H = height(X, z, gx, gz, foam, false);
                    float sy = horizon + (camH - H) * F / z;
                    int iy = std::max(0, int(sy));
                    if (iy < top) {
                        // every pixel gets its own distance (between the two samples) and full detail
                        for (int y = iy; y < top; ++y) {
                            float f = syPrev > sy ? std::clamp((y + 0.5f - sy) / (syPrev - sy), 0.f, 1.f) : 0.f;
                            float zz = z + (zPrev - z) * f;
                            float XX = (x + 0.5f - cx - sh) * zz / F;
                            c.px[size_t(y) * w_ + x] = shade(XX, zz);
                        }
                        top = iy;
                    }
                    zPrev = z;
                    syPrev = sy;
                }
            }
        });
        for (const auto& p : spray_) {  // spray of the breakers, flying out of the screen
            float k = 1.f - p.life / p.max;
            c.splat(p.x + v.shift(p.z), p.y, (1.5f + 3.f * k) * u_ + 0.5f, Rgb{195, 208, 232} * (0.65f * k));
        }
        (void)ft;
    }
};

// ------------------------------------------------------------ Kaleidoscope ---
// Mirrors another effect into a rotating mandala; the source effect changes every 20 s,
// the number of mirror segments jumps on strong beats.
class Kaleido : public Effect {
    int w_ = 0, h_ = 0;
    std::unique_ptr<Effect> inner_;
    std::string innerId_;
    Canvas innerC_[2];
    int seg_ = 8;
    double next_ = -1;
    float rot_ = 0;
    static constexpr const char* kSources[] = {"neonring", "plasma", "fireworks", "dreamwave", "galaxy", "hyperspace", "fire", "tunnel"};

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h;
        innerC_[0].resize(w, h);
        innerC_[1].resize(w, h);
        if (inner_) inner_->resize(w, h);
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        if (v.primary && (!inner_ || t >= next_)) {
            std::string id;
            do id = kSources[int(frand(0, 7.999f))];
            while (id == innerId_);
            if (const EffectInfo* e = find_effect(id)) {
                inner_ = e->create();
                inner_->resize(w_, h_);
                innerId_ = id;
                innerC_[0].clear();
                innerC_[1].clear();
            }
            next_ = t + 20;
        }
        if (v.primary && dt > 0) {
            rot_ += float(dt) * (0.08f + 0.4f * a.mid);
            if (a.beat && a.beat_strength > 0.8f && frand() < 0.5f) seg_ = std::array<int, 4>{6, 8, 10, 12}[size_t(frand(0, 3.999f))];
        }
        Canvas& src = innerC_[v.index];
        inner_->render(src, a, pal, t, dt, v);
        const float cx = w_ * 0.5f + v.shift(-0.2f), cy = h_ * 0.5f;
        const float segA = kTau / seg_, zoom = 0.75f;
        const float scx = w_ * 0.5f, scy = h_ * 0.5f;
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &c.px[size_t(y) * w_];
                float dy = y - cy;
                for (int x = 0; x < w_; ++x) {
                    float dx = x - cx;
                    float r = std::sqrt(dx * dx + dy * dy) * zoom;
                    float ang = std::atan2(dy, dx) - rot_;
                    ang = std::fmod(ang, segA);
                    if (ang < 0) ang += segA;
                    if (ang > segA * 0.5f) ang = segA - ang;  // mirror inside every segment
                    ang -= kTau / 4;                           // sample the upper middle of the source
                    out[x] = src.sample(scx + std::cos(ang) * r, scy + std::sin(ang) * r);
                }
            }
        });
    }
};

}  // namespace

std::unique_ptr<Effect> make_nebula() { return std::make_unique<Nebula>(); }
std::unique_ptr<Effect> make_planet() { return std::make_unique<Planet>(); }
std::unique_ptr<Effect> make_aurora() { return std::make_unique<Aurora>(); }
std::unique_ptr<Effect> make_lasers() { return std::make_unique<Lasers>(); }
std::unique_ptr<Effect> make_ocean() { return std::make_unique<Ocean>(); }
std::unique_ptr<Effect> make_kaleido() { return std::make_unique<Kaleido>(); }

}  // namespace visualtv::viz::fx
