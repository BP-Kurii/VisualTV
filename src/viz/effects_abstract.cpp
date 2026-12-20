// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Abstract / geometric effects: liquid metal, sand patterns on a vibrating plate, fractal flight, cube wall.
#include "viz/fxutil.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <vector>

namespace visualtv::viz::fx {

namespace {

Rgb mix(const Rgb& a, const Rgb& b, float k) { return a * (1 - k) + b * k; }

// ----------------------------------------------------------- Liquid metal ---
// A chrome blob of ferrofluid floating in a dark studio. 32 spikes sit on a sphere around it (each one pushed
// out by its band of the spectrum) and turn in 3D with it; satellite drops orbit on tilted rings in front of
// and behind the body; every beat sends a ripple across the chrome, a build-up makes it tremble, a drop
// splashes droplets towards the viewer. Shading: 2D metaball field → height → normal → reflected studio
// (moving light panels, palette-coloured horizon). 3D: every element is shifted by its own depth, drops
// behind the body are a separate layer the body covers, and the surface itself gets parallax from its height.
class LiquidMetal : public Effect {
    struct Sat { float ang, orbit, speed, tilt, r; };                  // orbiting drop (ring tilted by `tilt`)
    struct Drop { float x, y, z, vx, vy, vz, r, life; };              // splash droplet, 3D, in body radii
    struct B { float x, y, r2; };
    static constexpr int kSpikes = 32;
    int w_ = 0, h_ = 0;
    Canvas small_;
    std::vector<Sat> sats_;
    std::vector<Drop> drops_;
    std::array<float, kSpikes> spike_{};
    std::array<float, kSpikes * 3> dir_{};                            // spike directions (fibonacci sphere)
    std::vector<float> prof_;                                         // outline profile of the current frame
    float spin_ = 0, tilt_ = 0, flash_ = 0, swell_ = 0.15f, ripple_ = 9.f, rippleAmp_ = 0, envRot_ = 0, tens_ = 0;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        sats_.clear();
        for (int i = 0; i < 7; ++i)
            sats_.push_back({frand(0, kTau), frand(1.7f, 2.4f), frand(0.35f, 0.8f) * (i % 2 ? 1 : -1), frand(-1.1f, 1.1f),
                             frand(0.22f, 0.38f)});
        for (int k = 0; k < kSpikes; ++k) {  // evenly spread directions
            const float y = 1.f - 2.f * (k + 0.5f) / kSpikes, r = std::sqrt(1.f - y * y), th = k * 2.39996f;
            dir_[size_t(k) * 3] = std::cos(th) * r; dir_[size_t(k) * 3 + 1] = y; dir_[size_t(k) * 3 + 2] = std::sin(th) * r;
        }
        drops_.clear();
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        const int W = small_.w, H = small_.h;
        const float cx = W * 0.5f, cy = H * 0.48f;
        if (v.primary && dt > 0) {
            const bool drop = drop_now(a, t, dt);
            tens_ += (a.tension - tens_) * std::min(1.f, fdt * 3.f);
            spin_ += fdt * (0.15f + 0.5f * a.mid + 0.6f * tens_);
            tilt_ = 0.35f * std::sin(ft * 0.21f);
            envRot_ += fdt * (0.08f + 0.25f * a.level);
            flash_ = std::max(flash_ * std::pow(0.05f, fdt), a.beat ? 0.3f + 0.7f * a.beat_strength : 0.f);
            swell_ += ((0.15f + 0.04f * a.bass + 0.03f * flash_) - swell_) * std::min(1.f, fdt * 8.f);
            ripple_ += fdt;
            rippleAmp_ *= std::pow(0.15f, fdt);
            if (a.beat) { ripple_ = 0; rippleAmp_ = 0.4f + 0.6f * a.beat_strength; }
            for (int k = 0; k < kSpikes; ++k) {  // each spike follows its band (mirrored spectrum around the sphere)
                const float b = std::min(1.f, band_at(a, float(k) / kSpikes) * 1.6f);
                const float want = std::pow(b, 1.3f) * (1.f + 0.5f * tens_);
                spike_[size_t(k)] += (want - spike_[size_t(k)]) * std::min(1.f, fdt * (want > spike_[size_t(k)] ? 18.f : 7.f));
            }
            for (auto& s : sats_) {  // orbit; a beat throws them outwards, they come back
                s.ang += s.speed * fdt * (1.f + a.mid);
                if (a.beat) s.orbit += 0.25f + 0.45f * a.beat_strength;
                s.orbit += (2.f - s.orbit) * std::min(1.f, fdt * 1.4f);
            }
            if (drop) {  // splash: droplets burst out, many of them towards the viewer
                for (int i = 0; i < 26; ++i) {
                    const float an = frand(0, kTau), up = frand(-0.4f, 1.f), sp = frand(2.f, 5.f);
                    drops_.push_back({0, 0, 0, std::cos(an) * sp * 0.8f, -up * sp * 0.7f, -frand(0.5f, 4.f), frand(0.12f, 0.3f), 0});
                }
            }
            for (auto& d : drops_) {
                d.life += fdt;
                d.vy += 3.f * fdt;  // gravity (in body radii / s²)
                d.x += d.vx * fdt; d.y += d.vy * fdt; d.z += d.vz * fdt;
                if (d.life > 1.2f) { d.x *= std::pow(0.1f, fdt); d.y *= std::pow(0.1f, fdt); d.z *= std::pow(0.1f, fdt); }
            }
            drops_.erase(std::remove_if(drops_.begin(), drops_.end(), [](const Drop& d) {
                             return d.life > 3.5f || d.z < -3.2f || (d.life > 1.5f && d.x * d.x + d.y * d.y + d.z * d.z < 0.3f);
                         }),
                         drops_.end());
        }
        const float R0 = swell_ * H;
        // perspective: z in body radii, negative = towards the viewer
        auto persp = [](float z) { return 6.f / std::max(1.5f, 6.f + z); };
        // 3D: horizontal offset (small canvas px) for depth z (body radii); the blob floats a little in front
        auto eyeShift = [&](float z) { return v.shift(std::clamp(-0.25f + z * 0.22f, -1.f, 1.f)) * 0.5f; };
        const float tr = std::sin(ft * 41.f) * tens_ * 0.02f;  // tremble in the build-up
        const float cs = std::cos(spin_), sn = std::sin(spin_), ct = std::cos(tilt_), st = std::sin(tilt_);
        auto rot = [&](float x, float y, float z, float& ox, float& oy, float& oz) {  // spin around y, tilt around x
            const float x1 = x * cs + z * sn, z1 = -x * sn + z * cs;
            ox = x1; oy = y * ct - z1 * st; oz = y * st + z1 * ct;
        };
        // three layers: behind the body (covered by it), the body itself (merging), in front (over it, not merged)
        std::vector<B> body, back, front;
        auto add = [&](float x, float y, float z, float r) {
            const float p = persp(z);
            B b{cx + x * R0 * p + eyeShift(z), cy + y * R0 * p, (r * R0 * p) * (r * R0 * p)};
            if (z > 0.9f) { back.push_back(b); return; }
            if (z < -0.9f) { front.push_back(b); return; }
            // in the body's plane but inside its outline: hidden in it – and a small ball there would only dent the
            // shading (the height formula flattens out), so leave it out
            if (x * x + y * y < 0.8f) return;
            body.push_back(b);
        };
        // ferrofluid spikes: sharp peaks in the body's outline, one per spike that currently points sideways
        // (spikes turned to the front/back retract; turning the blob moves them around the rim)
        struct Spike { float th, amp; };
        std::vector<Spike> spikes;
        for (int k = 0; k < kSpikes; ++k) {
            float dx, dy, dz;
            rot(dir_[size_t(k) * 3], dir_[size_t(k) * 3 + 1], dir_[size_t(k) * 3 + 2], dx, dy, dz);
            const float rim = 1.f - smoothstep(0.4f, 0.92f, std::fabs(dz));  // (smoothstep needs a < b)
            if (rim < 0.03f) continue;
            const float amp = (0.06f + 0.95f * spike_[size_t(k)] + tr * float(1 + k % 3) * 4.f) * rim;
            spikes.push_back({std::atan2(dy, dx), amp});
        }
        for (const auto& s : sats_) {
            const float x = std::cos(s.ang) * s.orbit, rr = std::sin(s.ang) * s.orbit;
            add(x, rr * std::sin(s.tilt) * 0.6f, rr * std::cos(s.tilt), s.r);
        }
        for (const auto& d : drops_) add(d.x, d.y, d.z, d.r);
        const float bodyX = cx + eyeShift(0.f) + tr * R0, bodyY = cy;
        // outline profile: extra radius (in body radii) per direction, once per frame – pointed peaks at the spikes
        constexpr int kProf = 2048;
        std::vector<float>& prof = prof_;  // filled here, only read by the worker threads below
        prof.assign(kProf + 1, 0.f);
        float maxAmp = 0;
        for (const auto& sp : spikes) {
            const float sharp = 10.f + 8.f / (0.2f + sp.amp), reach = 7.f / sharp;  // beyond: < 0.1 %
            maxAmp = std::max(maxAmp, sp.amp);
            const int i0 = int(std::floor((sp.th - reach) / kTau * kProf)), i1 = int(std::ceil((sp.th + reach) / kTau * kProf));
            for (int i = i0; i <= i1; ++i) {
                const float dth = std::fabs(float(i) / kProf * kTau - sp.th);
                prof[size_t(((i % kProf) + kProf) % kProf)] += sp.amp * std::exp(-dth * sharp);
            }
        }
        prof[kProf] = prof[0];
        const float reachR = R0 * (1.f + maxAmp) * 1.2f;  // nothing of the body beyond this distance
        auto fastAtan2 = [](float y, float x) {  // ≈ 0.001 rad error, enough for a profile lookup
            const float ax = std::fabs(x), ay = std::fabs(y), mn = std::min(ax, ay), mx = std::max(ax, ay) + 1e-9f, q = mn / mx, q2 = q * q;
            float r = ((-0.0464964749f * q2 + 0.15931422f) * q2 - 0.327622764f) * q2 * q + q;
            if (ay > ax) r = 1.57079637f - r;
            if (x < 0) r = 3.14159274f - r;
            return y < 0 ? -r : r;
        };
        auto fieldOf = [&](const std::vector<B>& bs, bool body, float x, float y) {
            float f = 0;
            if (body) {  // radius depends on the direction (profile); the spikes grow out of the rim only
                const float dx = x - bodyX, dy = y - bodyY, d2 = dx * dx + dy * dy;
                float rr = 1.f;
                if (d2 < reachR * reachR) {
                    const float wgt = smoothstep(0.55f * 0.55f, 0.95f * 0.95f, d2 / (R0 * R0));
                    if (wgt > 0.f) {
                        float u = (fastAtan2(dy, dx) / kTau + 1.f) * kProf;
                        u -= std::floor(u / kProf) * kProf;
                        const int i = std::min(kProf - 1, int(u));
                        const float fr = u - i;
                        rr += wgt * (prof[size_t(i)] * (1 - fr) + prof[size_t(i) + 1] * fr);
                    }
                }
                rr *= R0;
                f = rr * rr / (d2 + 1e-3f);
            }
            for (const auto& b : bs) {
                const float ex = x - b.x, ey = y - b.y;
                f += b.r2 / (ex * ex + ey * ey + 1e-3f);
            }
            return f;
        };
        const Rgb tint = pal(0.5f), c1 = pal(0.1f), c2 = pal(0.4f), c3 = pal(0.75f);
        const float glow = 0.6f + 0.6f * a.level + 0.8f * flash_;
        auto env = [&](float rx, float ry, float rz) {  // the studio reflected in the chrome
            Rgb e = ry < 0 ? mix(Rgb{22, 24, 32}, Rgb{6, 6, 10}, std::min(1.f, -ry * 1.5f)) : mix(Rgb{14, 12, 18}, Rgb{2, 2, 4}, std::min(1.f, ry * 2.f));
            e = e + tint * (0.18f * glow * smoothstep(0.3f, 1.f, rz));
            const float az = std::atan2(rx, rz + 1e-3f) + envRot_;
            const float side = az / kTau - std::floor(az / kTau);
            const float hz = std::exp(-ry * ry * 40.f);  // horizon in the palette, its segments pulse with the bands
            const int seg = int(side * 6.f);
            e = e + (seg % 3 == 0 ? c1 : seg % 3 == 1 ? c2 : c3) * (hz * (0.35f + 0.5f * band_lin(a, float(seg) / 6.f)) * glow);
            for (int k = 0; k < 3; ++k) {  // three soft-box panels above, turning slowly
                const float pa = envRot_ * 1.3f + k * kTau / 3, px = std::sin(pa), pz = std::cos(pa);
                const float dd = (rx - px * 0.6f) * (rx - px * 0.6f) + (rz - pz * 0.6f) * (rz - pz * 0.6f) * 0.5f;
                const float box = smoothstep(0.5f, 0.75f, -ry) * std::exp(-dd * 9.f);
                e = e + Rgb{235, 238, 255} * (box * (0.9f + 0.7f * flash_));
            }
            return e;
        };
        auto shade = [&](const std::vector<B>& bs, bool body, float px, float py, float f, Rgb under) {
            auto hgt = [&](float qx, float qy) { return std::sqrt(std::max(0.f, 1.f - 1.f / fieldOf(bs, body, qx, qy))) * R0; };
            float gx = (hgt(px + 1.f, py) - hgt(px - 1.f, py)) * 0.5f, gy = (hgt(px, py + 1.f) - hgt(px, py - 1.f)) * 0.5f;
            if (body && rippleAmp_ > 0.01f) {  // beat ripple running outwards over the surface
                const float dx = px - bodyX, dy = py - bodyY, dist = std::sqrt(dx * dx + dy * dy) / R0;
                const float w = std::cos(dist * 9.f - ripple_ * 14.f) * rippleAmp_ * 0.35f * std::exp(-std::fabs(dist - ripple_ * 1.6f) * 3.f);
                gx += w * dx / (dist * R0 + 1e-3f); gy += w * dy / (dist * R0 + 1e-3f);
            }
            float nx = -gx, ny = -gy, nz = 1.f, l = std::sqrt(nx * nx + ny * ny + nz * nz);
            nx /= l; ny /= l; nz /= l;
            const float rx = 2 * nz * nx, ry = 2 * nz * ny, rz = 2 * nz * nz - 1;
            Rgb col = env(rx, ry, rz) * 0.92f + tint * 0.05f + Rgb{200, 210, 255} * (std::pow(1.f - nz, 3.f) * 0.28f);
            return mix(under, col, smoothstep(0.9f, 1.15f, f));
        };
        const float dust1 = v.shift(1.f) * 0.5f, dust2 = v.shift(0.5f) * 0.5f;
        const float pz = v.shift(-0.5f) * 0.5f - v.shift(0.f) * 0.5f;  // parallax of the surface's front
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                const float vy = float(y) / H;
                for (int x = 0; x < W; ++x) {
                    const float fx = float(x), fy = float(y);
                    Rgb bg = mix(Rgb{10, 10, 18}, Rgb{3, 3, 6}, vy) + tint * (0.03f * glow);
                    // dust in the studio, two depths
                    bg = bg + tint * (0.5f * star_field(fx - dust1, fy, 26.f, 0.05f)) + Rgb{180, 190, 230} * (0.35f * star_field(fx - dust2 + 400, fy, 40.f, 0.03f));
                    const float fl = (fy - (cy + R0 * 1.3f)) / (H * 0.06f), gxp = (fx - cx) / (R0 * 1.7f);
                    if (fl > -1.f) bg = bg + tint * (0.1f * glow * std::exp(-fl * fl - gxp * gxp));  // glow pool below
                    if (!back.empty()) {
                        const float fb = fieldOf(back, false, fx, fy);
                        if (fb >= 0.9f) bg = shade(back, false, fx, fy, fb, bg) * 0.75f + bg * 0.25f;  // further away: a bit dimmer
                    }
                    Rgb col = bg;
                    const float f0 = fieldOf(body, true, fx, fy);
                    if (f0 >= 0.9f) {
                        // parallax from the surface height: its front comes out of the screen in 3D
                        const float h = std::sqrt(std::max(0.f, 1.f - 1.f / f0));
                        const float sx = fx + pz * h;
                        const float f = fieldOf(body, true, sx, fy);
                        if (f >= 0.9f) col = shade(body, true, sx, fy, f, bg);
                    }
                    if (!front.empty()) {  // drops in front of the body: their own layer on top
                        const float ff = fieldOf(front, false, fx, fy);
                        if (ff >= 0.9f) col = shade(front, false, fx, fy, ff, col);
                    }
                    out[x] = pack(col);
                }
            }
        });
        upscale2(small_, c);
    }
};

// --------------------------------------------------------------- Fractal ---
// Endless zoom into the Mandelbrot set towards places full of detail. The zoom speed follows the bass,
// the colours roll with the beat, a drop gives a burst of speed; at the depth limit it flies to a new spot.
class Fractal : public Effect {
    struct Spot { double x, y; };
    int w_ = 0, h_ = 0;
    Canvas small_;
    std::vector<Spot> spots_;
    int spot_ = 0;
    double zoom_ = 0;  // log2 of the magnification
    float hue_ = 0, rot_ = 0, burst_ = 0, fade_ = 1, lo_ = 0;
    float scale_ = 0.5f;  // render resolution relative to the output (adapts to the CPU: deep zooms are expensive)
    std::vector<float> rowMin_;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        spots_ = {{-0.743643887037158704752191506114774, 0.131825904205311970493132056385139},
                  {-0.7746806106269039, -0.1374168856037867},
                  {0.360240443437614363236125244449545, -0.641313061064803174860375015179302},
                  {-1.7685736563152709932817429153295447129341200534055498823375111352827765533646353, -0.00042415572330567138},
                  {-0.10109636384562, 0.95628651080914},
                  {-1.25066, 0.02012}};
        spot_ = int(frand(0, float(spots_.size()) - 0.01f));
        zoom_ = 0;
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt);
        if (v.primary && dt > 0) {
            if (drop_now(a, t, dt)) burst_ = 1.f;
            burst_ *= std::pow(0.3f, fdt);
            zoom_ += fdt * (0.25f + 0.55f * a.bass + 2.2f * burst_);
            hue_ += fdt * (0.02f + 0.1f * a.mid) + (a.beat ? 0.04f * a.beat_strength : 0.f);
            rot_ += fdt * (0.02f + 0.06f * a.mid);
            const double kMax = 34;  // ~1.7e10 – still well inside double precision
            if (zoom_ > kMax - 2) fade_ = float(std::max(0.0, (kMax - zoom_) / 2));
            else fade_ = std::min(1.f, fade_ + fdt);
            if (zoom_ >= kMax) { zoom_ = 0; spot_ = (spot_ + 1 + int(frand(0, 2))) % int(spots_.size()); fade_ = 0; }
        }
        if (v.primary) {  // resize the work canvas if the budget changed it
            int nw = std::max(64, int(w_ * scale_)), nh = std::max(36, int(h_ * scale_));
            if (nw != small_.w || nh != small_.h) small_.resize(nw, nh);
        }
        const auto t0 = std::chrono::steady_clock::now();
        const int W = small_.w, H = small_.h;
        const double scale = 3.0 / std::pow(2.0, zoom_) / H;
        const Spot& sp = spots_[size_t(spot_)];
        const int maxIt = std::clamp(int(90 + 26 * zoom_), 90, 1100);
        const double cr = std::cos(rot_), sr = std::sin(rot_);
        const float pulse = 0.75f + 0.5f * a.bass + 0.4f * a.beat_env;
        rowMin_.assign(size_t(H), 1e9f);
        const float lo = lo_, span = 25.f + 0.12f * maxIt;
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                float& rmin = rowMin_[size_t(y)];
                for (int x = 0; x < W; ++x) {
                    double px = (x - W * 0.5) * scale, py = (y - H * 0.5) * scale;
                    double ccx = sp.x + px * cr - py * sr, ccy = sp.y + px * sr + py * cr;
                    // main cardioid / period-2 bulb: inside, skip the iteration
                    double q = (ccx - 0.25) * (ccx - 0.25) + ccy * ccy;
                    if (q * (q + (ccx - 0.25)) <= 0.25 * ccy * ccy || (ccx + 1) * (ccx + 1) + ccy * ccy <= 0.0625) {
                        out[x] = pack(4, 3, 8);
                        continue;
                    }
                    double zx = 0, zy = 0, zx2 = 0, zy2 = 0;
                    int i = 0;
                    for (; i < maxIt && zx2 + zy2 < 256.0; ++i) {
                        zy = 2 * zx * zy + ccy;
                        zx = zx2 - zy2 + ccx;
                        zx2 = zx * zx; zy2 = zy * zy;
                    }
                    if (i >= maxIt) { out[x] = pack(4, 3, 8); continue; }
                    // smooth iteration count → palette, with a glow towards the set
                    float sm = float(i) + 1.f - float(std::log2(std::log2(zx2 + zy2) * 0.5));
                    rmin = std::min(rmin, sm);
                    float k = std::log2(sm + 1.f) * 0.45f + hue_;
                    float near = std::clamp((sm - lo) / span, 0.f, 1.f);
                    Rgb col = pal(k) * ((0.08f + 1.05f * std::sqrt(near)) * pulse);
                    out[x] = pack(col * fade_);
                }
            }
        });
        if (v.primary) {
            float m = *std::min_element(rowMin_.begin(), rowMin_.end());
            if (m < 1e8f) lo_ = m;
            // keep the fractal under ~12 ms per frame (incl. the second eye in 3D the frame still fits 30 fps)
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            if (ms > 12.0) scale_ = std::max(0.25f, scale_ * 0.93f);
            else if (ms < 6.0) scale_ = std::min(0.5f, scale_ * 1.03f);
        }
        upscale2(small_, c);
    }
};

// ------------------------------------------------------------- Cube wall ---
// A wall of cubes: each column pushes out with its frequency band, beats send ripples through the wall,
// a drop blows it apart and it rebuilds itself. Slow camera sway.
class CubeWall : public Effect {
    static constexpr int kCols = 20, kRows = 11;
    struct Cube { V3 off, vel, axis; float ang, spin, push; };
    struct Ripple { float cx, cy, t0, s; };
    int w_ = 0, h_ = 0;
    std::vector<Cube> cubes_;
    std::vector<Ripple> ripples_;
    // camera shots: every 8 beats the camera flies to a new view (steep from the side, close to one part of
    // the wall, from above/below …); between them it keeps gliding
    struct Shot { float yaw, pitch, dist, tx, ty; };
    Shot from_{0, 0, 26, 0, 0}, to_{0, 0, 26, 0, 0};
    BeatMotion move_;
    BeatPlanner plan_;
    float yaw_ = 0, pitch_ = 0, dist_ = 26, tx_ = 0, ty_ = 0, cam_ = 0, boom_ = -1, glow_ = 0, pull_ = 0;
    double now_ = 0;

    Shot pick() const {
        Shot s;
        const int kind = int(frand(0, 4.99f));
        if (kind == 0) s = {frand(-0.25f, 0.25f), frand(-0.12f, 0.12f), frand(22.f, 28.f), 0, 0};       // wide, from the front
        else if (kind == 1) s = {frand(0.75f, 1.15f) * (frand() < 0.5f ? -1 : 1), frand(-0.2f, 0.2f), frand(18.f, 24.f), frand(-4, 4), 0};  // steep side
        else if (kind == 2) s = {frand(-0.5f, 0.5f), frand(0.35f, 0.55f) * (frand() < 0.5f ? -1 : 1), frand(17.f, 23.f), 0, frand(-2, 2)};   // above / below
        else s = {frand(-0.6f, 0.6f), frand(-0.25f, 0.25f), frand(9.f, 13.f), frand(-7.f, 7.f), frand(-3.f, 3.f)};  // close to one part
        s.dist = std::max(s.dist, 9.f + 9.f * std::fabs(s.yaw));  // never into the wall's near edge
        return s;
    }

    static V3 rot(const V3& p, const V3& ax, float an) {  // Rodrigues
        float c = std::cos(an), s = std::sin(an);
        return p * c + ax.cross(p) * s + ax * (ax.dot(p) * (1 - c));
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h;
        cubes_.assign(kCols * kRows, Cube{});
        for (auto& c : cubes_) c.axis = V3{frand(-1, 1), frand(-1, 1), frand(-1, 1)}.norm();
        ripples_.clear();
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt);
        if (v.primary && dt > 0) {
            now_ = t;
            const bool drop = drop_now(a, t, dt);
            cam_ += fdt * (0.15f + 0.2f * a.mid);
            plan_.tempo(a, t);
            const double before = move_.to;
            move_.update(a, t, plan_.period, 8);
            if (move_.to != before) { from_ = {yaw_, pitch_, dist_, tx_, ty_}; to_ = pick(); }
            const float m = move_.progress(t);
            const float sway = 0.06f * std::sin(cam_ * 0.7f);
            yaw_ = from_.yaw + (to_.yaw - from_.yaw) * m;
            pitch_ = from_.pitch + (to_.pitch - from_.pitch) * m;
            dist_ = from_.dist + (to_.dist - from_.dist) * m;
            tx_ = from_.tx + (to_.tx - from_.tx) * m;
            ty_ = from_.ty + (to_.ty - from_.ty) * m;
            // a build-up pulls the camera in, a drop throws it back
            pull_ = drop ? 10.f : pull_ * std::pow(0.45f, fdt);
            dist_ = std::max(8.f, dist_ * (1.f - 0.3f * a.tension) + pull_);
            yaw_ += sway;
            glow_ = std::max(glow_ * std::pow(0.1f, fdt), a.beat ? 0.4f + 0.6f * a.beat_strength : 0.f);
            if (a.beat) ripples_.push_back({frand(0, kCols - 1.f), frand(0, kRows - 1.f), float(t), 0.4f + 0.8f * a.beat_strength});
            ripples_.erase(std::remove_if(ripples_.begin(), ripples_.end(), [&](const Ripple& r) { return t - r.t0 > 2.5; }), ripples_.end());
            if (drop) {
                boom_ = 0;
                for (auto& q : cubes_) {
                    q.vel = V3{frand(-1, 1), frand(-1, 1), frand(-2.5f, -0.5f)} * frand(4.f, 9.f);
                    q.spin = frand(3.f, 9.f);
                }
            }
            if (boom_ >= 0) boom_ += fdt;
            for (int r = 0; r < kRows; ++r)
                for (int k = 0; k < kCols; ++k) {
                    Cube& q = cubes_[size_t(r * kCols + k)];
                    float b = band_lin(a, (std::fabs(k - (kCols - 1) * 0.5f) / ((kCols - 1) * 0.5f)) * 0.85f);  // bass in the middle
                    float ripple = 0;
                    for (const auto& rp : ripples_) {
                        float d = std::hypot(k - rp.cx, (r - rp.cy) * 1.2f), front = float(t - rp.t0) * 9.f;
                        ripple += rp.s * std::exp(-(d - front) * (d - front) * 0.6f) * std::exp(-float(t - rp.t0) * 1.2f);
                    }
                    float target = b * b * 2.4f * (0.7f + 0.3f * std::sin(r * 0.9f + k * 0.4f)) + ripple * 0.8f +
                                   a.tension * a.tension * 0.6f * hash2(r * 31 + k, int(t * 20));  // trembling before the drop
                    q.push += (target - q.push) * std::min(1.f, fdt * 10.f);
                    if (boom_ >= 0 && boom_ < 1.1f) {  // flying apart
                        q.off = q.off + q.vel * fdt;
                        q.vel = q.vel * std::pow(0.5f, fdt);
                        q.ang += q.spin * fdt;
                    } else {  // pulled back into the wall
                        float k2 = boom_ >= 0 ? 6.f : 12.f;
                        q.vel = q.vel + (q.off * -k2 - q.vel * 4.5f) * fdt;
                        q.off = q.off + q.vel * fdt;
                        q.ang += (0.f - q.ang) * std::min(1.f, fdt * 3.f);
                    }
                }
            if (boom_ > 4) boom_ = -1;
        }
        // camera
        const float D = dist_, f = h_ * 1.1f;
        const float cyw = std::cos(yaw_), syw = std::sin(yaw_), cp = std::cos(pitch_), sp = std::sin(pitch_);
        auto toCam = [&](V3 p) {
            p = p - V3{tx_, ty_, 0};
            V3 q{p.x * cyw + p.z * syw, p.y, -p.x * syw + p.z * cyw};
            return V3{q.x, q.y * cp - q.z * sp, q.y * sp + q.z * cp + D};
        };
        // background: dark with a glow behind the wall
        const Rgb back = pal(0.5f);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &c.px[size_t(y) * w_];
                for (int x = 0; x < w_; ++x) {
                    float dx = (x - w_ * 0.5f) / h_, dy = (y - h_ * 0.5f) / h_;
                    out[x] = pack(Rgb{5, 5, 9} + back * ((0.05f + 0.1f * glow_ + 0.05f * a.bass) * std::exp(-(dx * dx + dy * dy) * 2.5f)));
                }
            }
        });
        struct Draw { float depth; int idx; };
        std::vector<Draw> order;
        const float sz = 1.f, gap = 1.12f;
        for (int i = 0; i < kCols * kRows; ++i) {
            int r = i / kCols, k = i % kCols;
            V3 ctr{(k - (kCols - 1) * 0.5f) * gap, (r - (kRows - 1) * 0.5f) * gap, -cubes_[size_t(i)].push};
            ctr = ctr + cubes_[size_t(i)].off;
            order.push_back({toCam(ctr).z, i});
        }
        std::sort(order.begin(), order.end(), [](const Draw& p, const Draw& q) { return p.depth > q.depth; });
        // corner j: bit 0 = +x, bit 1 = +y, bit 2 = +z. Face fi uses normals[fi]: front (−z, towards the camera),
        // back, bottom, top, left, right – face and normal must match, or the wrong sides get culled when the
        // camera looks from the side or from above.
        static const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
        static const V3 normals[6] = {{0, 0, -1}, {0, 0, 1}, {0, -1, 0}, {0, 1, 0}, {-1, 0, 0}, {1, 0, 0}};
        constexpr int kFront = 0;
        const V3 L = V3{-0.4f, -0.6f, -0.7f}.norm();
        for (const auto& dr : order) {
            const Cube& q = cubes_[size_t(dr.idx)];
            int r = dr.idx / kCols, k = dr.idx % kCols;
            V3 ctr = V3{(k - (kCols - 1) * 0.5f) * gap, (r - (kRows - 1) * 0.5f) * gap, -q.push} + q.off;
            V3 cc = toCam(ctr);
            if (cc.z < 2.f) continue;  // too close: skip instead of a screen-filling polygon
            const float sh = v.shift(std::clamp((cc.z - D) / 8.f, -1.f, 1.f));
            float px[8], py[8];
            V3 cv[8];
            for (int j = 0; j < 8; ++j) {
                V3 lp{(j & 1 ? 0.5f : -0.5f) * sz, (j & 2 ? 0.5f : -0.5f) * sz, (j & 4 ? 0.5f : -0.5f) * sz};
                if (q.ang != 0.f) lp = rot(lp, q.axis, q.ang);
                cv[j] = toCam(ctr + lp);
                float z = std::max(0.5f, cv[j].z);
                px[j] = w_ * 0.5f + cv[j].x / z * f + sh;
                py[j] = h_ * 0.5f + cv[j].y / z * f;
            }
            const float energy = std::min(1.f, q.push / 2.f);
            const Rgb base = pal(float(k) / kCols * 0.6f + float(r) * 0.01f);
            for (int fi = 0; fi < 6; ++fi) {
                V3 nrm = normals[fi];
                if (q.ang != 0.f) nrm = rot(nrm, q.axis, q.ang);
                V3 nc = toCam(ctr + nrm) - cc;  // normal in camera space
                V3 fc = toCam(ctr + nrm * 0.5f);
                if (nc.dot(fc) >= 0) continue;  // facing away
                float lit = std::max(0.f, -nrm.dot(L));
                Rgb col = base * (0.12f + 0.55f * lit) + base * (fi == kFront ? energy * 0.9f + glow_ * 0.3f : 0.f);
                float poly[8];
                for (int j = 0; j < 4; ++j) { poly[j * 2] = px[faces[fi][j]]; poly[j * 2 + 1] = py[faces[fi][j]]; }
                c.fill_poly(poly, 4, col, 1.f);
                if (fi == kFront && energy > 0.15f)
                    for (int j = 0; j < 4; ++j) {
                        int a0 = faces[fi][j], a1 = faces[fi][(j + 1) % 4];
                        c.line(px[a0], py[a0], px[a1], py[a1], 1.f, base * (0.35f * energy));
                    }
            }
        }
    }
};

}  // namespace

std::unique_ptr<Effect> make_liquidmetal() { return std::make_unique<LiquidMetal>(); }
std::unique_ptr<Effect> make_fractal() { return std::make_unique<Fractal>(); }
std::unique_ptr<Effect> make_cubewall() { return std::make_unique<CubeWall>(); }

}  // namespace visualtv::viz::fx
