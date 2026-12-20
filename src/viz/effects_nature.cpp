// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Nature scenes: coral reef, firefly meadow, volcano, desert night.
#include "viz/fxutil.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace visualtv::viz::fx {

namespace {

Rgb mix(const Rgb& a, const Rgb& b, float k) { return a * (1 - k) + b * k; }

// ------------------------------------------------------------------- Reef ---
// Under water: light shafts from the surface, caustics on the sand, a reef whose corals grow with the
// spectrum and glow at the tips, a fish school that scatters on the beat, pulsing jellyfish, bubbles.
class Reef : public Effect {
    struct Fish { float x, y, z, vx, vy, ox, oy, size, hue; };
    struct Jelly { float x, y, z, vy, size, hue, ph; };
    struct Bubble { float x, y, z, r, ph; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    Canvas small_;
    NoiseTex n_, c_;
    std::vector<Fish> fish_;
    std::vector<Jelly> jel_;
    std::vector<Bubble> bub_;
    std::vector<float> coral_;  // coral height per small column (follows the spectrum)
    float rays_ = 0, swim_ = 0, burst_ = 0;

    void bubble(float x, float y) { bub_.push_back({x, y, frand(-0.4f, 0.8f), frand(2.f, 7.f) * u_, frand(0, kTau)}); }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        n_ = NoiseTex::make(256, 4, 701);
        c_ = NoiseTex::make(256, 3, 702);
        coral_.assign(size_t(small_.w), 0.f);
        fish_.clear();
        for (int i = 0; i < 110; ++i) {
            float ang = frand(0, kTau), r = std::sqrt(frand(0, 1));
            fish_.push_back({w * 0.5f, h * 0.45f, frand(-0.3f, 0.9f), 0, 0, std::cos(ang) * r * w * 0.13f,
                             std::sin(ang) * r * h * 0.09f, frand(15.f, 24.f) * u_, frand(0.f, 0.25f)});
        }
        jel_ = {{w * 0.18f, h * 0.35f, 0.5f, 0, 55 * u_, 0.55f, 0}, {w * 0.8f, h * 0.55f, 0.1f, 0, 75 * u_, 0.75f, 2},
                {w * 0.62f, h * 0.2f, 0.8f, 0, 40 * u_, 0.65f, 4}};
        bub_.clear();
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            const bool drop = drop_now(a, t, dt);
            rays_ = std::max(rays_ * std::pow(0.15f, fdt), a.beat ? 0.4f + 0.6f * a.beat_strength : 0.f);
            burst_ = std::max(burst_ * std::pow(0.3f, fdt), drop ? 1.f : 0.f);
            swim_ += fdt * (0.25f + 0.5f * a.mid);
            // the school follows a slow figure of eight; a beat makes every fish dart away from its centre
            const float tx = w_ * (0.5f + 0.28f * std::sin(swim_ * 0.7f)), ty = h_ * (0.45f + 0.12f * std::sin(swim_ * 1.4f));
            for (auto& f : fish_) {
                float spread = 1.f + 0.8f * burst_;
                float dx = tx + f.ox * spread - f.x, dy = ty + f.oy * spread - f.y;
                f.vx += dx * 4.f * fdt; f.vy += dy * 4.f * fdt;
                if (a.beat) {
                    float ax = f.x - tx, ay = f.y - ty, l = std::sqrt(ax * ax + ay * ay) + 1.f;
                    float kick = (110.f + 240.f * a.beat_strength + 500.f * burst_) * u_;
                    f.vx += ax / l * kick; f.vy += ay / l * kick;
                }
                float damp = std::pow(0.25f, fdt);
                f.vx *= damp; f.vy *= damp;
                f.x += f.vx * fdt; f.y += f.vy * fdt;
            }
            for (auto& j : jel_) {  // contract on the beat = push upwards, then sink slowly
                if (a.beat) j.vy = -j.size * (1.2f + 2.0f * a.beat_strength);
                j.vy += j.size * 1.1f * fdt;
                j.vy = std::min(j.vy, j.size * 0.35f);
                j.y += j.vy * fdt;
                j.x += std::sin(ft * 0.3f + j.ph) * 12.f * u_ * fdt;
                if (j.y < -j.size * 2.5f) { j.y = h_ * 0.75f; j.x = frand(0.1f, 0.9f) * w_; }  // drifted out at the top
                if (j.y > h_ * 0.72f) { j.y = h_ * 0.72f; j.vy = std::min(j.vy, 0.f); }  // never sinks into the reef
            }
            float rate = (3.f + 30.f * a.treble + 50.f * a.beat_env) * fdt;
            while (rate > 0) {
                if (frand() < rate) bubble(frand(0, 1) * w_, h_ * frand(0.85f, 1.02f));
                rate -= 1.f;
            }
            if (drop) for (int i = 0; i < 140; ++i) bubble(w_ * (0.3f + 0.4f * frand()), h_ * frand(0.7f, 1.0f));
            for (auto& b : bub_) {
                b.y -= (50.f + b.r * 9.f) * u_ * fdt * (1.f + burst_);
                b.x += std::sin(ft * 3.f + b.ph) * 18.f * u_ * fdt;
            }
            bub_.erase(std::remove_if(bub_.begin(), bub_.end(), [](const Bubble& b) { return b.y < -10; }), bub_.end());
            for (int x = 0; x < small_.w; ++x) {
                float target = 0.04f + 0.2f * band_at(a, float(x) / small_.w) * (0.55f + 0.45f * n_.at(x * 0.9f, 3.f));
                coral_[size_t(x)] += (target - coral_[size_t(x)]) * std::min(1.f, fdt * 6.f);
            }
        }

        // --- water, light shafts, sand with caustics, reef (half resolution)
        // The shafts come down slanted from the surface; the same shaft pattern also lights whatever it hits
        // (corals, sand), so the reef is patchy-bright where a shaft lands and dim blue in between.
        const int W = small_.w, H = small_.h;
        const Rgb deep = Rgb{2, 10, 26} + pal(0.55f) * 0.04f, surf = Rgb{18, 70, 105} + pal(0.55f) * 0.12f;
        const Rgb sun = mix(Rgb{255, 245, 215}, pal(0.15f), 0.15f);
        const float bgs = v.shift(1.f) * 0.5f, rs = v.shift(0.45f) * 0.5f, fs = v.shift(0.8f) * 0.5f;
        const float light = 0.7f + 0.6f * a.mid + 0.9f * rays_ + 0.6f * burst_;
        // natural coral colours, nudged a little toward the palette
        static const Rgb kCoral[8] = {{255, 110, 60}, {240, 70, 140}, {255, 200, 60}, {150, 80, 220},
                                      {230, 50, 60},  {60, 200, 190}, {255, 150, 170}, {120, 220, 90}};
        Rgb coralCol[8];
        for (int i = 0; i < 8; ++i) coralCol[i] = mix(kCoral[i], pal(i / 8.f), 0.25f);
        auto shaft = [&](float sx, float y) {  // 0..1: how much sunlight reaches (sx, y) through the shafts
            const float sl = sx + y * 0.35f;
            const float r1 = n_.at(sl * 0.35f, ft * 1.5f), r2 = n_.at(sl * 1.1f + 50.f, ft * 2.5f + 7.f);
            return smoothstep(0.5f, 0.66f, r1) * (0.6f + 0.4f * smoothstep(0.4f, 0.6f, r2));
        };
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                const float vy = float(y) / H;
                const float att = std::exp(-vy * 1.1f);  // sunlight left at this depth
                for (int x = 0; x < W; ++x) {
                    const float bx = x - bgs;
                    Rgb col = mix(surf, deep, std::pow(vy, 0.7f));
                    // volumetric shafts in the water
                    const float sh = shaft(bx, float(y));
                    col = col + sun * (sh * (0.25f + 0.75f * att) * 0.42f * light);
                    if (vy < 0.05f) col = col + Rgb{140, 210, 235} * ((0.05f - vy) * 9.f * (0.5f + 0.5f * n_.at(bx * 0.3f + ft * 4.f, 9.f)));
                    // distant reef silhouette in the haze
                    const float fx = x - fs;
                    const float farTop = H * (0.8f - 0.09f * n_.at(fx * 0.25f, 120.f) - 0.04f * n_.at(fx * 1.2f, 130.f));
                    if (y >= farTop) col = mix(col, Rgb{10, 40, 62} + sun * (0.08f * sh * light), 0.75f);

                    const float rx = x - rs;
                    const int ci = std::clamp(int(rx), 0, W - 1);
                    const float floorY = H * (0.88f + 0.025f * std::sin(rx * 0.01f));
                    // reef: a static rock mound with round coral heads, plus fingers whose height follows the spectrum
                    const float base = H * (0.035f + 0.07f * n_.at(rx * 0.3f, 20.f) + 0.03f * smoothstep(0.4f, 0.9f, n_.at(rx * 1.1f, 25.f)));
                    const float finger = smoothstep(0.25f, 0.8f, n_.at(rx * 1.6f, 40.f)) * 1.7f + 0.25f * n_.at(rx * 6.f, 60.f) + 0.1f;
                    const float reefTop = floorY - base - coral_[size_t(ci)] * H * finger;
                    auto ridge = [](float n) { return 1.f - std::fabs(n * 2.f - 1.f); };
                    const float c1 = ridge(c_.at(rx * 0.22f + ft * 1.6f, y * 0.55f + ft * 0.9f));
                    const float c2 = ridge(c_.at(rx * 0.22f - ft * 1.1f + 70.f, y * 0.55f - ft * 1.3f + 30.f));
                    const float caust = std::pow(std::max(c1, c2), 9.f);
                    const float lit = shaft(rx, float(y)) * light;
                    if (y >= floorY) {  // sand: caustic net, brighter where a shaft lands
                        const Rgb sand = Rgb{150, 140, 112} * (0.22f + 0.2f * (1 - vy) + 0.5f * lit) + sun * (caust * (0.25f + 0.5f * a.treble + 0.5f * rays_) * (0.4f + lit));
                        col = sand;
                    } else if (y >= reefTop) {
                        // which coral: patches along the reef, finer specks (sponges) inside
                        const float d = (y - reefTop) / (H * 0.035f);              // depth below the top surface
                        const float onFinger = float(y) < floorY - base;           // part of a spectrum finger
                        // coral heads: Voronoi cells (tall ones on the fingers), each its own colour, rounded
                        // by shading toward the cell edge so the reef reads as a cluster of separate corals
                        const float gs = onFinger ? 7.f : 13.f, gy = onFinger ? 0.35f : 1.f;
                        const float qx = rx / gs, qy = y * gy / gs;
                        const int ix = int(std::floor(qx)), iy = int(std::floor(qy));
                        float d1 = 9.f, d2 = 9.f;
                        int best = 0;
                        for (int oy = -1; oy <= 1; ++oy)
                            for (int ox = -1; ox <= 1; ++ox) {
                                const int cx = ix + ox, cy = iy + oy + (onFinger ? 500 : 0);
                                const float px = cx + hash2(cx, cy) - qx, py = (iy + oy) + hash2(cy, cx + 77) - qy;
                                const float dd = px * px + py * py;
                                if (dd < d1) { d2 = d1; d1 = dd; best = int(hash2(cx * 3 + 1, cy * 5 + 2) * 8.f) & 7; }
                                else if (dd < d2) d2 = dd;
                            }
                        Rgb cc = coralCol[best];
                        const float edge = std::sqrt(d2) - std::sqrt(d1);  // 0 on the border between two corals
                        const float polyp = (0.75f + 0.25f * n_.at(rx * 9.f, y * 9.f)) * (0.55f + 0.45f * smoothstep(0.f, 0.15f, edge)) *
                                            (1.15f - 0.45f * d1);
                        if (!onFinger) cc = mix(cc, Rgb{120, 95, 90}, 0.3f);     // rock base is a bit more muted
                        // lighting: blue ambient + sunlight from the shafts, strongest on the top surface,
                        // self-shadowed further down; caustics ripple over the lit parts
                        const float top = 0.35f + 0.65f * std::exp(-d);
                        const float sunAmt = (0.32f + 1.5f * lit) * top + caust * (0.3f + lit) * 0.7f;
                        col = Rgb{6, 18, 32} * polyp + cc * (polyp * sunAmt * 0.8f);
                        // absorption: in the shade the reds fade toward blue, in the sun the colours stay
                        const float shade = 1.f - std::min(1.f, lit * 1.5f);
                        col = mix(col, Rgb{col.r * 0.6f, col.g * 0.9f, col.b + 8.f}, 0.45f * shade);
                        // bioluminescent tips on the fingers, glowing with their band
                        if (onFinger) {
                            const float tip = std::exp(-(y - reefTop) / (H * 0.012f));
                            col = col + pal(0.08f + 0.5f * float(ci) / W) * (tip * coral_[size_t(ci)] * 6.f);
                        }
                    }
                    out[x] = pack(col);
                }
            }
        });
        upscale2(small_, c);

        // --- jellyfish (behind the fish if far away)
        auto drawJelly = [&](const Jelly& j) {
            const float pulse = a.beat_env;
            const float bw = j.size * (1.f - 0.2f * pulse), bh = j.size * (0.7f + 0.2f * pulse);
            const float jx = j.x + v.shift(j.z), jy = j.y;
            Rgb col = pal(j.hue) * (0.35f + 0.5f * a.bass) + sun * (0.25f * shaft(j.x * 0.5f, j.y * 0.5f) * light);
            float poly[2 * 14];
            for (int i = 0; i < 14; ++i) {
                float an = kTau * 0.5f * i / 13.f;
                poly[i * 2] = jx - std::cos(an) * bw;
                poly[i * 2 + 1] = jy - std::sin(an) * bh + (i == 0 || i == 13 ? bh * 0.12f : 0);
            }
            c.fill_poly(poly, 14, col, 0.45f, true);
            c.splat(jx, jy - bh * 0.4f, bw * 0.9f, col * 0.25f);
            for (int k = 0; k < 6; ++k) {  // tentacles, waving
                float px = jx - bw * 0.8f + bw * 1.6f * k / 5.f, py = jy;
                for (int s = 1; s <= 8; ++s) {
                    float nx = jx - bw * 0.8f + bw * 1.6f * k / 5.f + std::sin(ft * 2.f + s * 0.6f + k + j.ph) * bw * 0.12f * s / 4.f;
                    float ny = jy + s * j.size * 0.22f * (1.f + 0.3f * pulse);
                    c.line(px, py, nx, ny, 1.1f * u_, col * (0.5f * (1.f - s / 9.f)));
                    px = nx; py = ny;
                }
            }
        };
        for (auto& j : jel_) if (j.z > 0.3f) drawJelly(j);

        // --- fish: body + tail, tinted by depth into the water colour
        std::vector<const Fish*> order;
        for (auto& f : fish_) order.push_back(&f);
        std::sort(order.begin(), order.end(), [](const Fish* p, const Fish* q) { return p->z > q->z; });
        for (const Fish* f : order) {
            float sp = std::sqrt(f->vx * f->vx + f->vy * f->vy) + 1e-3f;
            float dxn = sp > 5.f ? f->vx / sp : 1.f, dyn = sp > 5.f ? f->vy / sp : 0.f;
            float s = f->size * (1.f - 0.45f * f->z);
            float fx = f->x + v.shift(f->z), fy = f->y;
            float wag = std::sin(ft * (8.f + sp * 0.02f) + f->ox) * 0.35f;
            const float fl = shaft(f->x * 0.5f, f->y * 0.5f) * light;  // fish flash silver when they cross a shaft
            Rgb col = mix(pal(f->hue + 0.05f) * (0.8f + 0.6f * a.mid), deep, std::clamp(f->z * 0.6f + 0.1f, 0.f, 0.7f) * (1.f - 0.6f * std::min(1.f, fl)));
            col = col + sun * (0.35f * fl);
            float body[2 * 10];
            for (int i = 0; i < 10; ++i) {  // ellipse along the swimming direction
                float an = kTau * i / 10.f, ex = std::cos(an) * s, ey = std::sin(an) * s * 0.38f;
                body[i * 2] = fx + ex * dxn - ey * dyn;
                body[i * 2 + 1] = fy + ex * dyn + ey * dxn;
            }
            c.fill_poly(body, 10, col, 0.9f);
            float bx = fx - dxn * s * 0.9f, by = fy - dyn * s * 0.9f;
            float px = -dyn, py = dxn;
            float tail[6] = {bx, by, bx - dxn * s * 0.7f + px * s * (0.45f + wag), by - dyn * s * 0.7f + py * s * (0.45f + wag),
                             bx - dxn * s * 0.7f - px * s * (0.45f - wag), by - dyn * s * 0.7f - py * s * (0.45f - wag)};
            c.fill_poly(tail, 3, col * 0.8f, 0.9f);
        }
        for (auto& j : jel_) if (j.z <= 0.3f) drawJelly(j);

        // --- bubbles: thin ring + highlight
        for (const auto& b : bub_) {
            float bx = b.x + v.shift(b.z);
            c.circle(bx, b.y, b.r, std::max(0.8f, 0.9f * u_), Rgb{170, 220, 240} * 0.45f);
            c.splat(bx - b.r * 0.35f, b.y - b.r * 0.35f, std::max(1.f, b.r * 0.35f), Rgb{230, 250, 255} * 0.5f);
        }
    }
};

// -------------------------------------------------------------- Fireflies ---
// A summer night over a meadow: treeline, mist and hundreds of fireflies. On the beat the ones "tuned" to
// that beat's tone light up together; quiet parts let them drift and blink on their own; a drop lights all.
class Fireflies : public Effect {
    struct Fly { float x, y, z, ang, speed, blink, band, hue; };
    struct Blade { float x, h, lean, ph, w; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    Canvas small_;
    NoiseTex n_;
    std::vector<Fly> flies_;
    std::vector<Blade> far_, near_;
    float glow_ = 0, gust_ = 0;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        n_ = NoiseTex::make(256, 5, 801);
        flies_.clear();
        for (int i = 0; i < 280; ++i)
            flies_.push_back({frand(0, 1) * w, h * frand(0.5f, 0.95f), frand(0, 1), frand(0, kTau), frand(15.f, 45.f) * u_,
                              0, frand(0, 1), frand(0.1f, 0.3f)});
        far_.clear(); near_.clear();
        for (int i = 0; i < 420; ++i) far_.push_back({frand(-0.02f, 1.02f) * w, h * frand(0.06f, 0.14f), frand(-0.3f, 0.3f), frand(0, kTau), frand(3.f, 6.f) * u_});
        for (int i = 0; i < 230; ++i) near_.push_back({frand(-0.02f, 1.02f) * w, h * frand(0.12f, 0.32f), frand(-0.35f, 0.35f), frand(0, kTau), frand(6.f, 12.f) * u_});
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            const bool drop = drop_now(a, t, dt);
            const float tone = std::clamp(a.treble / (a.bass + a.treble + 1e-3f), 0.f, 1.f);
            gust_ = std::max(gust_ * std::pow(0.3f, fdt), a.beat ? 0.3f + 0.7f * a.beat_strength : 0.f);
            float lit = 0;
            for (auto& f : flies_) {
                f.ang += (n_.at(f.x * 0.05f + ft * 3.f, f.y * 0.05f) - 0.5f) * 6.f * fdt;
                f.x += std::cos(f.ang) * f.speed * fdt;
                f.y += std::sin(f.ang) * f.speed * 0.5f * fdt;
                if (f.y < h_ * 0.42f) f.ang = std::abs(f.ang);  // stay over the meadow
                if (f.y > h_ * 0.97f) f.ang = -std::abs(f.ang);
                if (f.x < -20) f.x += w_ + 40;
                if (f.x > w_ + 20) f.x -= w_ + 40;
                f.blink *= std::pow(0.03f, fdt);
                if (frand() < 0.12f * fdt) f.blink = std::max(f.blink, frand(0.4f, 0.8f));  // on their own
                if (a.beat && std::fabs(f.band - tone) < 0.35f && frand() < 0.5f + 0.5f * a.beat_strength) f.blink = 1.f;
                if (drop) { f.blink = 1.2f; f.ang = -kTau / 4 + frand(-0.6f, 0.6f); }
                lit += f.blink;
            }
            glow_ = lit / flies_.size();
        }

        // --- sky, stars, moon halo, treeline, mist, meadow (half resolution)
        const int W = small_.w, H = small_.h;
        const float bgs = v.shift(1.f) * 0.5f, ts = v.shift(0.7f) * 0.5f;
        const Rgb flyCol = Rgb{190, 255, 90} * 0.55f + pal(0.2f) * 0.45f;
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                const float vy = float(y) / H;
                for (int x = 0; x < W; ++x) {
                    const float bx = x - bgs, tx = x - ts;
                    Rgb col = mix(Rgb{3, 4, 16}, Rgb{22, 30, 48} + pal(0.6f) * 0.06f, vy / 0.6f);
                    col = col + Rgb{210, 220, 255} * star_field(bx, float(y), 7.f, 0.05f) * (1.f - vy / 0.55f);
                    const float tree = H * (0.5f + 0.035f * n_.at(tx * 0.25f, 5.f) + 0.03f * (n_.at(tx * 1.6f, 9.f) - 0.5f));
                    const float meadow = H * 0.66f;
                    if (y > tree) col = Rgb{2, 4, 5} + col * 0.05f;
                    if (y > meadow) col = mix(Rgb{3, 7, 6}, Rgb{1, 3, 2}, (vy - 0.66f) / 0.34f);
                    // mist over the meadow, lit by the fireflies
                    float m = smoothstep(0.55f, 0.66f, vy) * (1.f - smoothstep(0.75f, 0.95f, vy));
                    if (m > 0) {
                        float d = n_.at(tx * 0.4f + ft * 3.f, y * 1.4f);
                        col = col + (Rgb{40, 50, 60} + flyCol * (0.6f * glow_)) * (m * smoothstep(0.4f, 0.8f, d) * 0.5f);
                    }
                    out[x] = pack(col);
                }
            }
        });
        upscale2(small_, c);
        // moon
        const float mx = w_ * 0.8f + v.shift(1.f), my = h_ * 0.16f;
        c.splat(mx, my, h_ * 0.16f, Rgb{60, 70, 90} * 0.25f);
        c.splat(mx, my, h_ * 0.035f, Rgb{235, 235, 215});

        auto drawFlies = [&](bool farOnes) {
            for (const auto& f : flies_) {
                if ((f.z > 0.5f) != farOnes) continue;
                const float s = 1.3f - f.z * 0.7f, br = 0.12f + f.blink;
                const float fx = f.x + v.shift(f.z * 1.4f - 0.5f);
                Rgb col = mix(flyCol, pal(f.hue), 0.3f);
                c.splat(fx, f.y, (14.f + 34.f * f.blink) * u_ * s, col * (0.3f * br));
                c.splat(fx, f.y, 3.4f * u_ * s, col * (1.8f * br) + Rgb{60, 60, 30} * f.blink);
            }
        };
        auto drawGrass = [&](const std::vector<Blade>& bl, float base, float depth, const Rgb& col) {
            const float sh = v.shift(depth);
            for (const auto& b : bl) {
                float sway = b.lean + std::sin(ft * 1.3f + b.ph + b.x * 0.004f) * (0.08f + 0.2f * a.mid) + gust_ * 0.25f;
                float x0 = b.x + sh, tipX = x0 + sway * b.h, tipY = base - b.h;
                float mX = x0 + sway * b.h * 0.35f, mY = base - b.h * 0.55f;
                float poly[10] = {x0 - b.w, base, x0 + b.w, base, mX + b.w * 0.5f, mY, tipX, tipY, mX - b.w * 0.5f, mY};
                c.fill_poly(poly, 5, col + flyCol * (0.05f * glow_), 1.f);
            }
        };
        drawFlies(true);
        drawGrass(far_, h_ * 0.86f, 0.3f, Rgb{4, 10, 7});
        drawFlies(false);
        drawGrass(near_, h_ * 1.02f, -0.3f, Rgb{2, 5, 3});
    }
};

// ----------------------------------------------------------------- Volcano ---
// A volcano at night, close up: lava rivers with a dark crust and glowing cracks creep down the flanks with
// the bass, a lava fountain plays with the music (beats throw bursts), the ash column above is lit red from
// below; a build-up makes the crater glow and the ground tremble, a drop is a full eruption with a shock wave.
class Volcano : public Effect {
    struct Blob { float x, y, vx, vy, temp, size; bool ember; };
    struct Bolt { std::vector<float> pts; float life; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    Canvas small_;
    NoiseTex n_;
    std::vector<float> flank_, ridge_, front_;   // outlines per small column (small y)
    std::vector<float> lava_, along_, halo_;     // lava rivers: coverage, distance from the crater (0…1), glow
    std::vector<Blob> blobs_;
    std::vector<Bolt> bolts_;
    float glow_ = 0.3f, plume_ = 0.4f, flow_ = 0, flash_ = 0, shock_ = -1, shake_ = 0, fount_ = 0.3f, emit_ = 0;

    // lava colour by temperature 0 (cold crust) … 1 (white hot); the palette tints the middle
    static Rgb heat(float t, const Palette& pal) {
        t = std::clamp(t, 0.f, 1.2f);
        Rgb phys = t < 0.3f ? Rgb{110, 12, 2} * (t / 0.3f)
                 : t < 0.6f ? mix(Rgb{110, 12, 2}, Rgb{235, 70, 8}, (t - 0.3f) / 0.3f)
                 : t < 0.85f ? mix(Rgb{235, 70, 8}, Rgb{255, 170, 40}, (t - 0.6f) / 0.25f)
                             : mix(Rgb{255, 170, 40}, Rgb{255, 245, 200}, std::min(1.f, (t - 0.85f) / 0.25f));
        const float tint = 0.22f * (1.f - smoothstep(0.55f, 0.9f, t));
        return mix(phys, pal(0.02f + 0.1f * t) * std::min(1.f, t / 0.4f), tint);
    }
    void zigzag(std::vector<float>& pts, float x0, float y0, float x1, float y1, float jit, int depth) {
        if (!depth) { pts.push_back(x1); pts.push_back(y1); return; }
        float mx = (x0 + x1) * 0.5f + frand(-jit, jit), my = (y0 + y1) * 0.5f + frand(-jit, jit) * 0.5f;
        zigzag(pts, x0, y0, mx, my, jit * 0.55f, depth - 1);
        zigzag(pts, mx, my, x1, y1, jit * 0.55f, depth - 1);
    }
    static void blur(std::vector<float>& v, int W, int H, int r) {  // 3 box passes ≈ gaussian
        std::vector<float> tmp(v.size());
        for (int pass = 0; pass < 3; ++pass) {
            for (int y = 0; y < H; ++y) {
                float s = 0;
                const float* row = &v[size_t(y) * W];
                for (int x = -r; x <= r; ++x) s += row[std::clamp(x, 0, W - 1)];
                for (int x = 0; x < W; ++x) {
                    tmp[size_t(y) * W + x] = s / (2 * r + 1);
                    s += row[std::min(x + r + 1, W - 1)] - row[std::max(x - r, 0)];
                }
            }
            for (int x = 0; x < W; ++x) {
                float s = 0;
                for (int y = -r; y <= r; ++y) s += tmp[size_t(std::clamp(y, 0, H - 1)) * W + x];
                for (int y = 0; y < H; ++y) {
                    v[size_t(y) * W + x] = s / (2 * r + 1);
                    s += tmp[size_t(std::min(y + r + 1, H - 1)) * W + x] - tmp[size_t(std::max(y - r, 0)) * W + x];
                }
            }
        }
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        n_ = NoiseTex::make(256, 5, 901);
        const int W = small_.w, H = small_.h;
        const float cx = W * 0.5f, top = H * 0.34f, crater = W * 0.06f;
        flank_.assign(size_t(W), 0.f); ridge_.assign(size_t(W), 0.f); front_.assign(size_t(W), 0.f);
        for (int x = 0; x < W; ++x) {
            const float ax = std::fabs(x - cx), d = std::max(0.f, ax - crater);
            float y = top + H * 0.85f * (1.f - std::exp(-d / (W * 0.3f))) - H * 0.04f * std::exp(-d / (W * 0.03f)) + H * 0.04f;
            y += H * 0.03f * (n_.at(x * 0.04f, 3.f) - 0.5f) * std::min(1.f, d / (W * 0.04f));  // rugged
            if (ax < crater) y += H * 0.018f * (1.f - (ax / crater) * (ax / crater));       // the crater notch
            flank_[size_t(x)] = y;
            ridge_[size_t(x)] = H * (0.6f + 0.05f * std::sin(x * 0.006f + 1.f)) + H * 0.08f * (n_.at(x * 0.02f, 40.f) - 0.5f);
            front_[size_t(x)] = H * (0.93f - 0.05f * std::exp(-std::pow((x - W * 0.12f) / (W * 0.12f), 2.f)) -
                                     0.04f * std::exp(-std::pow((x - W * 0.9f) / (W * 0.1f), 2.f))) + H * 0.025f * (n_.at(x * 0.08f, 80.f) - 0.5f);
        }
        // lava rivers: from the crater rim downhill, meandering and widening; stamped into a coverage map
        lava_.assign(size_t(W) * H, 0.f); along_.assign(size_t(W) * H, 0.f);
        for (int r = 0; r < 5; ++r) {
            const float side = r == 0 ? 0.f : (r % 2 ? 1.f : -1.f);
            float x = cx + side * crater * frand(0.2f, 0.8f), drift = side * frand(0.1f, 0.45f) + (r == 0 ? frand(-0.15f, 0.15f) : 0.f);
            float y = flank_[size_t(std::clamp(int(x), 0, W - 1))] + 1;
            const float len = H * 0.75f;
            for (float s = 0; y < H * 1.02f && s < len * 1.5f; s += 0.5f) {
                const float k = std::min(1.f, s / len), rad = H * (0.004f + 0.012f * k) * (r == 0 ? 1.3f : 1.f);
                const int x0 = int(x - rad - 1), x1 = int(x + rad + 1), y0 = int(y - rad - 1), y1 = int(y + rad + 1);
                for (int yy = std::max(0, y0); yy <= std::min(H - 1, y1); ++yy)
                    for (int xx = std::max(0, x0); xx <= std::min(W - 1, x1); ++xx) {
                        if (yy < flank_[size_t(xx)]) continue;
                        float d = std::hypot(xx - x, yy - y) / rad;
                        float cov = 1.f - smoothstep(0.6f, 1.f, d);
                        size_t i = size_t(yy) * W + xx;
                        if (cov > lava_[i]) { lava_[i] = cov; along_[i] = k; }
                    }
                drift += frand(-0.06f, 0.06f) - drift * 0.004f;
                drift = std::clamp(drift, -0.7f, 0.7f);
                x += drift * 0.5f;
                y += 0.5f * (1.f - 0.4f * std::fabs(drift));
                const float fl = flank_[size_t(std::clamp(int(x), 0, W - 1))];
                if (y < fl + 1) y = fl + 1;
            }
        }
        halo_ = lava_;
        blur(halo_, W, H, std::max(2, int(H * 0.012f)));
        blobs_.clear(); bolts_.clear();
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        const int W = small_.w, H = small_.h;
        const float cx = w_ * 0.5f, cy = flank_[size_t(W / 2)] * 2.f - h_ * 0.01f;  // crater (full resolution)
        if (v.primary && dt > 0) {
            const bool drop = drop_now(a, t, dt);
            // the crater glows up towards the next beat and flares on it; a build-up keeps it glowing
            float build = 0;
            for (int i = 0; i < a.upcoming_n; ++i)
                if (a.upcoming_t[i] > t) { build = std::exp(-float(a.upcoming_t[i] - t) * 5.f) * a.upcoming_s[i]; break; }
            glow_ = std::max({glow_ * std::pow(0.25f, fdt), 0.3f + 0.35f * build + 0.35f * a.bass + 0.7f * a.tension,
                              a.beat ? 0.65f + 0.35f * a.beat_strength : 0.f});
            flow_ += fdt * (0.15f + 0.6f * a.bass);
            plume_ += ((0.4f + 0.5f * a.level + 0.7f * a.tension) - plume_) * std::min(1.f, fdt * 0.5f);
            fount_ += ((0.15f + 0.7f * a.bass + 0.3f * a.level) - fount_) * std::min(1.f, fdt * 4.f);
            flash_ *= std::pow(0.03f, fdt);
            shake_ = std::max(shake_ * std::pow(0.02f, fdt), 0.25f * a.tension * a.tension);
            if (shock_ >= 0) { shock_ += fdt * 0.7f; if (shock_ > 1) shock_ = -1; }
            auto spawn = [&](int n, float spMin, float spMax, float spread, float tmin) {
                for (int i = 0; i < n && blobs_.size() < 5000; ++i) {
                    float sp = h_ * frand(spMin, spMax), an = -kTau / 4 + frand(-spread, spread) * frand(0.3f, 1.f);
                    bool ember = frand() < 0.25f;
                    blobs_.push_back({cx + frand(-1, 1) * w_ * 0.025f, cy, std::cos(an) * sp, std::sin(an) * sp, frand(tmin, 1.15f),
                                      (ember ? frand(1.f, 1.8f) : frand(2.5f, 5.5f)) * u_, ember});
                }
            };
            // the fountain plays all the time, its height follows the bass; beats throw bursts
            emit_ += fdt * (40.f + 380.f * fount_);
            const float fh = 0.35f + 0.55f * fount_;
            for (; emit_ >= 1.f; emit_ -= 1.f) spawn(1, 0.5f * fh, 0.95f * fh, 0.16f, 0.75f);
            if (a.beat) {
                const float tone = std::clamp(a.treble / (a.bass + a.treble + 1e-3f), 0.f, 1.f);
                spawn(int(30 + 90 * a.beat_strength), 0.6f + 0.2f * a.beat_strength, 1.0f + 0.25f * a.beat_strength, 0.3f + 0.35f * tone, 0.8f);
            }
            if (a.accent) { glow_ = std::max(glow_, 0.9f); spawn(int(60 * a.accent_strength + 20), 0.7f, 1.15f, 0.35f, 0.85f); }
            if (drop) {
                plume_ = 1.8f; flash_ = 1.f; glow_ = 1.5f; shock_ = 0; shake_ = 1.f;
                spawn(900, 0.7f, 1.75f, 0.85f, 0.9f);
                for (int k = 0; k < 3 && bolts_.size() < 6; ++k) {
                    Bolt b;
                    float x0 = cx + frand(-0.16f, 0.16f) * w_, y0 = h_ * frand(0.02f, 0.12f);
                    b.pts = {x0, y0};
                    zigzag(b.pts, x0, y0, x0 + frand(-0.1f, 0.1f) * w_, h_ * frand(0.22f, 0.32f), h_ * 0.06f, 5);
                    b.life = 1.f;
                    bolts_.push_back(b);
                }
            } else if (plume_ > 1.0f && a.beat && a.beat_strength > 0.7f && bolts_.size() < 2 && frand() < 0.4f) {
                Bolt b;  // lightning in the ash column while it is big
                float x0 = cx + frand(-0.12f, 0.12f) * w_, y0 = h_ * frand(0.03f, 0.12f);
                b.pts = {x0, y0};
                zigzag(b.pts, x0, y0, x0 + frand(-0.08f, 0.08f) * w_, h_ * frand(0.18f, 0.28f), h_ * 0.05f, 5);
                b.life = 1.f;
                bolts_.push_back(b);
            }
            for (auto& b : blobs_) {
                b.vy += h_ * (b.ember ? 0.35f : 0.85f) * fdt;
                b.vx *= std::pow(b.ember ? 0.5f : 0.9f, fdt);
                b.x += b.vx * fdt; b.y += b.vy * fdt;
                b.temp -= fdt * (b.ember ? 0.6f : 0.32f);
                const int sx = std::clamp(int(b.x * 0.5f), 0, W - 1);
                if (b.vy > 0 && b.y * 0.5f > flank_[size_t(sx)]) {  // lands on the flank: splashes and cools
                    b.vy *= -0.12f; b.vx *= 0.25f; b.temp = std::min(b.temp, 0.45f);
                    b.y = flank_[size_t(sx)] * 2.f;
                }
            }
            blobs_.erase(std::remove_if(blobs_.begin(), blobs_.end(), [&](const Blob& b) { return b.temp <= 0 || b.y > h_ + 20; }), blobs_.end());
            for (auto& b : bolts_) b.life -= fdt * 3.f;
            bolts_.erase(std::remove_if(bolts_.begin(), bolts_.end(), [](const Bolt& b) { return b.life <= 0; }), bolts_.end());
        }

        // --- sky, clouds, ash column, mountains, lava rivers (half resolution)
        const float scx = W * 0.5f, scy = cy * 0.5f;
        const Rgb lavaHot = heat(0.8f, pal), lavaMid = heat(0.5f, pal);
        const float bgs = v.shift(1.f) * 0.5f, rs = v.shift(0.6f) * 0.5f, ms = v.shift(0.2f) * 0.5f, fs = v.shift(-0.6f) * 0.5f;
        const float g = glow_ + 0.6f * flash_;
        const float shockR = shock_ >= 0 ? shock_ * W * 0.9f : -1.f;
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                const float vy = float(y) / H;
                for (int x = 0; x < W; ++x) {
                    const float bx = x - bgs, mx = x - ms;
                    // night sky, red glow of the eruption low in the sky behind the mountain
                    const float dc = std::hypot((bx - scx) / W, (y - scy) / H * 0.8f);
                    Rgb col = mix(Rgb{3, 3, 8}, Rgb{14, 6, 10}, vy) + lavaMid * (0.22f * g * std::exp(-dc * 3.5f));
                    float st = star_field(bx, float(y), 4.f, 0.04f);
                    if (st > 0) col = col + Rgb{200, 200, 230} * (st * 0.6f * (1.f - smoothstep(0.f, 0.4f, g * std::exp(-dc * 3.f))));
                    // cloud deck, lit from below by the crater and by the drop flash
                    const float cd = n_.at(bx * 0.25f - ft * 1.2f, y * 0.6f + 30.f) * 0.65f + n_.at(bx * 0.7f - ft * 2.f, y * 1.5f) * 0.35f;
                    const float cl = smoothstep(0.42f, 0.75f, cd) * (1.f - smoothstep(0.18f, 0.42f, vy));
                    if (cl > 0.01f) {
                        Rgb cc = Rgb{14, 12, 16} * (0.6f + cd) + lavaMid * (0.5f * g * std::exp(-dc * 4.f) * (0.4f + vy * 2.f)) +
                                 Rgb{130, 130, 170} * (0.45f * flash_);
                        col = mix(col, cc, cl * 0.9f);
                    }
                    // shock wave of the drop: a bright ring rolling through the clouds
                    if (shockR > 0) {
                        const float d = std::hypot(bx - scx, (y - scy) * 1.8f);
                        const float ring = std::exp(-std::pow((d - shockR) / (W * 0.05f), 2.f)) * (1.f - shock_) * cl;
                        col = col + (Rgb{200, 170, 150} * 0.5f + lavaHot * 0.4f) * ring;
                    }
                    // ash column above the crater: billowing, widening upwards, red underside
                    const float above = scy - y;
                    if (above > -2) {
                        const float wdt = W * 0.035f + above * (0.3f + 0.3f * std::min(plume_, 1.5f));
                        const float sway = W * 0.12f * (n_.at(y * 0.02f + 7.f, ft * 0.08f) - 0.5f) * std::max(0.f, above) / H * 3.f;
                        const float dx = (mx - scx - sway) / wdt;
                        if (std::fabs(dx) < 1.6f) {
                            const float rise = ft * (5.f + 9.f * plume_);
                            const float d = n_.at(mx * 0.35f + dx * 6.f, y * 0.3f + rise) * 0.6f + n_.at(mx * 1.1f, y * 0.9f + rise * 2.f) * 0.4f;
                            const float reach = scy * (0.55f + 0.45f * std::min(1.f, plume_));
                            const float edge = std::fabs(dx) * (0.55f + 0.9f * n_.at(mx * 0.18f + 90.f, y * 0.25f + rise * 0.6f));
                            const float dens = smoothstep(0.38f, 0.7f, d - 0.2f * dx * dx) * (1.f - smoothstep(0.5f, 1.1f, edge)) *
                                               (1.f - smoothstep(reach * 0.7f, reach, above)) * std::min(1.f, 0.35f + plume_ * 0.8f) *
                                               smoothstep(H * 0.02f, H * (0.12f - 0.06f * std::min(1.f, plume_ - 0.4f)), above);
                            const float lit = std::exp(-std::max(0.f, above) / (H * (0.08f + 0.06f * g)));
                            const Rgb ash = Rgb{38, 33, 36} * (0.55f + 0.7f * d) * (1.f - 0.4f * dx * dx) + lavaHot * (0.8f * g * lit * d * d) +
                                            lavaMid * (0.3f * g * d * d * (1.f - dx * dx * 0.5f)) + Rgb{150, 150, 200} * (0.5f * flash_);
                            col = mix(col, ash, std::min(1.f, dens * 1.4f));
                        }
                    }
                    // distant ridge
                    const int rx = std::clamp(int(x - rs), 0, W - 1);
                    if (y > ridge_[size_t(rx)]) {
                        const float k = (y - ridge_[size_t(rx)]) / (H * 0.1f);
                        col = Rgb{9, 7, 11} + lavaMid * (0.12f * g * std::exp(-k * 2.f) * std::exp(-std::fabs(x - scx) / (W * 0.3f)));
                    }
                    // the volcano
                    const int fx = std::clamp(int(mx), 0, W - 1);
                    const float fl = flank_[size_t(fx)];
                    if (y > fl) {
                        const float down = (y - fl) / H;
                        const float slope = (flank_[size_t(std::min(fx + 3, W - 1))] - flank_[size_t(std::max(fx - 3, 0))]) / 6.f;
                        // gullies run downhill: noise stretched along the fall line
                        const float ang = std::atan2(mx - scx, y - scy + H * 0.08f);
                        const float gu = n_.at(ang * 70.f, (y - fl) * 0.05f) * 0.7f + n_.at(mx * 0.4f, y * 0.4f) * 0.3f;
                        const float ridges = std::fabs(std::sin(ang * 23.f + n_.at(ang * 30.f, (y - fl) * 0.02f) * 9.f));  // erosion ribs down the cone
                        const float rock = 0.25f + 0.9f * gu * gu + 0.2f * ridges * smoothstep(0.f, 0.08f, (y - fl) / H) + 0.25f * n_.at(mx * 1.7f, y * 1.7f);
                        const float rim = std::exp(-(y - fl) / (H * 0.006f));
                        const float near = std::exp(-std::hypot(mx - scx, (y - scy) * 1.4f) / (H * 0.16f));
                        (void)slope;
                        const float moon = 0.55f + 0.45f * std::tanh(-(mx - scx) / (W * 0.08f));  // moonlight from the left
                        Rgb rc = (Rgb{12, 10, 12} + Rgb{10, 11, 20} * moon) * rock + Rgb{60, 40, 45} * (0.35f * rim * (0.4f + g)) +
                                 lavaMid * (0.55f * g * near * (0.5f + 0.5f * gu));
                        // glow of the lava rivers on the rock around them
                        const size_t i = size_t(y) * W + fx;
                        rc = rc + lavaMid * (0.5f * halo_[i] * (0.6f + 0.4f * g));
                        // lava: dark crust plates drifting downhill, glowing cracks between them
                        const float lv = lava_[i];
                        if (lv > 0.01f) {
                            const float al = along_[i];
                            const float n1 = n_.at(mx * 0.55f, y * 0.55f - flow_ * 40.f);
                            const float n2 = n_.at(mx * 1.6f + 50.f, y * 1.6f - flow_ * 90.f);
                            const float crack = std::exp(-std::fabs(n1 - 0.5f) * 22.f) + 0.6f * std::exp(-std::fabs(n2 - 0.5f) * 26.f);
                            const float temp = (1.f - 0.45f * al) * (0.18f + 0.8f * std::min(1.f, crack)) + 0.2f * g * (1.f - al);
                            rc = mix(rc, heat(temp, pal), lv);
                        }
                        col = mix(rc, Rgb{12, 8, 12}, smoothstep(0.25f, 0.7f, down) * 0.5f);
                    }
                    // foreground rocks: black silhouettes with a warm rim
                    const int qx = std::clamp(int(x - fs), 0, W - 1);
                    if (y > front_[size_t(qx)]) {
                        const float k = (y - front_[size_t(qx)]) / (H * 0.004f);
                        col = Rgb{4, 3, 5} + lavaMid * (0.3f * g * std::exp(-k));
                    }
                    out[x] = pack(col);
                }
            }
        });
        // upscale with an earth-quake shake
        const float shx = shake_ * h_ * 0.006f * std::sin(ft * 71.f), shy = shake_ * h_ * 0.005f * std::sin(ft * 53.f + 1.f);
        {
            const float sx = float(W) / w_, sy = float(H) / h_;
            parallel_rows(h_, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    Pixel* o = &c.px[size_t(y) * w_];
                    const float fy = (y + 0.5f + shy) * sy - 0.5f;
                    for (int x = 0; x < w_; ++x) o[x] = small_.sample((x + 0.5f + shx) * sx - 0.5f, fy);
                }
            });
        }

        // --- crater glow, fountain, embers, lightning (full resolution)
        const float rsh = v.shift(0.2f) - shx;
        c.splat(cx + rsh, cy, h_ * 0.12f, lavaMid * (0.25f * g));
        c.splat(cx + rsh, cy + h_ * 0.004f, h_ * 0.045f, heat(0.9f, pal) * (0.5f * g));
        for (const auto& b : blobs_) {
            const float tp = std::clamp(b.temp, 0.f, 1.15f);
            const Rgb col = heat(tp, pal);
            const float bx = b.x + rsh, by = b.y - shy;
            if (!b.ember) {
                c.line(bx - b.vx * 0.02f, by - b.vy * 0.02f, bx, by, b.size * 0.55f, col * 0.45f);
                c.splat(bx, by, b.size * 2.2f, col * (0.12f * tp));
            }
            c.splat(bx, by, b.size, col * std::min(1.f, 0.4f + tp));
        }
        for (const auto& b : bolts_)
            for (size_t i = 2; i + 1 < b.pts.size(); i += 2) {
                c.line(b.pts[i - 2], b.pts[i - 1], b.pts[i], b.pts[i + 1], 5.f * u_, Rgb{120, 120, 255} * (0.2f * b.life));
                c.line(b.pts[i - 2], b.pts[i - 1], b.pts[i], b.pts[i + 1], 1.3f * u_, Rgb{240, 240, 255} * b.life);
            }
    }
};

// ----------------------------------------------------------------- Desert ---
// Desert night: the camera glides low over moonlit dunes with knife-edge crests (a height field, rendered
// column by column); the stars light up with the spectrum (left = bass … right = highs), bright beats send
// shooting stars, the wind blows sand with the mids; a drop brings a meteor shower with a fireball.
class Desert : public Effect {
    struct Meteor { float x, y, vx, vy, life, size; };
    static constexpr int kT = 512;  // height-field texture size (wraps)
    int w_ = 0, h_ = 0;
    float u_ = 1;
    Canvas small_;
    NoiseTex n_;
    std::vector<float> hgt_, shade_;  // dune height (world units) and moonlight 0…1 per texel
    std::vector<float> hgtB_, shadeB_;  // blurred copies for the distance (no flickering crests)
    std::vector<Meteor> meteors_;
    float camZ_ = 0, camX_ = 0, camH_ = 3.f, wind_ = 0.3f, flash_ = 0, halo_ = 0, speed_ = 3.f;
    float yaw_ = 0, turn_ = 0;  // heading and turn rate: the camera steers through the valleys between dunes
    float ground(float x, float z) const { return tex(hgt_, x * 8.f, z * 8.f); }  // world units → texels
    float starBand_[16] = {0};

    float tex(const std::vector<float>& v, float x, float z) const {  // bilinear, wrapping
        x -= std::floor(x / kT) * kT; z -= std::floor(z / kT) * kT;
        const int x0 = int(x) & (kT - 1), z0 = int(z) & (kT - 1), x1 = (x0 + 1) & (kT - 1), z1 = (z0 + 1) & (kT - 1);
        const float fx = x - x0, fz = z - z0;
        const float a = v[size_t(z0) * kT + x0] * (1 - fx) + v[size_t(z0) * kT + x1] * fx;
        const float b = v[size_t(z1) * kT + x0] * (1 - fx) + v[size_t(z1) * kT + x1] * fx;
        return a + (b - a) * fz;
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        n_ = NoiseTex::make(256, 5, 1001);
        // transverse dunes: long crest lines across the view, a gentle windward slope and a steep slip face
        // behind a sharp crest; the crest lines meander and their height varies (smooth, tileable noise)
        hgt_.assign(size_t(kT) * kT, 0.f);
        shade_.assign(size_t(kT) * kT, 0.f);
        const NoiseTex lo = NoiseTex::make(64, 3, 1002);
        for (int z = 0; z < kT; ++z)
            for (int x = 0; x < kT; ++x) {
                const float warp = lo.at(x / 8.f, z / 8.f) * 2.6f + lo.at(x / 4.f + 20.f, z / 8.f + 9.f) * 0.8f;
                const float ph = float(z) / kT * 7.f + float(x) / kT * 1.f + warp;
                const float fr = ph - std::floor(ph);
                float prof = fr < 0.72f ? std::pow(fr / 0.72f, 1.6f) : 1.f - std::pow((fr - 0.72f) / 0.28f, 0.8f);
                prof -= 0.06f * std::exp(-std::pow((fr - 0.72f) / 0.025f, 2.f));  // round the very top a little
                const float amp = 0.45f + 0.55f * lo.at(x / 8.f + 31.f, z / 8.f + 17.f);
                hgt_[size_t(z) * kT + x] = 4.5f * amp * prof + 1.5f * lo.at(x / 4.f + 5.f, z / 4.f + 50.f);
            }
        // moonlight: the moon stands low ahead-left; ripples on the sand perturb the normal slightly
        const float lx = -0.92f, ly = 0.3f, lz = 0.12f;  // the moon is low on the left: one side of each dune lit
        for (int z = 0; z < kT; ++z)
            for (int x = 0; x < kT; ++x) {
                const float hx = hgt_[size_t(z) * kT + ((x + 1) & (kT - 1))] - hgt_[size_t(z) * kT + ((x - 1) & (kT - 1))];
                const float hz = hgt_[size_t((z + 1) & (kT - 1)) * kT + x] - hgt_[size_t((z - 1) & (kT - 1)) * kT + x];
                const float rip = 0.035f * std::sin((x * 0.7f + z * 1.9f) + n_.at(x * 2.f, z * 2.f) * 6.f);
                float nx = -hx * 0.5f + rip, ny = 1.f, nz = -hz * 0.5f;
                const float l = std::sqrt(nx * nx + ny * ny + nz * nz);
                shade_[size_t(z) * kT + x] = std::max(0.f, (nx * lx + ny * ly + nz * lz) / l);
            }
        auto blurred = [&](const std::vector<float>& src) {  // wrapping box blur, two passes, radius 3
            std::vector<float> a = src, b(src.size());
            for (int pass = 0; pass < 2; ++pass) {
                for (int z = 0; z < kT; ++z)
                    for (int x = 0; x < kT; ++x) {
                        float s = 0;
                        for (int k = -3; k <= 3; ++k) s += a[size_t(z) * kT + ((x + k) & (kT - 1))];
                        b[size_t(z) * kT + x] = s / 7.f;
                    }
                for (int z = 0; z < kT; ++z)
                    for (int x = 0; x < kT; ++x) {
                        float s = 0;
                        for (int k = -3; k <= 3; ++k) s += b[size_t((z + k) & (kT - 1)) * kT + x];
                        a[size_t(z) * kT + x] = s / 7.f;
                    }
            }
            return a;
        };
        hgtB_ = blurred(hgt_);
        shadeB_ = blurred(shade_);
        meteors_.clear();
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            const bool drop = drop_now(a, t, dt);
            speed_ += ((1.5f + 5.f * a.bass * a.energy + 6.f * a.tension) - speed_) * std::min(1.f, fdt * 1.5f);
            // steering: look along a fan of headings, take the one with the lowest dunes ahead
            // (a slight preference for going straight and for keeping the current turn)
            float best = 1e9f, bestD = 0;
            for (int k = -6; k <= 6; ++k) {
                const float d = k * 0.12f, hd = yaw_ + d;
                const float sx = std::sin(hd), sz = std::cos(hd);
                float worst = 0, sum = 0;
                for (float r = 2.f; r <= 16.f; r += 1.f) {
                    const float g = ground(camX_ + sx * r, camZ_ + sz * r);
                    worst = std::max(worst, g * (1.f - r / 24.f));
                    sum += g;
                }
                const float cost = worst * 1.5f + sum * 0.05f + std::fabs(d) * 0.8f + std::fabs(d - turn_ * 0.5f) * 0.4f;
                if (cost < best) { best = cost; bestD = d; }
            }
            turn_ += (bestD * 2.f - turn_) * std::min(1.f, fdt * 2.5f);
            yaw_ += turn_ * fdt * std::min(1.f, speed_ / 3.f);
            camX_ += std::sin(yaw_) * fdt * speed_;
            camZ_ += std::cos(yaw_) * fdt * speed_;
            wind_ += ((0.15f + 1.1f * a.mid + 0.5f * a.beat_env + 0.8f * a.tension) - wind_) * std::min(1.f, fdt * 2.f);
            halo_ = std::max(halo_ * std::pow(0.15f, fdt), a.beat ? 0.4f + 0.6f * a.beat_strength : 0.f);
            flash_ *= std::pow(0.08f, fdt);
            for (int i = 0; i < 16; ++i) starBand_[i] = std::max(band_lin(a, (i + 0.5f) / 16.f), starBand_[i] - fdt * 1.2f);
            const float tone = std::clamp(a.treble / (a.bass + a.treble + 1e-3f), 0.f, 1.f);
            auto meteor = [&](float x, float y, float an, float sp, float size) {
                meteors_.push_back({x, y, std::cos(an) * sp, std::sin(an) * sp, 1.f, size});
            };
            if (a.beat && tone > 0.45f && meteors_.size() < 5)
                meteor(frand(0.1f, 0.9f) * w_, h_ * frand(0.02f, 0.2f), frand(0.35f, 0.75f) + (frand() < 0.5f ? 0.f : kTau / 2 - 1.1f),
                       h_ * frand(0.8f, 1.3f), 1.f);
            if (a.accent) meteor(frand(0.2f, 0.8f) * w_, h_ * 0.05f, frand(0.4f, 0.6f), h_ * 1.1f, 1.4f);
            if (drop) {  // meteor shower from one radiant + a fireball that lights the dunes
                const float rx = w_ * frand(0.55f, 0.8f), ry = h_ * 0.02f;
                for (int i = 0; i < 28; ++i) {
                    const float an = frand(1.75f, 2.85f), d = h_ * frand(0.02f, 0.25f);
                    meteor(rx + std::cos(an) * d, ry + std::sin(an) * d, an, h_ * frand(0.9f, 1.6f), frand(0.8f, 1.3f));
                    meteors_.back().life = frand(0.9f, 1.6f);
                }
                meteor(rx, ry, 2.2f, h_ * 0.7f, 3.5f);
                meteors_.back().life = 2.f;
                flash_ = 1.f;
            }
            for (auto& m : meteors_) {
                m.x += m.vx * fdt; m.y += m.vy * fdt; m.life -= fdt * 1.6f;
                if (m.y > h_ * 0.4f) m.life = std::min(m.life, 0.f);  // burns up before it reaches the dunes
            }
            meteors_.erase(std::remove_if(meteors_.begin(), meteors_.end(), [](const Meteor& m) { return m.life <= 0; }), meteors_.end());
            // camera height follows the dunes below it smoothly (low flight)
            // height: clear the highest point of the next stretch, and never below the sand right underneath
            float ahead = 0;
            for (float r = 0.f; r <= 8.f; r += 1.f) ahead = std::max(ahead, ground(camX_ + std::sin(yaw_) * r, camZ_ + std::cos(yaw_) * r) - r * 0.08f);
            camH_ += ((ahead + 2.3f) - camH_) * std::min(1.f, fdt * 2.5f);
            camH_ = std::max(camH_, ground(camX_, camZ_) + 1.2f);
        }

        const int W = small_.w, H = small_.h;
        const float horizon = H * 0.42f, f = H * 0.9f;
        const Rgb sky = pal(0.6f), sand = Rgb{215, 180, 130};
        const Rgb moonLight = Rgb{150, 165, 200} + sky * 0.15f;
        // the sky turns with the heading (a full turn = 2π·f pixels); the moon wraps around with it
        const float turnPx = yaw_ * f, period = kTau * f;
        const float bgs = v.shift(1.f) * 0.5f - turnPx;
        const float moonX = W * 0.22f + std::round(turnPx / period) * period, moonY = H * 0.16f;  // in sky coordinates
        // sky: gradient, Milky Way, stars that light up with the spectrum, moon halo
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                const float vy = float(y) / horizon;
                for (int x = 0; x < W; ++x) {
                    const float bx = x - bgs;
                    Rgb col = mix(Rgb{2, 3, 10}, Rgb{20, 24, 44} + sky * 0.08f, std::min(1.f, vy * vy));
                    const float mb = (y - (H * 0.5f - bx * 0.45f)) / (H * 0.11f);
                    const float band = std::exp(-mb * mb);
                    if (band > 0.01f) {
                        const float d = n_.at(bx * 0.5f, y * 0.5f), lane = smoothstep(0.45f, 0.7f, n_.at(bx * 1.2f + 40.f, y * 1.2f));
                        col = col + (Rgb{70, 64, 82} + sky * 0.2f) * (band * (0.25f + 0.75f * smoothstep(0.3f, 0.8f, d)) * (1.f - 0.6f * lane) * 0.6f);
                    }
                    const float st = star_field(bx, float(y), 4.f, 0.05f + 0.14f * band);
                    if (st > 0) {
                        const float eq = starBand_[std::clamp(int(bx / W * 16.f), 0, 15)];
                        col = col + Rgb{215, 222, 255} * (st * (0.45f + 1.1f * eq * eq) * (0.85f + 0.15f * std::sin(ft * 5.f + x * 1.37f + y * 0.71f)));
                    }
                    const float dm = std::hypot(bx - moonX, y - moonY) / H;
                    col = col + moonLight * (0.35f * std::exp(-dm * 9.f) * (0.6f + 0.4f * halo_)) + Rgb{200, 210, 255} * (0.25f * flash_ * (1.f - vy * 0.5f));
                    out[x] = pack(col);
                }
            }
        });
        // dunes: per column, march away from the camera and draw each part of the ground that shows above
        // what is already drawn (front to back, "voxel space")
        const float fs = v.shift(-0.3f) * 0.5f;
        parallel_rows(W, [&](int x0, int x1) {
            for (int x = x0; x < x1; ++x) {
                const float dx = (x - fs - W * 0.5f) / f;
                const float cyw = std::cos(yaw_), syw = std::sin(yaw_);
                int ybuf = H;
                float z = 1.f, dz = 0.03f;
                for (int step = 0; step < 1100 && ybuf > 0 && z < 160.f; ++step) {
                    const float wx = (camX_ + (dx * cyw + syw) * z) * 8.f, wz = (camZ_ + (cyw - dx * syw) * z) * 8.f;  // 8 texels per world unit
                    const float mip = smoothstep(12.f, 45.f, z);
                    const float hh = mip < 1.f ? tex(hgt_, wx, wz) * (1.f - mip) + (mip > 0.f ? tex(hgtB_, wx, wz) * mip : 0.f) : tex(hgtB_, wx, wz);
                    const int sy = int(horizon + (camH_ - hh) / z * f);
                    if (sy < ybuf) {
                        const float lit = mip < 1.f ? tex(shade_, wx, wz) * (1.f - mip) + (mip > 0.f ? tex(shadeB_, wx, wz) * mip : 0.f) : tex(shadeB_, wx, wz);
                        const float fog = std::clamp(z / 150.f, 0.f, 1.f);
                        const Rgb shadow = Rgb{8, 11, 28} + sky * 0.03f;
                        Rgb g = mix(shadow, sand * 0.7f, smoothstep(0.18f, 0.8f, lit)) + moonLight * (0.25f * lit * lit) + Rgb{200, 190, 180} * (0.35f * flash_ * lit);
                        g = mix(g, Rgb{20, 24, 44} + sky * 0.08f, fog * fog * 0.9f);
                        const Pixel p = pack(g);
                        for (int yy = std::max(0, sy); yy < ybuf; ++yy) small_.px[size_t(yy) * W + x] = p;
                        ybuf = std::max(0, sy);
                    }
                    z += dz;
                    dz *= 1.0042f;
                }
            }
        });
        // blowing sand: a veil low over the ground, streaming with the wind
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = std::max(y0, int(horizon * 0.85f)); y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                const float k = smoothstep(horizon * 0.85f, float(H), float(y)) * wind_ * 0.2f;
                if (k < 0.01f) continue;
                for (int x = 0; x < W; ++x) {
                    const float d = n_.at(x * 0.2f + ft * (30.f + 70.f * wind_), y * 0.9f) * 0.6f + n_.at(x * 0.7f + ft * 120.f, y * 2.5f) * 0.4f;
                    const float m = std::min(1.f, k * smoothstep(0.35f, 0.8f, d) * 2.f);
                    if (m > 0.005f) out[x] = pack(mix(unpack(out[x]), sand * 0.35f + moonLight * 0.08f, m));
                }
            }
        });
        upscale2(small_, c);
        // the moon
        const float mx = (moonX - turnPx) * 2.f + v.shift(1.f), my = moonY * 2.f;
        c.splat(mx, my, h_ * 0.06f, moonLight * (0.12f + 0.1f * halo_));
        c.splat(mx, my, h_ * 0.026f, Rgb{245, 242, 228});
        // shooting stars
        for (const auto& m : meteors_) {
            const float l = std::min(1.f, m.life);
            const float tail = 0.1f * m.size;
            const Rgb mc = m.size > 2.f ? Rgb{255, 220, 170} : Rgb{220, 232, 255};
            c.line(m.x - m.vx * tail, m.y - m.vy * tail, m.x, m.y, 1.2f * u_ * m.size, mc * (0.6f * l));
            c.splat(m.x, m.y, 2.5f * u_ * m.size, mc * l);
            if (m.size > 2.f) c.splat(m.x, m.y, h_ * 0.04f, mc * (0.25f * l));
        }
    }
};

}  // namespace

std::unique_ptr<Effect> make_reef() { return std::make_unique<Reef>(); }
std::unique_ptr<Effect> make_fireflies() { return std::make_unique<Fireflies>(); }
std::unique_ptr<Effect> make_volcano() { return std::make_unique<Volcano>(); }
std::unique_ptr<Effect> make_desert() { return std::make_unique<Desert>(); }

}  // namespace visualtv::viz::fx
