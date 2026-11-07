// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Abstract / geometric effects: liquid metal, sand patterns on a vibrating plate, fractal flight, cube wall.
#include "viz/fxutil.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <vector>

namespace lgcast::viz::fx {

namespace {

Rgb mix(const Rgb& a, const Rgb& b, float k) { return a * (1 - k) + b * k; }

// ----------------------------------------------------------- Liquid metal ---
// A chrome blob (2D metaballs, shaded as a reflective surface): the spectrum pushes spikes out of it like a
// ferrofluid, satellite drops orbit and get thrown out on the beat, a drop splashes it into many droplets.
class LiquidMetal : public Effect {
    struct Ball { float x, y, vx, vy, r, ang, orbit, speed; };
    int w_ = 0, h_ = 0;
    Canvas small_;
    std::vector<Ball> sats_;
    static constexpr int kSpikes = 24;
    std::array<float, kSpikes> spike_{};  // how far each spike drop is pushed out (its band)
    float spin_ = 0, flash_ = 0, swell_ = 0;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        sats_.clear();
        for (int i = 0; i < 6; ++i)
            sats_.push_back({0, 0, 0, 0, frand(0.035f, 0.065f), frand(0, kTau), frand(0.26f, 0.38f), frand(0.25f, 0.6f) * (i % 2 ? 1 : -1)});
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        const int W = small_.w, H = small_.h;
        const float cx = W * 0.5f, cy = H * 0.47f;
        if (v.primary && dt > 0) {
            const bool drop = drop_now(a, t, dt);
            spin_ += fdt * (0.1f + 0.4f * a.mid);
            flash_ = std::max(flash_ * std::pow(0.05f, fdt), a.beat ? 0.3f + 0.7f * a.beat_strength : 0.f);
            swell_ += ((0.15f + 0.04f * a.bass) - swell_) * std::min(1.f, fdt * 8.f);
            // ferrofluid spikes: small drops around the body, pushed out by their (mirrored) band
            for (int k = 0; k < kSpikes; ++k) {
                float b = band_at(a, float(k) / kSpikes);
                spike_[size_t(k)] += (b * b - spike_[size_t(k)]) * std::min(1.f, fdt * 12.f);
            }
            for (auto& s : sats_) {  // orbit; beats throw them outwards, they drift back
                s.ang += s.speed * fdt * (1.f + a.mid);
                if (a.beat) s.orbit += 0.06f + 0.12f * a.beat_strength;
                if (drop) { s.orbit += 0.5f; s.vx = frand(-0.8f, 0.8f); s.vy = frand(-1.2f, -0.3f); }
                s.orbit += (0.3f - s.orbit) * std::min(1.f, fdt * 1.5f);
                s.vx *= std::pow(0.2f, fdt); s.vy *= std::pow(0.2f, fdt);
                s.x += s.vx * fdt; s.y += s.vy * fdt;
                s.x *= std::pow(0.3f, fdt); s.y *= std::pow(0.3f, fdt);
            }
            if (drop) {  // splash: extra droplets that fly out and fall back in
                for (int i = 0; i < 14; ++i) {
                    float an = frand(0, kTau), sp = frand(0.5f, 1.3f);
                    sats_.push_back({0, 0, std::cos(an) * sp, std::sin(an) * sp, frand(0.015f, 0.035f), an, 0.2f, 0});
                }
            }
            while (sats_.size() > 6 && std::fabs(sats_.back().vx) + std::fabs(sats_.back().vy) < 0.05f &&
                   std::fabs(sats_.back().x) + std::fabs(sats_.back().y) < 0.05f)
                sats_.pop_back();
        }
        // ball centres in small-canvas pixels
        struct B { float x, y, r2; };
        std::vector<B> bs;
        for (const auto& s : sats_) {
            float ox = std::cos(s.ang) * s.orbit + s.x, oy = std::sin(s.ang) * s.orbit * 0.75f + s.y;
            bs.push_back({cx + ox * H, cy + oy * H, (s.r * H) * (s.r * H)});
        }
        const float R0 = swell_ * H;
        for (int k = 0; k < kSpikes; ++k) {
            float th = kTau * k / kSpikes + spin_, e = spike_[size_t(k)];
            float d = R0 * (1.02f + 0.75f * e + 0.03f * std::sin(ft * 2.f + k));  // on the rim, pushed out
            float r = R0 * (0.1f + 0.06f * e);
            bs.push_back({cx + std::cos(th) * d, cy + std::sin(th) * d, r * r});
        }
        auto field = [&](float x, float y) {
            float dx = x - cx, dy = y - cy, d2 = dx * dx + dy * dy + 1e-3f;
            float f = R0 * R0 / d2;
            for (const auto& b : bs) {
                float ex = x - b.x, ey = y - b.y;
                f += b.r2 / (ex * ex + ey * ey + 1e-3f);
            }
            return f;
        };
        const Rgb tint = pal(0.5f), c1 = pal(0.1f), c2 = pal(0.4f), c3 = pal(0.75f);
        const float glow = 0.6f + 0.6f * a.level + 0.8f * flash_;
        // environment seen in the chrome: soft boxes above, coloured horizon, dark floor
        auto env = [&](float rx, float ry, float rz) {
            Rgb e = ry < 0 ? mix(Rgb{20, 22, 30}, Rgb{6, 6, 10}, std::min(1.f, -ry * 1.5f))
                           : mix(Rgb{14, 12, 18}, Rgb{2, 2, 4}, std::min(1.f, ry * 2.f));
            e = e + tint * (0.18f * glow * smoothstep(0.3f, 1.f, rz));  // the lit room behind the viewer
            float hz = std::exp(-ry * ry * 40.f);  // horizon band in three palette colours
            float side = std::atan2(rx, rz + 1e-3f) / kTau + 0.5f;
            e = e + (side < 0.33f ? c1 : side < 0.66f ? c2 : c3) * (hz * 0.55f * glow);
            float box = smoothstep(0.55f, 0.75f, -ry) * smoothstep(0.35f, 0.15f, std::fabs(rx));
            e = e + Rgb{235, 238, 255} * (box * (1.1f + 0.6f * flash_));
            return e;
        };
        const float sh = v.shift(-0.2f) * 0.5f;
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                const float vy = float(y) / H;
                for (int x = 0; x < W; ++x) {
                    const float px = x - sh;
                    Rgb bg = mix(Rgb{10, 10, 16}, Rgb{3, 3, 6}, vy) + tint * (0.03f * glow);
                    // soft shadow / reflection pool under the blob
                    float fl = (y - (cy + R0 * 1.25f)) / (H * 0.06f), fx = (px - cx) / (R0 * 1.6f);
                    if (fl > -1.f) bg = bg + tint * (0.08f * glow * std::exp(-fl * fl - fx * fx));
                    float f = field(px, float(y));
                    if (f < 0.9f) { out[x] = pack(bg); continue; }
                    // surface height: sqrt(1 - 1/f) is exactly a sphere for a single ball, merges smoothly
                    auto hgt = [&](float qx, float qy) { return std::sqrt(std::max(0.f, 1.f - 1.f / field(qx, qy))) * R0; };
                    float gx = (hgt(px + 1.f, float(y)) - hgt(px - 1.f, float(y))) * 0.5f;
                    float gy = (hgt(px, float(y) + 1.f) - hgt(px, float(y) - 1.f)) * 0.5f;
                    float nx = -gx, ny = -gy, nz = 1.f, l = std::sqrt(nx * nx + ny * ny + nz * nz);
                    nx /= l; ny /= l; nz /= l;
                    // reflect the view ray (0,0,1) at the normal
                    float rx = 2 * nz * nx, ry = 2 * nz * ny, rz = 2 * nz * nz - 1;
                    Rgb col = env(rx, ry, rz) * 0.9f + tint * 0.06f;
                    float fres = std::pow(1.f - nz, 3.f);
                    col = col + Rgb{200, 210, 255} * (fres * 0.25f);
                    float alpha = smoothstep(0.9f, 1.15f, f);  // antialiased edge
                    out[x] = pack(mix(bg, col, alpha));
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
        static const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
        static const V3 normals[6] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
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
                Rgb col = base * (0.12f + 0.55f * lit) + base * (fi == 4 ? energy * 0.9f + glow_ * 0.3f : 0.f);
                float poly[8];
                for (int j = 0; j < 4; ++j) { poly[j * 2] = px[faces[fi][j]]; poly[j * 2 + 1] = py[faces[fi][j]]; }
                c.fill_poly(poly, 4, col, 1.f);
                if (fi == 4 && energy > 0.15f)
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

}  // namespace lgcast::viz::fx
