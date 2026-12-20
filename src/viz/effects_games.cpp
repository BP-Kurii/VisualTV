// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Game-like visualizations:
//   Beat-Ansturm     – orbs, jellyfish and long "bass snakes" fly in on the beat (some on curved paths) and
//                      burst just in front of the camera; the camera looks around, highs light up floor and sky.
//   Weltraum-Shooter – a side-scrolling space shooter: asteroids, enemy ships and shots arrive with the beat,
//                      the ship dodges and fires exactly on it; parallax stars, Milky Way and planets behind.
#include "viz/fxutil.hpp"
#include "viz/text.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace visualtv::viz::fx {

namespace {

inline float fract(float x) { return x - std::floor(x); }
inline float ease(float u) { u = std::clamp(u, 0.f, 1.f); return u * u * u * (u * (u * 6 - 15) + 10); }
inline float avg_bands(const Analysis& a, int b0, int b1) {
    float s = 0;
    for (int b = b0; b < b1; ++b) s += a.bands[b];
    return s / float(b1 - b0);
}

// ================================================================ Beat-Ansturm ===

class Orbs : public Effect {
    struct Thing {
        int kind;               // 0 orb, 1 jellyfish, 2 chain (held bass note)
        V3 start, local, bend;  // start (world), hit point (camera space), curve offset (world)
        double t0, T, key;      // spawn, hit, beat key (for the growing length)
        float size, hue, spin;
        bool lead;              // first object of its beat: becomes a chain if the bass holds
        int segs = 1, popped = 0;
    };
    struct Spark { V3 p, v; Rgb col; float life, max, size; };
    struct Ring { V3 p; Rgb col; float life, max, size; };
    struct Ripple { float x, z, age; Rgb col; };
    static constexpr float kCamH = 1.8f, kGap = 0.065f, kCell = 2.2f;

    int w_ = 0, h_ = 0;
    float u_ = 1, Fo_ = 600;
    NoiseTex tex_;
    std::vector<Thing> things_;
    std::vector<Spark> sparks_;
    std::vector<Ring> rings_;
    std::vector<Ripple> ripples_;
    BeatPlanner planner_;
    // camera: looks around (±45° to the side, up to ~22° up), sometimes quick, sometimes slow
    float yaw_ = 0, pitch_ = 0.08f, roll_ = 0, fromYaw_ = 0, toYaw_ = 0, fromPitch_ = 0.08f, toPitch_ = 0.08f;
    double moveT0_ = 0, moveDur_ = 1, nextMove_ = 4;
    V3 R_{1, 0, 0}, U_{0, 1, 0}, F_{0, 0, 1};
    float scroll_ = 0, flash_ = 0, floorFlash_ = 0, beatGlow_ = 0;
    Rgb flashCol_{};

    void basis() {
        float cy = std::cos(yaw_), sy = std::sin(yaw_), cp = std::cos(pitch_), sp = std::sin(pitch_);
        V3 f{sy * cp, sp, cy * cp}, r{cy, 0, -sy};
        V3 u = f.cross(r);
        float cr = std::cos(roll_), sr = std::sin(roll_);
        R_ = r * cr + u * sr;
        U_ = u * cr - r * sr;
        F_ = f;
    }
    V3 fromCam(const V3& l) const { return R_ * l.x + U_ * l.y + F_ * l.z; }
    bool project(const V3& p, const View& v, float& sx, float& sy, float& z) const {
        z = p.dot(F_);
        if (z < 0.15f) return false;
        float d = std::clamp((z - 6.f) / 8.f, -1.f, 1.f);
        sx = w_ * 0.5f + p.dot(R_) / z * Fo_ + v.shift(d);
        sy = h_ * 0.5f - p.dot(U_) / z * Fo_;
        return true;
    }
    V3 pos(const Thing& th, double tt) const {
        float u = float((tt - th.t0) / std::max(1e-3, th.T - th.t0));
        if (u > 0 && u < 1) {
            // pace: the on-screen size grows more evenly (linear in 1/distance), so the objects are visible
            // well before the beat instead of popping up just before it
            float d0 = th.start.len(), d1 = th.local.len();
            float dp = 1.f / (1.f / d0 + u * (1.f / d1 - 1.f / d0));
            u = 0.4f * u + 0.6f * (d0 - dp) / (d0 - d1);
        }
        V3 E = fromCam(th.local);
        V3 C = (th.start + E) * 0.5f + th.bend;
        float a = 1 - u;
        return th.start * (a * a) + C * (2 * a * u) + E * (u * u);
    }
    Rgb colorOf(const Thing& th, const Palette& pal) const {
        Rgb c = pal(th.hue);
        float m = std::max(c.r, std::max(c.g, c.b));
        return m > 1 ? c * (235.f / m) : Rgb{200, 200, 255};  // full brightness, keeps the hue
    }

    void burst(const V3& p, const Rgb& col, float size, const V3& vel, float power) {
        int n = int(34 + 30 * power);
        for (int i = 0; i < n; ++i) {
            V3 d{frand(-1, 1), frand(-1, 1), frand(-1, 1)};
            d = d.norm();
            float sp = frand(1.f, 4.5f) * (0.6f + power);
            sparks_.push_back({p, d * sp + vel * 0.2f, col * frand(0.7f, 1.25f), 0, frand(0.45f, 0.95f), frand(0.6f, 1.5f) * size});
        }
        for (int i = 0; i < 6; ++i)  // a few white-hot sparks
            sparks_.push_back({p, V3{frand(-1, 1), frand(-1, 1), frand(-1, 1)}.norm() * frand(2, 5), Rgb{255, 255, 255}, 0, 0.3f, size * 1.2f});
        rings_.push_back({p, col, 0, 0.42f, size});
        if (ripples_.size() < 14) ripples_.push_back({p.x, p.z + scroll_, 0, col});
        flash_ = std::min(1.f, flash_ + 0.18f * power);
        flashCol_ = col;
    }

    void plan(const Analysis& a, double t) {
        const float period = planner_.period, bpm = planner_.bpm();
        const double want = std::clamp(3.0 * period, 0.85, 1.9);  // faster music → faster flight
        planner_.plan(a, t, want, [&](double T, float s, float len, float tone, double key) {
            int n = std::min(4, 1 + (s > 0.55f) + (bpm >= 118) + (bpm >= 140));
            for (int k = 0; k < n; ++k) {
                Thing th{};
                th.T = T;
                th.t0 = std::min(T - 0.3, std::max(t, T - want * frand(0.9f, 1.1f)));
                th.key = key;
                th.lead = k == 0;
                th.kind = k == 0 && len > 0.4f ? 2 : frand() < 0.22f ? 1 : 0;
                th.segs = th.kind == 2 ? std::clamp(int(len / kGap) + 1, 2, 40) : 1;
                // from the sides, from above, from the front
                float r = frand(), az, el;
                if (r < 0.25f) az = frand(-1.4f, -0.6f), el = frand(-0.05f, 0.5f);
                else if (r < 0.5f) az = frand(0.6f, 1.4f), el = frand(-0.05f, 0.5f);
                else if (r < 0.8f) az = frand(-0.7f, 0.7f), el = frand(0.55f, 1.0f);
                else az = frand(-0.5f, 0.5f), el = frand(0.f, 0.35f);
                az += yaw_ * 0.5f;
                th.start = V3{std::sin(az) * std::cos(el), std::sin(el), std::cos(az) * std::cos(el)} * frand(17, 23);
                // hit points spread over the view, a little in front of the camera
                float lane = n > 1 ? (k + frand(0.2f, 0.8f)) / n : frand(0.2f, 0.8f);
                th.local = {-1.45f + 2.9f * lane, frand(-0.75f, 0.95f), frand(2.2f, 3.0f)};
                V3 E = fromCam(th.local);
                V3 side = (E - th.start).cross(V3{frand(-1, 1), frand(-1, 1), frand(-1, 1)}).norm();
                th.bend = side * (frand() < 0.32f ? frand(3.5f, 7.f) : frand(0.f, 1.2f));  // some curve balls
                th.size = frand(0.2f, 0.3f) * (0.85f + 0.4f * s) * (th.kind == 1 ? 1.25f : 1.f);
                th.hue = tone * 0.55f + frand(-0.07f, 0.07f) + 0.17f * k;
                th.spin = frand(0, kTau);
                things_.push_back(th);
            }
        });
    }

    // translucent jellyfish bell, its dome pointing along (mx, my)
    void jellyBell(Canvas& c, float sx, float sy, float rad, float mx, float my, const Rgb& col, float pulse, float alpha) {
        const float rx = rad * (1.f + 0.15f * pulse), ra = rad * (1.f - 0.18f * pulse);
        int R = int(rad * 1.4f) + 2;
        int x0 = std::max(0, int(sx) - R), x1 = std::min(w_ - 1, int(sx) + R);
        int y0 = std::max(0, int(sy) - R), y1 = std::min(h_ - 1, int(sy) + R);
        for (int y = y0; y <= y1; ++y) {
            Pixel* row = &c.px[size_t(y) * w_];
            for (int x = x0; x <= x1; ++x) {
                float dx = x + 0.5f - sx, dy = y + 0.5f - sy;
                float al = (dx * mx + dy * my) / ra, ac = (-dx * my + dy * mx) / rx;  // along / across
                if (al < -0.4f) continue;
                // dome in front, frilled rim at the back
                float edge = al >= 0 ? al * al + ac * ac : ac * ac + std::max(0.f, -al - 0.25f * (0.5f + 0.5f * std::sin(ac * 14.f))) * 6.f;
                if (edge >= 1.f) continue;
                float rim = std::pow(edge, 2.5f);
                float inner = std::exp(-((al - 0.25f) * (al - 0.25f) + ac * ac * 0.6f) * 9.f);  // glowing core
                Rgb add = col * (alpha * (0.12f + 0.75f * rim + 0.55f * inner)) * (1.f - smoothstep(0.85f, 1.f, edge));
                Rgb o = unpack(row[x]);
                row[x] = pack(o + add);
            }
        }
    }
    // shaded glowing orb
    void orb(Canvas& c, float sx, float sy, float rad, const Rgb& col, float alpha, float spin) {
        c.splat(sx, sy, std::max(rad * 2.6f, 4.f * u_ + 2.f), col * (0.28f * alpha));
        if (rad < 1.3f) { c.splat(sx, sy, 1.6f, col * alpha); return; }
        int R = int(rad) + 2;
        int x0 = std::max(0, int(sx) - R), x1 = std::min(w_ - 1, int(sx) + R);
        int y0 = std::max(0, int(sy) - R), y1 = std::min(h_ - 1, int(sy) + R);
        const float lx = -0.42f, ly = -0.55f, lz = -0.72f;
        for (int y = y0; y <= y1; ++y) {
            Pixel* row = &c.px[size_t(y) * w_];
            for (int x = x0; x <= x1; ++x) {
                float nx = (x + 0.5f - sx) / rad, ny = (y + 0.5f - sy) / rad, r2 = nx * nx + ny * ny;
                if (r2 >= 1.f) continue;
                float nz = -std::sqrt(1.f - r2);
                float lit = std::max(0.f, nx * lx + ny * ly + nz * lz);
                float hx = lx, hy = ly, hz = lz - 1.f;  // half vector (viewer at -z)
                float hl = std::sqrt(hx * hx + hy * hy + hz * hz);
                float spec = std::pow(std::max(0.f, (nx * hx + ny * hy + nz * hz) / hl), 28.f);
                float swirl = tex_.at(std::atan2(ny, nx) * 20.f + spin * 12.f, r2 * 60.f + spin * 9.f);
                float rim = r2 * r2;
                Rgb s = col * (0.12f + 0.75f * lit + 0.25f * swirl + 0.9f * rim) + Rgb{255, 255, 255} * (0.9f * spec);
                float k = alpha * (1.f - smoothstep(0.86f, 1.f, std::sqrt(r2)));
                Rgb o = unpack(row[x]);
                row[x] = pack(o * (1 - k) + s * k);
            }
        }
    }

    void background(Canvas& c, const Analysis& a, const Palette& pal, float ft, const View& v) {
        const float hi = avg_bands(a, 40, Analysis::kBands), umid = avg_bands(a, 24, 40);
        const Rgb gridCol = pal(0.58f), horCol = pal(0.82f), skyLow = pal(0.85f) * 0.10f + Rgb{6, 4, 14};
        float pillar[16];
        for (int k = 0; k < 16; ++k) pillar[k] = a.bands[std::min(Analysis::kBands - 1, 26 + k * 2)];
        const int tstep = int(ft * 7.f);
        const float flash = floorFlash_, glow = beatGlow_;
        const Rgb tint = flashCol_ * (0.05f * flash_);  // every burst tints the whole picture a little
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                const float vy = (h_ * 0.5f - y) / Fo_;
                V3 dc = (F_ + U_ * vy).norm();
                float shift;
                if (dc.y < -0.01f) shift = v.shift(std::clamp((kCamH / -dc.y - 6.f) / 8.f, -1.f, 1.f));
                else shift = v.shift(1.f);
                Pixel* row = &c.px[size_t(y) * w_];
                for (int x = 0; x < w_; ++x) {
                    V3 d = R_ * ((x - shift - w_ * 0.5f) / Fo_) + U_ * vy + F_;
                    d = d * (1.f / d.len());
                    Rgb col;
                    if (d.y < 0) {
                        float tt = kCamH / -d.y;
                        float fx = d.x * tt, fz = d.z * tt + scroll_;
                        float fog = std::exp(-tt / 32.f);
                        float foot = tt * tt / (kCamH * Fo_) + 0.01f;  // pixel footprint on the floor
                        float gx = fract(fx / kCell), gz = fract(fz / kCell);
                        float dl = std::min(std::min(gx, 1 - gx), std::min(gz, 1 - gz)) * kCell;
                        float lw = std::max(0.035f, foot);
                        float line = (1.f - smoothstep(0.f, lw, dl)) * std::min(1.f, 0.05f / lw);
                        col = Rgb{5, 5, 11} + gridCol * (line * (0.22f + 1.3f * umid + 0.6f * glow));
                        // tiles sparkle with the highs
                        int cx = int(std::floor(fx / kCell)), cz = int(std::floor(fz / kCell));
                        float hs = hash2(cx * 7 + tstep, cz * 13 - tstep);
                        if (hs < hi * 0.13f) col = col + pal(hash2(cx, cz)) * (0.28f * hi * std::min(1.f, 0.3f / foot));
                        // rings spreading from the bursts
                        for (const auto& rp : ripples_) {
                            float dx = fx - rp.x, dz = fz - rp.z, dist = std::sqrt(dx * dx + dz * dz);
                            float r = rp.age * 7.f, q = (dist - r) / 0.45f;
                            if (q > -3 && q < 3) col = col + rp.col * (0.55f * std::exp(-q * q) * (1.f - rp.age / 1.4f));
                        }
                        col = col * fog + horCol * ((1 - fog) * 0.16f) + Rgb{255, 255, 255} * (flash * 0.12f * fog);
                        col = col + horCol * (0.35f * std::exp(d.y * 30.f));  // horizon glow reflected
                    } else {
                        float up = std::sqrt(d.y);
                        col = skyLow * (1 - up) + Rgb{2, 2, 7} * up;
                        col = col + horCol * (std::exp(-d.y * 35.f) * (0.35f + 0.9f * a.mid + 0.4f * glow));
                        // light pillars all around the horizon, each one a band of the upper mids/highs
                        float az = std::atan2(d.x, d.z);
                        float fk = (az + 3.14159f) / kTau * 16.f;
                        int k = int(fk) & 15;
                        float da = (fract(fk) - 0.5f) * (kTau / 16.f);
                        float pv = pillar[k];
                        float beam = std::exp(-da * da / (0.0006f + 0.0012f * pv)) * pv * std::exp(-d.y * (2.5f - 1.5f * pv));
                        col = col + pal(k / 16.f) * (0.75f * beam);
                        // drifting haze that flickers with the highs
                        float hz = tex_.at(az * 40.f + ft * 3.f, d.y * 140.f - ft * 2.f);
                        col = col + horCol * (hz * hz * (0.05f + 0.3f * hi) * (1.f - up));
                    }
                    row[x] = pack(col + tint);
                }
            }
        });
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        Fo_ = h * 0.82f;
        tex_ = NoiseTex::make(256, 4, 811);
        things_.clear(); sparks_.clear(); rings_.clear(); ripples_.clear();
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            // --- camera
            bool drop = false;
            for (int i = 0; i < a.drops_n; ++i) drop |= a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - dt < a.drop_impact[i];
            bool quick = drop || (a.beat && a.beat_strength > 0.8f && frand() < 0.2f);
            if (t >= nextMove_ || quick) {
                fromYaw_ = yaw_; fromPitch_ = pitch_;
                toYaw_ = frand() < 0.25f ? 0.f : frand(-0.78f, 0.78f);
                toPitch_ = frand() < 0.4f ? frand(0.f, 0.12f) : frand(0.12f, 0.38f);
                moveT0_ = t;
                moveDur_ = quick || frand() < 0.3f ? frand(0.25f, 0.55f) : frand(1.5f, 4.f);
                nextMove_ = t + moveDur_ + frand(1.5f, 6.f);
            }
            float e = ease(float((t - moveT0_) / moveDur_));
            float ny = fromYaw_ + (toYaw_ - fromYaw_) * e;
            float vyaw = (ny - yaw_) / fdt;
            yaw_ = ny;
            pitch_ = fromPitch_ + (toPitch_ - fromPitch_) * e + 0.012f * std::sin(ft * 0.9f);
            roll_ += (std::clamp(-vyaw * 0.05f, -0.18f, 0.18f) - roll_) * std::min(1.f, fdt * 6.f);
            basis();

            plan(a, t);
            // held bass: the beat's first object becomes a long chain
            for (auto& th : things_) {
                if (!th.lead || th.kind == 1) continue;
                int i = BeatPlanner::find(a, th.key);
                if (i < 0) continue;
                int segs = std::clamp(int(a.upcoming_len[i] / kGap) + 1, 1, 40);
                if (a.upcoming_len[i] > 0.4f) th.kind = 2;
                if (th.kind == 2) th.segs = std::max(th.segs, segs);
            }
            // --- bursts on arrival
            for (auto& th : things_) {
                Rgb col = colorOf(th, pal);
                const double span = th.T - th.t0;
                while (th.popped < th.segs) {
                    double arrive = th.T + th.popped * kGap;
                    if (t < arrive && !(drop && t >= th.t0)) break;
                    double tt = std::min(t, arrive);
                    V3 p = pos(th, tt - th.popped * kGap), q = pos(th, tt - th.popped * kGap - 0.02);
                    float sz = th.size * (th.popped ? 0.75f : 1.f);
                    burst(p, col, sz, (p - q) * (1.f / 0.02f), th.popped ? 0.45f : 0.9f);
                    ++th.popped;
                }
                (void)span;
            }
            things_.erase(std::remove_if(things_.begin(), things_.end(), [](const Thing& th) { return th.popped >= th.segs; }), things_.end());
            for (auto& s : sparks_) {
                s.life += fdt;
                s.p = s.p + s.v * fdt;
                s.v = s.v * std::pow(0.3f, fdt);
                s.v.y -= 1.2f * fdt;
            }
            sparks_.erase(std::remove_if(sparks_.begin(), sparks_.end(), [](const Spark& s) { return s.life >= s.max; }), sparks_.end());
            for (auto& r : rings_) r.life += fdt;
            rings_.erase(std::remove_if(rings_.begin(), rings_.end(), [](const Ring& r) { return r.life >= r.max; }), rings_.end());
            for (auto& r : ripples_) r.age += fdt;
            ripples_.erase(std::remove_if(ripples_.begin(), ripples_.end(), [](const Ripple& r) { return r.age >= 1.4f; }), ripples_.end());
            scroll_ -= fdt * (1.5f + 60.f / std::max(0.25f, planner_.period) / 30.f + 3.f * a.bass);
            flash_ *= std::pow(0.02f, fdt);
            floorFlash_ = std::max(floorFlash_ * std::pow(0.05f, fdt), drop ? 1.f : 0.f);
            beatGlow_ = std::max(beatGlow_ * std::pow(0.03f, fdt), a.beat ? a.beat_strength : 0.f);
        }

        background(c, a, pal, ft, v);

        // --- flying things, far to near
        struct Item { float z; size_t i; };
        std::vector<Item> order;
        for (size_t i = 0; i < things_.size(); ++i) {
            if (t < things_[i].t0) continue;
            order.push_back({pos(things_[i], t).dot(F_), i});
        }
        std::sort(order.begin(), order.end(), [](const Item& x, const Item& y) { return x.z > y.z; });
        float sx, sy, z;
        for (const auto& it : order) {
            const Thing& th = things_[it.i];
            Rgb col = colorOf(th, pal);
            const float span = float(th.T - th.t0);
            float u = float(t - th.t0) / span;
            float alpha = std::min(1.f, u * 6.f + 0.1f);
            if (th.kind == 2) {  // chain: segments follow the head on the same path, linked by a glowing beam
                // the head is nearest (it bursts first): beams first, then the segments far → near, so a nearer
                // segment is never covered by one further back
                struct Seg { float x, y, r, z; int k; };
                Seg segs[40];  // th.segs is at most 40
                int n = 0;
                for (int k = th.popped; k < th.segs && n < 40; ++k) {
                    double tk = t - k * kGap;
                    if (tk < th.t0) break;
                    V3 p = pos(th, tk);
                    if (!project(p, v, sx, sy, z)) continue;
                    segs[n++] = {sx, sy, th.size * (k ? 0.72f : 1.f) / z * Fo_, z, k};
                }
                for (int i = 1; i < n; ++i)
                    c.line(segs[i - 1].x, segs[i - 1].y, segs[i].x, segs[i].y, std::max(1.f, std::min(segs[i - 1].r, segs[i].r) * 0.45f),
                           col * (0.35f * alpha));
                std::sort(segs, segs + n, [](const Seg& a2, const Seg& b2) { return a2.z > b2.z; });
                for (int i = 0; i < n; ++i)
                    orb(c, segs[i].x, segs[i].y, segs[i].r, col * (segs[i].k ? 0.85f : 1.f), alpha, th.spin + ft * 2.f + segs[i].k * 0.4f);
                continue;
            }
            V3 p = pos(th, t);
            if (!project(p, v, sx, sy, z)) continue;
            const float swell = smoothstep(float(th.T) - 0.12f, float(th.T), ft);  // tension right before it bursts
            float rad = th.size / z * Fo_ * (1.f + 0.25f * swell);
            col = col * (1.f + 0.5f * swell);
            if (th.kind == 0) {
                orb(c, sx, sy, rad, col, alpha, th.spin + ft * 1.5f);
            } else {  // jellyfish: tentacles trail along the path behind the pulsing bell
                V3 q = pos(th, t - 0.04);
                float qx, qy, qz;
                float mx = 0, my = -1;
                if (project(q, v, qx, qy, qz)) {
                    float l = std::hypot(sx - qx, sy - qy);
                    if (l > 0.3f) { mx = (sx - qx) / l; my = (sy - qy) / l; }
                }
                float pulse = 0.5f + 0.5f * std::sin(ft * 9.f + th.spin);
                for (int tn = 0; tn < 6; ++tn) {
                    float ang = th.spin + tn * (kTau / 6);
                    float lx = 0, ly = 0;
                    for (int k = 0; k <= 12; ++k) {
                        double tk = std::max(th.t0, t - k * 0.03);
                        float wv = std::sin(ft * 7.f + k * 0.6f + tn) * 0.25f;
                        V3 off = (R_ * std::cos(ang + wv) + U_ * std::sin(ang + wv)) * (th.size * 0.55f);
                        V3 tp = pos(th, tk) + off;
                        float tx, ty, tz;
                        if (!project(tp, v, tx, ty, tz)) break;
                        if (k) c.line(lx, ly, tx, ty, std::max(0.7f, rad * 0.06f), col * (0.55f * alpha * (1.f - k / 13.f)));
                        lx = tx; ly = ty;
                    }
                }
                c.splat(sx, sy, rad * 2.4f, col * (0.22f * alpha));
                jellyBell(c, sx, sy, rad, mx, my, col, pulse, alpha);
            }
        }
        // --- bursts: shock rings and sparks
        for (const auto& r : rings_) {
            if (!project(r.p, v, sx, sy, z)) continue;
            float q = r.life / r.max;
            float rad = r.size * (1.f + 3.2f * std::sqrt(q)) / z * Fo_;
            c.circle(sx, sy, rad, std::min(1.f + 2.5f * u_, std::max(1.f, rad * 0.04f)), r.col * (0.8f * (1 - q) * (1 - q)));
            if (q < 0.25f) c.splat(sx, sy, std::min(rad * 1.2f, h_ * 0.25f), (r.col * 0.5f + Rgb{255, 255, 255} * 0.5f) * (0.6f * (1 - q / 0.25f)));
        }
        for (const auto& s : sparks_) {
            float x1, y1, z1, x0, y0, z0;
            if (!project(s.p, v, x1, y1, z1) || z1 < 0.7f) continue;
            float k = 1.f - s.life / s.max;
            if (!project(s.p - s.v * 0.035f, v, x0, y0, z0)) { x0 = x1; y0 = y1; }
            float rad = std::clamp(s.size * 0.1f / z1 * Fo_, 0.8f, 1.f + 3.f * u_);
            c.line(x0, y0, x1, y1, rad, s.col * (0.9f * k));
        }
    }
};

// ============================================================ Weltraum-Shooter ===

class Shooter : public Effect {
    // --- flat-shaded 3D meshes (ship, fighters), painter's order, orthographic
    struct Face { int i[4]; int n; Rgb col; float gloss; };
    struct Mesh { std::vector<V3> v; std::vector<Face> f; };
    struct Rock {
        float x, y, vx, vy, r, rot, vr, shade;
        float amp[3], ph[3];
        int layer;        // 0 game plane, 1 far behind (small, dark), -1 close in front (fast, big)
        bool aimed;       // flies through the ship's spot on a beat
        bool dead = false;
    };
    struct Enemy {
        int kind;         // 0 fighter, 1 saucer
        double te;        // entry time
        float by, amp, freq, holdX, speed, hold, hue;
        double dieT = -1; // planned destruction (a beat)
        bool dead = false;
        int id = 0;
    };
    struct Shot {         // straight shot from (x0,y0) at t0 to (x1,y1) at t1 (continues beyond if `through`)
        float x0, y0, x1, y1;
        double t0, t1;
        Rgb col;
        bool player, through;
        int target;       // enemy index hit at t1 (-1 none)
    };
    struct Pending { int kind; double tf, T; int target; float aimY; };  // 0 player shot, 1 enemy plasma; target = enemy id
    struct Particle { float x, y, vx, vy, life, max, size; Rgb col; };
    struct Shock { float x, y, life, max, size; Rgb col; };
    struct Star { float x, y, b; };
    struct Planet { float x, y, r, hue, tilt, par; bool ring; };

    int w_ = 0, h_ = 0, BW_ = 0;
    float u_ = 1;
    NoiseTex tex_, dust_;
    Canvas bg_;
    Mesh ship_, fighter_;
    std::vector<Rock> rocks_;
    std::vector<Enemy> enemies_;
    std::vector<Shot> shots_;
    std::vector<Pending> pending_;
    std::vector<Particle> parts_;
    std::vector<Shock> shocks_;
    std::vector<Star> stars_[3];
    std::vector<Planet> planets_;
    BeatPlanner planner_;
    float shipX_ = 0, shipY_ = 0, shipV_ = 0, shipTarget_ = 0, planY_ = 0, roll_ = 0;
    std::vector<std::pair<double, float>> dodges_;  // (time, new y)
    double lastDodge_ = 0, nextWave_ = 2, nextRock_ = 0.5, nextBgRock_ = 0.2, lastAmbientShot_ = 0;
    float bgX_ = 0, speed_ = 1, hyper_ = 0, charge_ = 0, beam_ = 0, flash_ = 0, shield_ = 0;
    long score_ = 0, shown_ = 0;
    int nextId_ = 1;
    const Enemy* enemy(int id) const {
        for (const auto& e : enemies_) if (e.id == id) return &e;
        return nullptr;
    }
    GrayImage digits_, label_;
    std::vector<std::pair<int, int>> dglyph_;

    // ---------------------------------------------------------------- meshes
    struct Sec { float x, top, bot, hw, mid; };
    static void hull(Mesh& m, const std::vector<Sec>& s, const Rgb& upper, const Rgb& lower, const Rgb& rear) {
        int base = int(m.v.size());
        for (const auto& q : s) {
            m.v.push_back({q.x, q.top, 0});
            m.v.push_back({q.x, q.mid, q.hw});
            m.v.push_back({q.x, q.bot, 0});
            m.v.push_back({q.x, q.mid, -q.hw});
        }
        for (size_t i = 0; i + 1 < s.size(); ++i) {
            int a = base + int(i) * 4, b = a + 4;
            m.f.push_back({{a, a + 1, b + 1, b}, 4, upper, 0.5f});
            m.f.push_back({{a + 1, a + 2, b + 2, b + 1}, 4, lower, 0.2f});
            m.f.push_back({{a + 2, a + 3, b + 3, b + 2}, 4, lower, 0.2f});
            m.f.push_back({{a + 3, a, b, b + 3}, 4, upper, 0.5f});
        }
        int l = base + int(s.size() - 1) * 4;
        m.f.push_back({{l, l + 1, l + 2, l + 3}, 4, rear, 0.f});
    }
    static void quad(Mesh& m, V3 a, V3 b, V3 c, V3 d, const Rgb& col, float gloss = 0.3f) {
        int i = int(m.v.size());
        m.v.insert(m.v.end(), {a, b, c, d});
        m.f.push_back({{i, i + 1, i + 2, i + 3}, 4, col, gloss});
    }
    static void tri(Mesh& m, V3 a, V3 b, V3 c, const Rgb& col, float gloss = 0.3f) {
        int i = int(m.v.size());
        m.v.insert(m.v.end(), {a, b, c});
        m.f.push_back({{i, i + 1, i + 2, 0}, 3, col, gloss});
    }
    void buildMeshes(const Palette& pal) {
        ship_ = {};
        Rgb white{205, 210, 222}, grey{95, 100, 115}, dark{30, 32, 40};
        Rgb acc = pal(0.02f), acc2 = pal(0.55f);
        hull(ship_, {{3.0f, 0.03f, 0.03f, 0.f, 0.03f}, {1.6f, 0.3f, -0.22f, 0.3f, 0.03f}, {0.2f, 0.42f, -0.3f, 0.45f, 0.05f},
                     {-1.6f, 0.38f, -0.28f, 0.5f, 0.05f}, {-2.0f, 0.28f, -0.2f, 0.36f, 0.05f}},
             white, grey, dark);
        for (int s : {-1, 1}) {
            float fs = float(s);
            quad(ship_, {0.6f, -0.02f, 0.42f * fs}, {-1.6f, -0.02f, 0.48f * fs}, {-2.1f, -0.1f, 2.0f * fs}, {-1.4f, -0.1f, 2.0f * fs}, acc, 0.4f);
            quad(ship_, {-1.4f, -0.1f, 2.0f * fs}, {-2.1f, -0.1f, 2.0f * fs}, {-2.2f, -0.1f, 2.12f * fs}, {-0.6f, -0.1f, 2.12f * fs}, white, 0.4f);
        }
        quad(ship_, {-0.9f, 0.36f, 0}, {-2.0f, 0.3f, 0}, {-2.35f, 1.05f, 0}, {-1.9f, 1.05f, 0}, acc2, 0.3f);
        Rgb glass{70, 200, 255};
        V3 c0{1.5f, 0.27f, 0}, c1{0.5f, 0.62f, 0}, c3{-0.4f, 0.43f, 0}, c4{0.5f, 0.36f, 0.3f}, c5{0.5f, 0.36f, -0.3f};
        tri(ship_, c0, c1, c4, glass, 1.f); tri(ship_, c0, c1, c5, glass, 1.f);
        tri(ship_, c1, c3, c4, glass * 0.8f, 1.f); tri(ship_, c1, c3, c5, glass * 0.8f, 1.f);
        // enemy fighter: nose to the left, forward-swept wings
        fighter_ = {};
        Rgb ered = pal(0.95f) * 0.6f + Rgb{120, 30, 40} * 0.4f, egrey{70, 60, 70};
        hull(fighter_, {{-2.4f, 0.f, 0.f, 0.f, 0.f}, {-0.8f, 0.32f, -0.28f, 0.42f, 0.f}, {1.0f, 0.36f, -0.3f, 0.5f, 0.f},
                        {1.6f, 0.2f, -0.18f, 0.3f, 0.f}},
             egrey, egrey * 0.6f, Rgb{20, 20, 20});
        for (int s : {-1, 1}) {
            float fs = float(s);
            quad(fighter_, {0.9f, 0.f, 0.45f * fs}, {-0.3f, 0.f, 0.42f * fs}, {-1.3f, 0.1f, 1.9f * fs}, {-0.6f, 0.1f, 1.9f * fs}, ered, 0.4f);
        }
        tri(fighter_, {-0.5f, 0.3f, 0}, {0.6f, 0.62f, 0}, {0.9f, 0.34f, 0}, Rgb{255, 120, 60}, 1.f);
    }
    // draws a mesh at (cx, cy); roll around the flight axis, the camera looks a little from above/front
    void drawMesh(Canvas& c, const Mesh& m, float cx, float cy, float scale, float roll, float yaw, float pitch, float bright) const {
        const float cr = std::cos(roll), sr = std::sin(roll), cyw = std::cos(yaw), syw = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        std::vector<V3> p(m.v.size());
        for (size_t i = 0; i < m.v.size(); ++i) {
            V3 q = m.v[i];
            float y1 = q.y * cr - q.z * sr, z1 = q.y * sr + q.z * cr;
            float x2 = q.x * cyw + z1 * syw, z2 = -q.x * syw + z1 * cyw;
            float y3 = y1 * cp - z2 * sp, z3 = y1 * sp + z2 * cp;
            p[i] = {x2, y3, z3};
        }
        struct F { float z; size_t i; };
        std::vector<F> order;
        for (size_t i = 0; i < m.f.size(); ++i) {
            float z = 0;
            for (int k = 0; k < m.f[i].n; ++k) z += p[size_t(m.f[i].i[k])].z;
            order.push_back({z / m.f[i].n, i});
        }
        std::sort(order.begin(), order.end(), [](const F& a, const F& b) { return a.z < b.z; });
        const V3 L = V3{-0.35f, 0.75f, 0.55f}.norm();
        for (const auto& o : order) {
            const Face& f = m.f[o.i];
            const V3 &a = p[size_t(f.i[0])], &b = p[size_t(f.i[1])], &d = p[size_t(f.i[2])];
            V3 n = (b - a).cross(d - a);
            if (n.len() < 1e-6f) continue;
            n = n.norm();
            if (n.z < 0) n = n * -1.f;  // two-sided
            float lam = std::fabs(n.dot(L));
            V3 hv = (L + V3{0, 0, 1}).norm();
            float spec = std::pow(std::max(0.f, n.dot(hv)), 18.f) * f.gloss;
            Rgb col = f.col * ((0.28f + 0.85f * lam) * bright) + Rgb{255, 255, 255} * (0.7f * spec * bright);
            float xy[8];
            for (int k = 0; k < f.n; ++k) {
                xy[k * 2] = cx + p[size_t(f.i[k])].x * scale;
                xy[k * 2 + 1] = cy - p[size_t(f.i[k])].y * scale;
            }
            c.fill_poly(xy, f.n, col, 1.f);
        }
    }

    // ---------------------------------------------------------------- background
    float starWrap(float x, float y, float cell, float density) const {
        int ncx = std::max(1, int(BW_ / cell));
        float cw = float(BW_) / ncx;
        int cx = int(std::floor(x / cw)), cy = int(std::floor(y / cell));
        int wx = ((cx % ncx) + ncx) % ncx;
        float hsh = hash2(wx, cy);
        if (hsh > density) return 0.f;
        float px = (cx + 0.2f + 0.6f * hash2(wx + 7, cy)) * cw, py = (cy + 0.2f + 0.6f * hash2(wx, cy + 7)) * cell;
        float d2 = (x - px) * (x - px) + (y - py) * (y - py), r = cell * (0.05f + 0.1f * hash2(wx + 3, cy + 3));
        return std::exp(-d2 / (r * r)) * (0.4f + 0.6f * hsh / density);
    }
    void buildBackground() {
        BW_ = 2 * w_;
        bg_.resize(BW_, h_);
        const float k = 512.f / BW_;  // two noise periods across the width → tiles seamlessly
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* row = &bg_.px[size_t(y) * BW_];
                for (int x = 0; x < BW_; ++x) {
                    float fx = x * k, fy = y * k;
                    float cyb = h_ * (0.45f + 0.16f * std::sin(x * kTau / BW_) + 0.05f * std::sin(x * 2 * kTau / BW_ + 1.f));
                    float d = (y - cyb) / (h_ * 0.16f);
                    float band = std::exp(-d * d);
                    float glow = dust_.at(fx, fy) * 0.6f + dust_.at(fx * 3, fy * 3) * 0.4f;
                    float lanes = smoothstep(0.55f, 0.75f, dust_.at(fx * 2 + 40, fy * 2 + 90));
                    float b = band * glow * (1.f - 0.7f * lanes * band);
                    Rgb col = Rgb{3, 3, 9} + Rgb{60, 55, 85} * (b * 0.9f) + Rgb{130, 105, 90} * (std::pow(b, 3.f) * 0.8f);
                    float neb = dust_.at(fx * 2 + 130, fy * 2 + 20);
                    col = col + Rgb{70, 20, 60} * (smoothstep(0.55f, 0.9f, neb) * 0.35f);
                    float st = starWrap(float(x), float(y), 6.f * u_ + 3.f, 0.04f + 0.15f * band) +
                               0.6f * starWrap(x + 999.f, y + 333.f, 3.f * u_ + 2.f, 0.02f + 0.08f * band);
                    row[x] = pack(col + Rgb{215, 220, 255} * st);
                }
            }
        });
    }
    void newPlanet(Planet& p, bool first) {
        p.r = h_ * frand(0.08f, 0.3f);
        p.x = first ? frand(0.3f, 0.9f) * w_ : w_ + p.r * 1.6f + frand(0, 0.6f) * w_;
        p.y = frand(0.15f, 0.85f) * h_;
        p.hue = frand(0, 1);
        p.tilt = frand(0.15f, 0.35f);
        p.ring = frand() < 0.4f;
        p.par = 0.02f + 0.05f * (p.r / (h_ * 0.3f));
    }
    void drawPlanet(Canvas& c, const Planet& p, const Palette& pal, float sh) const {
        const float cx = p.x + sh, cy = p.y, r = p.r;
        auto ring = [&](bool back) {
            if (!p.ring) return;
            for (int k = 0; k < 5; ++k) {
                float rad = r * (1.45f + k * 0.14f);
                Rgb rc = pal(p.hue + 0.12f) * (k == 2 ? 0.12f : 0.3f);
                float px0 = 0, py0 = 0;
                for (int s = 0; s <= 64; ++s) {
                    float an = kTau * s / 64;
                    bool isBack = std::sin(an) < 0;
                    float x = cx + std::cos(an) * rad, y = cy + std::sin(an) * rad * p.tilt;
                    if (s && isBack == back) c.line(px0, py0, x, y, std::max(0.8f, r * 0.03f), rc);
                    px0 = x; py0 = y;
                }
            }
        };
        ring(true);
        const float box = r * 1.08f + 2.f;  // incl. the atmosphere (r2 < 1.15 → up to 1.072 r)
        int y0 = std::max(0, int(cy - box)), y1 = std::min(h_ - 1, int(cy + box) + 1);
        int x0 = std::max(0, int(cx - box)), x1 = std::min(w_ - 1, int(cx + box) + 1);
        if (x0 <= x1 && y0 <= y1) {
            const V3 L = V3{-0.75f, -0.35f, -0.55f}.norm();
            parallel_rows(y1 - y0 + 1, [&](int a0, int a1) {
                for (int y = y0 + a0; y < y0 + a1; ++y) {
                    Pixel* row = &c.px[size_t(y) * w_];
                    for (int x = x0; x <= x1; ++x) {
                        float nx = (x + 0.5f - cx) / r, ny = (y + 0.5f - cy) / r, r2 = nx * nx + ny * ny;
                        if (r2 >= 1.15f) continue;
                        Rgb o = unpack(row[x]);
                        if (r2 >= 1.f) {  // atmosphere
                            float at = 1.f - (r2 - 1.f) / 0.15f;
                            row[x] = pack(o + pal(p.hue + 0.05f) * (0.25f * at * at * std::max(0.f, -(nx * L.x + ny * L.y) + 0.3f)));
                            continue;
                        }
                        float nz = -std::sqrt(1.f - r2);
                        float lit = std::max(0.f, nx * L.x + ny * L.y + nz * L.z);
                        float lat = std::asin(std::clamp(ny, -1.f, 1.f)), lon = std::atan2(nx, -nz) + bgX_ * 0.0004f;
                        float tx = 0.5f + 0.5f * std::sin(lat * 10.f + tex_.at(lon * 30.f, lat * 50.f) * 4.f);
                        Rgb col = pal(p.hue + 0.15f * tx) * (0.03f + 0.9f * lit) * (0.7f + 0.4f * tx);
                        float e = 1.f - smoothstep(0.92f, 1.f, std::sqrt(r2));
                        row[x] = pack(o * (1 - e) + col * e);
                    }
                }
            });
        }
        ring(false);
    }

    // ---------------------------------------------------------------- objects
    void enemyPos(const Enemy& e, double t, float& x, float& y) const {
        float dtE = float(t - e.te);
        float xin = w_ * 1.08f - e.speed * dtE;
        if (xin > e.holdX) x = xin;
        else {
            float th = (e.holdX - w_ * 1.08f) / -e.speed;  // time when it reached the hold position
            float after = dtE - th;
            x = e.holdX + std::sin(after * 0.8f) * w_ * 0.03f;
            if (after > e.hold) x -= (after - e.hold) * (after - e.hold) * w_ * 0.25f;  // leaves to the left
        }
        y = e.by + e.amp * std::sin(e.freq * dtE);
    }
    Rock makeRock(int layer) const {
        Rock r{};
        r.layer = layer;
        r.r = (layer == 1 ? frand(0.012f, 0.03f) : layer == -1 ? frand(0.12f, 0.22f) : frand(0.035f, 0.075f)) * h_;
        r.rot = frand(0, kTau);
        r.vr = frand(-1.5f, 1.5f);
        r.shade = frand(0.6f, 1.f);
        for (int k = 0; k < 3; ++k) { r.amp[k] = frand(0.03f, 0.11f) / (k + 1); r.ph[k] = frand(0, kTau); }
        return r;
    }
    void drawRock(Canvas& c, const Rock& r, const Palette& pal, float sh, float bright) const {
        const float cx = r.x + sh, cy = r.y, R = r.r * 1.25f;
        int x0 = std::max(0, int(cx - R)), x1 = std::min(w_ - 1, int(cx + R));
        int y0 = std::max(0, int(cy - R)), y1 = std::min(h_ - 1, int(cy + R));
        if (x0 > x1 || y0 > y1) return;
        if (r.r < 2.f) { c.splat(cx, cy, 1.5f, Rgb{120, 110, 100} * bright); return; }
        const V3 L = V3{-0.6f, -0.5f, -0.62f}.norm();
        const Rgb base = Rgb{125, 112, 100} * r.shade * 0.75f + pal(0.08f) * 0.12f;
        const float cr = std::cos(r.rot), sr = std::sin(r.rot);
        for (int y = y0; y <= y1; ++y) {
            Pixel* row = &c.px[size_t(y) * w_];
            for (int x = x0; x <= x1; ++x) {
                float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
                float ang = std::atan2(dy, dx) - r.rot;
                float rr = r.r * (1.f + r.amp[0] * std::sin(2 * ang + r.ph[0]) + r.amp[1] * std::sin(3 * ang + r.ph[1]) +
                                  r.amp[2] * std::sin(5 * ang + r.ph[2]));
                float d = std::sqrt(dx * dx + dy * dy) / rr;
                if (d >= 1.f) continue;
                float nx = dx / rr, ny = dy / rr, nz = -std::sqrt(std::max(0.f, 1.f - d * d));
                // texture turns with the rock: bumps and craters
                float tx = (dx * cr + dy * sr) / r.r * 22.f + r.ph[0] * 30.f, ty = (-dx * sr + dy * cr) / r.r * 22.f + r.ph[1] * 30.f;
                float bump = tex_.at(tx, ty), cr2 = tex_.at(tx * 0.5f + 70, ty * 0.5f + 20);
                nx += (bump - 0.5f) * 0.6f; ny += (tex_.at(tx + 31, ty + 17) - 0.5f) * 0.6f;
                float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
                float lit = std::max(0.f, (nx * L.x + ny * L.y + nz * L.z) / nl);
                float crater = smoothstep(0.62f, 0.7f, cr2) * 0.45f;
                Rgb col = base * ((0.06f + 1.1f * lit) * (0.8f + 0.4f * bump) * (1.f - crater) * bright);
                float e = 1.f - smoothstep(0.9f, 1.f, d);
                Rgb o = unpack(row[x]);
                row[x] = pack(o * (1 - e) + col * e);
            }
        }
    }
    void explode(float x, float y, float size, const Rgb& col, int n) {
        for (int i = 0; i < n; ++i) {
            float an = frand(0, kTau), sp = frand(0.05f, 1.f) * size * 6.f;
            parts_.push_back({x, y, std::cos(an) * sp - speed_ * w_ * 0.08f, std::sin(an) * sp, 0, frand(0.4f, 1.1f), frand(0.6f, 1.6f) * u_,
                              frand() < 0.3f ? Rgb{255, 240, 200} : col});
        }
        shocks_.push_back({x, y, 0, 0.45f, size, col});
        flash_ = std::min(1.f, flash_ + size / h_ * 3.f);
    }
    void addScore(long s) { score_ += s; }

    void plan(const Analysis& a, double t) {
        const float period = planner_.period;
        const double want = std::clamp(3.2 * period, 1.0, 1.8);
        planner_.plan(a, t, want, [&](double T, float s, float, float, double) {
            // shoot an enemy that is on screen at T, else dodge (asteroid or enemy plasma)
            int best = -1;
            for (size_t i = 0; i < enemies_.size(); ++i) {
                const Enemy& e = enemies_[i];
                if (e.dead || e.dieT >= 0 || T < e.te + 0.3) continue;
                float ex, ey;
                enemyPos(e, T, ex, ey);
                if (ex < w_ * 0.95f && ex > shipX_ + w_ * 0.18f) { best = int(i); break; }
            }
            bool shoot = best >= 0 && (frand() < 0.6f || s > 0.7f);
            if (shoot) {
                enemies_[size_t(best)].dieT = T;
                float ex, ey;
                enemyPos(enemies_[size_t(best)], T, ex, ey);
                double travel = std::max(0.08, double(ex - shipX_) / (1.8 * w_));
                pending_.push_back({0, T - travel, T, enemies_[size_t(best)].id, 0});
                return;
            }
            // dodge: the obstacle passes through the spot where the ship is planned to be at T
            float aim = planY_;
            float gap = h_ * frand(0.15f, 0.24f) * (0.8f + 0.5f * s);
            float ny = aim + (aim > h_ * 0.5f ? -gap : gap) * (frand() < 0.15f ? -1.f : 1.f);
            if (ny < h_ * 0.18f || ny > h_ * 0.82f) ny = aim + (aim > h_ * 0.5f ? -gap : gap);
            ny = std::clamp(ny, h_ * 0.16f, h_ * 0.84f);
            dodges_.push_back({T, ny});
            planY_ = ny;
            int shooterIdx = -1;
            for (size_t i = 0; i < enemies_.size(); ++i) {
                const Enemy& e = enemies_[i];
                if (e.dead || (e.dieT >= 0 && e.dieT < T)) continue;
                float ex, ey;
                enemyPos(e, T - 0.6, ex, ey);
                if (ex < w_ * 0.95f && ex > w_ * 0.5f) { shooterIdx = int(i); break; }
            }
            if (shooterIdx >= 0 && frand() < 0.45f) {
                float ex, ey;
                enemyPos(enemies_[size_t(shooterIdx)], T - 0.6, ex, ey);
                pending_.push_back({1, T - 0.6, T, enemies_[size_t(shooterIdx)].id, aim});
            } else {
                Rock r = makeRock(0);
                r.r *= 0.9f + 0.5f * s;
                double flight = want * frand(0.9f, 1.05f);
                r.vx = -(w_ + r.r * 1.3f - shipX_) / float(flight);
                r.vy = frand(-0.08f, 0.08f) * h_;
                r.x = shipX_ + r.vx * float(t - T);
                r.y = aim + r.vy * float(t - T);
                r.aimed = true;
                rocks_.push_back(r);
            }
        });
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        tex_ = NoiseTex::make(256, 4, 911);
        dust_ = NoiseTex::make(256, 6, 912);
        buildBackground();
        for (int l = 0; l < 3; ++l) {
            stars_[l].clear();
            int n = l == 0 ? 260 : l == 1 ? 120 : 45;
            for (int i = 0; i < n; ++i) stars_[l].push_back({frand(0, float(w)), frand(0, float(h)), frand(0.3f, 1.f)});
        }
        planets_.assign(2, Planet{});
        newPlanet(planets_[0], true);
        newPlanet(planets_[1], false);
        rocks_.clear(); enemies_.clear(); shots_.clear(); pending_.clear(); parts_.clear(); shocks_.clear(); dodges_.clear();
        shipX_ = w * 0.2f;
        shipY_ = shipTarget_ = planY_ = h * 0.5f;
        shipV_ = 0;
        score_ = shown_ = 0;
        digits_ = render_text("0 1 2 3 4 5 6 7 8 9", std::max(12, int(h * 0.04f)));
        dglyph_ = split_glyphs(digits_);
        if (dglyph_.size() != 10) dglyph_.clear();
        label_ = render_text(i18n::tr("vizfx.games.score"), std::max(10, int(h * 0.025f)));
        mesh_pal_ = -1;
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        // meshes take their accent colours from the palette (rebuilt when it changes noticeably)
        Rgb pc = pal(0.02f);
        float key = pc.r * 3 + pc.g * 7 + pc.b * 11;
        if (std::fabs(key - mesh_pal_) > 60) { buildMeshes(pal); mesh_pal_ = key; }
        if (v.primary && dt > 0) {
            bool drop = false, brk = false;
            for (int i = 0; i < a.drops_n; ++i) {
                drop |= a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - dt < a.drop_impact[i];
                brk |= t >= a.drop_break[i] && (a.drop_impact[i] < 0 || t < a.drop_impact[i]);
            }
            // --- speed: tempo + bass, hyperspace after a drop, slow in the break before it
            float bpmK = std::clamp(planner_.bpm() / 120.f, 0.6f, 1.6f);
            float target = (0.7f + 0.5f * a.bass) * bpmK * (brk ? 0.35f : 1.f);
            speed_ += (target - speed_) * std::min(1.f, fdt * 2.f);
            hyper_ = std::max(hyper_ * std::pow(0.15f, fdt), drop ? 1.f : 0.f);
            const float sp = speed_ * (1.f + 5.f * hyper_);
            charge_ = brk ? std::min(1.f, charge_ + fdt * 0.6f) : charge_ * std::pow(0.01f, fdt);
            bgX_ += fdt * sp * w_ * 0.01f;
            for (int l = 0; l < 3; ++l) {
                float vs = sp * w_ * (l == 0 ? 0.04f : l == 1 ? 0.14f : 0.45f);
                for (auto& s : stars_[l]) {
                    s.x -= vs * fdt;
                    if (s.x < -50) { s.x += w_ + 100; s.y = frand(0, float(h_)); }
                }
            }
            for (auto& p : planets_) {
                p.x -= fdt * sp * w_ * p.par;
                if (p.x < -p.r * 1.8f) newPlanet(p, false);
            }

            // --- planning on coming beats, waves of enemies
            plan(a, t);
            int alive = 0;
            for (const auto& e : enemies_) alive += !e.dead;
            if (t >= nextWave_ && alive < 3) {
                int n = 3 + int(frand(0, 2.99f)), form = int(frand(0, 2.99f));
                float by = frand(0.25f, 0.75f) * h_;
                for (int i = 0; i < n; ++i) {
                    Enemy e{};
                    e.kind = frand() < 0.3f ? 1 : 0;
                    e.te = t + i * 0.28;
                    e.speed = w_ * frand(0.45f, 0.6f);
                    e.holdX = w_ * (0.62f + 0.07f * i + frand(0, 0.05f));
                    e.hold = frand(4.f, 8.f);
                    e.by = form == 0 ? by : form == 1 ? by + (i - n * 0.5f) * h_ * 0.09f : frand(0.2f, 0.8f) * h_;
                    e.by = std::clamp(e.by, h_ * 0.12f, h_ * 0.88f);
                    e.amp = h_ * frand(0.03f, 0.1f);
                    e.freq = frand(1.f, 2.2f);
                    e.hue = frand(0, 1);
                    e.id = nextId_++;
                    enemies_.push_back(e);
                }
                nextWave_ = t + frand(4.f, 9.f);
            }
            // pending shots fire
            for (auto& pd : pending_) {
                if (t < pd.tf) continue;
                if (const Enemy* e = enemy(pd.target)) {
                    float ex, ey;
                    enemyPos(*e, pd.T, ex, ey);
                    if (pd.kind == 0)
                        shots_.push_back({shipX_ + shipS() * 3.f, shipY_, ex, ey, t, pd.T, pal(0.5f) * 0.5f + Rgb{120, 255, 160} * 0.5f, true, false, pd.target});
                    else if (!e->dead) {
                        float sx, sy;
                        enemyPos(*e, t, sx, sy);
                        shots_.push_back({sx - w_ * 0.03f, sy, shipX_, pd.aimY, t, pd.T, Rgb{255, 90, 60}, false, true, -1});
                    }
                } else if (pd.kind == 1) {  // the shooter is gone: a rock takes its place
                    Rock r = makeRock(0);
                    r.vx = -w_ * 0.9f;
                    r.vy = 0;
                    r.x = shipX_ + r.vx * float(t - pd.T);
                    r.y = pd.aimY;
                    r.aimed = true;
                    rocks_.push_back(r);
                }
                pd.kind = -1;
            }
            pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [](const Pending& p) { return p.kind < 0; }), pending_.end());
            // ambient shots on hi-hats, at whatever is in front
            if (a.treble > 0.55f && t - lastAmbientShot_ > 0.18) {
                shots_.push_back({shipX_ + shipS() * 3.f, shipY_, shipX_ + w_ * 1.3f, shipY_, t, t + 0.75, pal(0.5f) * 0.4f + Rgb{200, 255, 120} * 0.6f, true, true, -1});
                lastAmbientShot_ = t;
            }
            // enemies die exactly on their beat
            for (size_t i = 0; i < enemies_.size(); ++i) {
                Enemy& e = enemies_[i];
                if (e.dead) continue;
                float ex, ey;
                enemyPos(e, t, ex, ey);
                if ((e.dieT >= 0 && t >= e.dieT) || drop) {
                    if (ex < w_ * 1.02f) { explode(ex, ey, h_ * 0.06f, pal(e.hue) * 0.6f + Rgb{255, 160, 60} * 0.4f, 70); addScore(100); }
                    e.dead = true;
                } else if (ex < -w_ * 0.1f) e.dead = true;
            }
            enemies_.erase(std::remove_if(enemies_.begin(), enemies_.end(), [&](const Enemy& e) { return e.dead; }), enemies_.end());
            // --- ship: dodges right on the beat
            for (auto& d : dodges_)
                if (t >= d.first - 0.07) { shipTarget_ = d.second; addScore(10); d.first = -1; shield_ = 1; }
            dodges_.erase(std::remove_if(dodges_.begin(), dodges_.end(), [](const std::pair<double, float>& d) { return d.first < 0; }), dodges_.end());
            if (dodges_.empty() && pending_.empty() && t - lastDodge_ > 1.0) {  // idle: drift gently
                shipTarget_ += (h_ * (0.5f + 0.18f * std::sin(ft * 0.7f)) - shipTarget_) * std::min(1.f, fdt * 0.5f);
                planY_ = shipTarget_;
            } else if (!dodges_.empty()) lastDodge_ = t;
            float k = 260.f, dmp = 2.f * std::sqrt(k);
            shipV_ += (k * (shipTarget_ - shipY_) - dmp * shipV_) * fdt;
            shipY_ += shipV_ * fdt;
            roll_ += (std::clamp(shipV_ / h_ * 0.9f, -1.f, 1.f) - roll_) * std::min(1.f, fdt * 10.f);
            shield_ *= std::pow(0.05f, fdt);
            // --- rocks
            if (t >= nextRock_) {  // ambient rocks away from the ship's lane
                Rock r = makeRock(0);
                r.x = w_ + r.r * 1.3f;
                do r.y = frand(0.05f, 0.95f) * h_; while (std::fabs(r.y - planY_) < h_ * 0.2f);
                r.vx = -w_ * frand(0.25f, 0.5f) * speed_;
                r.vy = frand(-0.04f, 0.04f) * h_;
                rocks_.push_back(r);
                nextRock_ = t + frand(0.6f, 1.8f) / std::max(0.5f, speed_);
            }
            if (t >= nextBgRock_) {
                Rock r = makeRock(frand() < 0.12f ? -1 : 1);
                r.x = w_ + r.r * 1.3f;
                r.y = frand(0.f, 1.f) * h_;
                r.vx = -w_ * (r.layer == 1 ? frand(0.06f, 0.12f) : frand(0.9f, 1.3f)) * speed_;
                r.vy = frand(-0.02f, 0.02f) * h_;
                rocks_.push_back(r);
                nextBgRock_ = t + frand(0.3f, 1.2f);
            }
            for (auto& r : rocks_) {
                float mul = r.layer == 0 && !r.aimed ? 1.f + 3.f * hyper_ : 1.f;
                r.x += r.vx * fdt * mul; r.y += r.vy * fdt; r.rot += r.vr * fdt;
                if (drop && r.layer == 0 && r.x < w_) { explode(r.x, r.y, r.r * 1.5f, Rgb{255, 170, 90}, 40); r.dead = true; addScore(25); }
            }
            // --- shots fly; player shots that cross an ambient rock blow it up
            for (auto& s : shots_) {
                if (!s.player || !s.through) continue;
                float q = float((t - s.t0) / (s.t1 - s.t0));
                float x = s.x0 + (s.x1 - s.x0) * q, y = s.y0 + (s.y1 - s.y0) * q;
                for (auto& r : rocks_)
                    if (!r.dead && r.layer == 0 && !r.aimed && std::fabs(x - r.x) < r.r && std::fabs(y - r.y) < r.r) {
                        r.dead = true;
                        explode(r.x, r.y, r.r * 1.3f, Rgb{255, 190, 120}, 35);
                        addScore(25);
                        s.t1 = -1;  // spent
                    }
            }
            shots_.erase(std::remove_if(shots_.begin(), shots_.end(), [&](const Shot& s) { return s.t1 < 0 || t > s.t1 + (s.through ? 0.8 : 0.0); }), shots_.end());
            rocks_.erase(std::remove_if(rocks_.begin(), rocks_.end(), [&](const Rock& r) { return r.dead || r.x < -r.r * 2 - w_ * 0.05f; }), rocks_.end());
            if (drop) { beam_ = 1.f; flash_ = 1.f; }
            beam_ *= std::pow(0.08f, fdt);
            for (auto& p : parts_) { p.life += fdt; p.x += p.vx * fdt; p.y += p.vy * fdt; p.vx *= std::pow(0.4f, fdt); p.vy *= std::pow(0.4f, fdt); }
            parts_.erase(std::remove_if(parts_.begin(), parts_.end(), [](const Particle& p) { return p.life >= p.max; }), parts_.end());
            for (auto& s : shocks_) s.life += fdt;
            shocks_.erase(std::remove_if(shocks_.begin(), shocks_.end(), [](const Shock& s) { return s.life >= s.max; }), shocks_.end());
            flash_ *= std::pow(0.03f, fdt);
            if (shown_ < score_) shown_ = std::min(score_, shown_ + std::max(1L, (score_ - shown_) / 6));
        }

        // ======================= drawing, far to near
        const float sp = speed_ * (1.f + 5.f * hyper_);
        {
            int off = int(std::fmod(bgX_ - v.shift(1.f), float(BW_)));
            if (off < 0) off += BW_;
            parallel_rows(h_, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    const Pixel* src = &bg_.px[size_t(y) * BW_];
                    Pixel* dst = &c.px[size_t(y) * w_];
                    int first = std::min(w_, BW_ - off);
                    std::copy_n(src + off, first, dst);
                    if (first < w_) std::copy_n(src, w_ - first, dst + first);
                }
            });
        }
        for (const auto& p : planets_) drawPlanet(c, p, pal, v.shift(0.85f));
        for (int l = 0; l < 3; ++l) {
            float sh = v.shift(l == 0 ? 0.9f : l == 1 ? 0.6f : 0.3f);
            float streak = sp * (l == 0 ? 2.f : l == 1 ? 7.f : 22.f) * u_ * (0.3f + 3.f * hyper_);
            for (const auto& s : stars_[l]) {
                Rgb col = Rgb{200, 210, 255} * (s.b * (l == 0 ? 0.5f : l == 1 ? 0.8f : 1.1f));
                if (streak > 2.f) c.line(s.x + sh, s.y, s.x + sh + streak, s.y, (l + 1) * 0.5f * u_ + 0.4f, col * 0.8f);
                else c.splat(s.x + sh, s.y, (0.7f + 0.5f * l) * u_ + 0.5f, col);
            }
        }
        for (const auto& r : rocks_) if (r.layer == 1) drawRock(c, r, pal, v.shift(0.5f), 0.65f);
        // enemies
        for (const auto& e : enemies_) {
            float ex, ey;
            enemyPos(e, t, ex, ey);
            if (ex > w_ * 1.1f || t < e.te) continue;
            if (e.kind == 0) {
                c.splat(ex + h_ * 0.045f, ey, h_ * 0.025f, Rgb{255, 120, 60} * (0.6f + 0.4f * a.bass));
                drawMesh(c, fighter_, ex, ey, h_ * 0.028f, std::sin(ft * 2.f + e.by) * 0.4f, -0.35f, 0.42f, 1.f);
            } else {  // saucer: shaded disc, glass dome, running lights
                float R = h_ * 0.06f;
                for (int y = int(ey - R); y <= int(ey + R); ++y) {
                    if (y < 0 || y >= h_) continue;
                    for (int x = int(ex - R); x <= int(ex + R); ++x) {
                        if (x < 0 || x >= w_) continue;
                        float nx = (x - ex) / R, ny = (y - ey) / (R * 0.32f);
                        float d2 = nx * nx + ny * ny;
                        Rgb o = unpack(c.px[size_t(y) * w_ + x]);
                        if (d2 < 1.f) {
                            float lit = 0.35f + 0.65f * (1.f - std::fabs(ny + 0.4f));
                            c.px[size_t(y) * w_ + x] = pack(pal(e.hue) * 0.25f * lit + Rgb{120, 125, 140} * (0.75f * lit));
                        } else {
                            float dx = nx, dy = (y - (ey - R * 0.3f)) / (R * 0.42f);
                            if (dx * dx * 2.2f + dy * dy < 1.f && y < ey - R * 0.1f)
                                c.px[size_t(y) * w_ + x] = pack(o * 0.3f + Rgb{90, 220, 255} * (0.5f + 0.4f * (1 + dy)));
                        }
                    }
                }
                for (int k = 0; k < 6; ++k) {
                    float an = ft * 4.f + k * kTau / 6;
                    if (std::sin(an) < 0) continue;
                    c.splat(ex + std::cos(an) * R * 0.85f, ey + R * 0.08f, 2.5f * u_ + 1, pal(e.hue + k / 6.f) * 1.2f);
                }
            }
        }
        for (const auto& r : rocks_) if (r.layer == 0) drawRock(c, r, pal, 0, 1.f);
        // shots
        for (const auto& s : shots_) {
            float q = float((t - s.t0) / std::max(1e-3, s.t1 - s.t0));
            if (q < 0) continue;
            float x = s.x0 + (s.x1 - s.x0) * q, y = s.y0 + (s.y1 - s.y0) * q;
            float dx = s.x1 - s.x0, dy = s.y1 - s.y0, l = std::sqrt(dx * dx + dy * dy) + 1e-3f;
            float len = s.player ? w_ * 0.06f : w_ * 0.012f;
            if (!s.through && q > 1) continue;
            if (s.player) {
                c.line(x - dx / l * len, y - dy / l * len, x, y, 2.5f * u_ + 1, s.col * 0.5f);
                c.line(x - dx / l * len * 0.8f, y - dy / l * len * 0.8f, x, y, 1.f * u_ + 0.6f, Rgb{240, 255, 240});
            } else {
                c.splat(x, y, 9.f * u_ + 2, s.col * 0.7f);
                c.splat(x, y, 3.5f * u_ + 1, Rgb{255, 240, 200});
            }
        }
        // player ship: engine flame, shield shimmer after a dodge, charging glow before a drop
        {
            float flame = 0.6f + 0.6f * a.bass + 0.3f * std::sin(ft * 40.f) + 2.f * hyper_;
            const float S = shipS();
            float ex = shipX_ - S * 1.9f, ey = shipY_ - roll_ * S * 0.05f;
            c.splat(ex - flame * S * 0.8f, ey, S * (0.8f + 0.8f * flame), pal(0.55f) * 0.5f + Rgb{80, 150, 255} * 0.4f);
            c.line(ex, ey, ex - flame * S * 3.f, ey, S * 0.3f, Rgb{150, 200, 255} * 0.8f);
            c.splat(ex, ey, S * 0.5f, Rgb{255, 255, 255});
            drawMesh(c, ship_, shipX_, shipY_, S, roll_ * 0.9f + 0.05f * std::sin(ft * 1.3f), 0.32f, 0.42f, 1.f + 0.4f * shield_);
            if (shield_ > 0.05f) c.circle(shipX_ + S * 0.4f, shipY_, S * 3.f, 1.5f * u_ + 0.5f, pal(0.5f) * (0.5f * shield_));
            if (charge_ > 0.02f) {
                c.splat(shipX_ + S * 3.2f, shipY_, S * 2.f * charge_, pal(0.45f) * (0.6f * charge_) + Rgb{255, 255, 255} * (0.3f * charge_));
                for (int k = 0; k < 5; ++k) {  // particles sucked in
                    float an = ft * 3.f + k * 1.3f, rr = h_ * 0.12f * fract(ft * 0.8f + k * 0.21f);
                    c.splat(shipX_ + S * 3.2f + std::cos(an) * rr, shipY_ + std::sin(an) * rr, 2.f * u_ + 0.5f, pal(0.45f) * charge_);
                }
            }
            if (beam_ > 0.02f) {  // the big beam at the drop
                float y = shipY_, x0 = shipX_ + S * 3.2f;
                c.line(x0, y, float(w_) + 20, y, h_ * 0.05f * beam_, pal(0.45f) * (0.4f * beam_));
                c.line(x0, y, float(w_) + 20, y, h_ * 0.015f * beam_, Rgb{255, 255, 255} * beam_);
            }
        }
        // explosions
        for (const auto& s : shocks_) {
            float q = s.life / s.max;
            c.circle(s.x, s.y, s.size * (0.4f + 2.2f * std::sqrt(q)), std::max(1.f, s.size * 0.06f * (1 - q)), s.col * (0.9f * (1 - q)));
            if (q < 0.35f) {
                c.splat(s.x, s.y, s.size * (0.8f + q * 2.f), Rgb{255, 230, 170} * (1.2f * (1 - q / 0.35f)));
                c.splat(s.x, s.y, s.size * 2.f, s.col * (0.4f * (1 - q / 0.35f)));
            }
        }
        for (const auto& p : parts_) {
            float k = 1.f - p.life / p.max;
            c.line(p.x - p.vx * 0.02f, p.y - p.vy * 0.02f, p.x, p.y, p.size, p.col * (1.1f * k));
        }
        for (const auto& r : rocks_) if (r.layer == -1) drawRock(c, r, pal, v.shift(-0.5f), 0.5f);
        if (flash_ > 0.02f) {
            const float f = flash_ * 40.f;
            parallel_rows(h_, [&](int y0, int y1) {
                for (size_t i = size_t(y0) * w_, e = size_t(y1) * w_; i < e; ++i) {
                    Rgb o = unpack(c.px[i]);
                    c.px[i] = pack(o.r + f, o.g + f * 0.9f, o.b + f * 0.8f);
                }
            });
        }
        // score, arcade style
        if (!dglyph_.empty()) {
            float x = w_ * 0.03f + v.shift(-0.2f), y = h_ * 0.05f;
            if (label_.w) blitMask(c, label_, 0, label_.w, x, y, Rgb{150, 200, 255} * 0.9f);
            x += label_.w + h_ * 0.02f;
            char buf[16];
            std::snprintf(buf, sizeof buf, "%07ld", shown_);
            int adv = 0;
            for (auto& g : dglyph_) adv = std::max(adv, g.second - g.first);
            for (const char* p = buf; *p; ++p) {
                auto g = dglyph_[size_t(*p - '0')];
                blitMask(c, digits_, g.first, g.second, x + (adv - (g.second - g.first)) * 0.5f, y - (digits_.h - label_.h) * 0.5f, Rgb{255, 255, 255});
                x += adv + h_ * 0.004f;
            }
        }
    }

private:
    float mesh_pal_ = -1;
    float shipS() const { return h_ * 0.032f; }
    void blitMask(Canvas& c, const GrayImage& img, int sx0, int sx1, float x, float y, const Rgb& col) const {
        int X = int(x), Y = int(y);
        for (int yy = 0; yy < img.h; ++yy) {
            int ty = Y + yy;
            if (ty < 0 || ty >= h_) continue;
            for (int xx = sx0; xx < sx1; ++xx) {
                int tx = X + xx - sx0;
                if (tx < 0 || tx >= w_) continue;
                float a = img.a[size_t(yy) * img.w + xx] / 255.f;
                if (a <= 0) continue;
                Rgb o = unpack(c.px[size_t(ty) * w_ + tx]);
                c.px[size_t(ty) * w_ + tx] = pack(o * (1 - a) + col * a);
            }
        }
    }
};

}  // namespace

std::unique_ptr<Effect> make_orbs() { return std::make_unique<Orbs>(); }
std::unique_ptr<Effect> make_shooter() { return std::make_unique<Shooter>(); }

}  // namespace visualtv::viz::fx
