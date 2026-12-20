// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Solar system: sun, planets with moons and rings, asteroid belt, comets, and a Milky Way
// background with galaxies, distant black holes and an "intergalactic thunderstorm".
#include "viz/fxutil.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace visualtv::viz::fx {

namespace {

class SolarSystem : public Effect {
    struct V3 { float x, y, z; };
    struct Moon { float r, speed, ang, size, incl; float hue; };
    struct Planet {
        float r, speed, ang, size, hue;
        bool gas, ring;
        float tilt, spin;
        std::vector<Moon> moons;
    };
    struct Rock { float r, ang, y, size; };
    struct Comet { V3 p, v; float life; };
    struct Bolt { std::vector<float> pts; float life, max; };
    struct Body { float depth; int kind, idx, sub; float sx, sy, rad; V3 world; };
    struct Prominence { float ang, life, max, height; };

    int w_ = 0, h_ = 0, margin_ = 0;
    float u_ = 1;
    Canvas bg_;  // pre-rendered Milky Way, stars, galaxies, black holes (wider than the screen for 3D shifts)
    NoiseTex tex_, dust_;
    std::vector<Planet> planets_;
    std::vector<Rock> belt_;
    std::vector<Comet> comets_;
    std::vector<Bolt> bolts_;
    float az_ = 0, sunPulse_ = 0, flare_ = 0, stormGlow_ = 0, stormX_ = 0, stormY_ = 0;
    double nextComet_ = 12;
    std::vector<Prominence> proms_;
    // camera: drifts through the system (look-at point, height, distance), so the sun isn't always centred
    float camT_ = 0, elev_ = 0.52f, D_ = 11.f;
    V3 target_{0, 0, 0};
    float S_ = 1;  // world → screen scale

    void project(const V3& pw, float& sx, float& sy, float& depth, float& k, const View& v) const {
        V3 p{pw.x - target_.x, pw.y - target_.y, pw.z - target_.z};
        float ca = std::cos(az_), sa = std::sin(az_);
        float x1 = p.x * ca - p.z * sa, z1 = p.x * sa + p.z * ca;
        float ce = std::cos(elev_), se = std::sin(elev_);
        float ys = z1 * se - p.y * ce;       // screen y (down)
        depth = z1 * ce + p.y * se;          // into the screen
        k = D_ / (D_ + depth);
        sx = w_ * 0.5f + x1 * S_ * k + v.shift(std::clamp(depth / 7.f, -0.9f, 0.9f));
        sy = h_ * 0.52f + ys * S_ * k;
    }
    // direction (camera space: x right, y down, z into screen) of a world vector
    V3 toCam(const V3& d) const {
        float ca = std::cos(az_), sa = std::sin(az_);
        float x1 = d.x * ca - d.z * sa, z1 = d.x * sa + d.z * ca;
        float ce = std::cos(elev_), se = std::sin(elev_);
        return {x1, z1 * se - d.y * ce, z1 * ce + d.y * se};
    }
    // shaded sphere, lit from the sun (camera-space light direction L)
    void sphere(Canvas& c, float sx, float sy, float r, const V3& L, const Palette& pal, float hue, bool gas, float spin,
                float glow) {
        if (r < 0.6f) { c.splat(sx, sy, 1.2f, pal(hue) * 1.2f); return; }
        int x0 = std::max(0, int(sx - r) - 1), x1 = std::min(w_ - 1, int(sx + r) + 1);
        int y0 = std::max(0, int(sy - r) - 1), y1 = std::min(h_ - 1, int(sy + r) + 1);
        float ll = std::sqrt(L.x * L.x + L.y * L.y + L.z * L.z) + 1e-6f;
        float lx = L.x / ll, ly = L.y / ll, lz = L.z / ll;
        for (int y = y0; y <= y1; ++y) {
            Pixel* row = &c.px[size_t(y) * w_];
            for (int x = x0; x <= x1; ++x) {
                float nx = (x + 0.5f - sx) / r, ny = (y + 0.5f - sy) / r, r2 = nx * nx + ny * ny;
                if (r2 >= 1.f) continue;
                float nz = -std::sqrt(1.f - r2);  // towards the camera
                float lit = std::max(0.f, nx * lx + ny * ly + nz * lz);
                float lat = std::asin(std::clamp(ny, -1.f, 1.f)), lon = std::atan2(nx, -nz) + spin;
                float tx = gas ? 0.5f + 0.5f * std::sin(lat * 14.f + tex_.at(lon * 30.f, lat * 60.f) * 5.f)
                               : tex_.at(lon * 45.f + hue * 100.f, lat * 45.f);
                Rgb col = pal(hue + 0.18f * tx) * (0.06f + 1.15f * lit) * (0.75f + 0.5f * tx);
                float edge = 1.f - smoothstep(0.88f, 1.f, std::sqrt(r2));  // soft antialiased rim
                Rgb o = unpack(row[x]);
                col = o * (1 - edge) + col * edge;
                row[x] = pack(col);
            }
        }
        if (glow > 0.01f) c.splat(sx, sy, r * 1.9f, pal(hue + 0.05f) * (glow * 0.25f));
    }
    void zigzag(std::vector<float>& pts, float x0, float y0, float x1, float y1, float jit, int depth) {
        if (!depth) { pts.push_back(x1); pts.push_back(y1); return; }
        float mx = (x0 + x1) * 0.5f + frand(-jit, jit), my = (y0 + y1) * 0.5f + frand(-jit, jit);
        zigzag(pts, x0, y0, mx, my, jit * 0.55f, depth - 1);
        zigzag(pts, mx, my, x1, y1, jit * 0.55f, depth - 1);
    }
    // point on the Milky Way band (t along it, 0..1) in background coordinates
    void bandPoint(float t, float& x, float& y) const {
        x = -0.05f * w_ + t * 1.1f * w_;
        y = h_ * 0.22f + (x / w_) * h_ * 0.5f;
    }

    void buildBackground() {
        const int W = w_ + 2 * margin_;
        bg_.resize(W, h_);
        const float ang = std::atan2(h_ * 0.5f, float(w_));  // direction of the band
        const float bx = std::cos(ang), by = std::sin(ang);
        float ox, oy;
        bandPoint(0.f, ox, oy);
        ox += margin_;
        const float ns = 256.f / (h_ * 0.8f);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* row = &bg_.px[size_t(y) * W];
                for (int x = 0; x < W; ++x) {
                    float dx = x - ox, dy = y - oy;
                    float d = -dx * by + dy * bx;                         // distance from the band's centre line
                    float band = std::exp(-(d * d) / (h_ * h_ * 0.022f));
                    float glow = dust_.at(x * ns, y * ns) * 0.6f + dust_.at(x * ns * 2.7f + 80.f, y * ns * 2.7f) * 0.4f;
                    float lanes = smoothstep(0.55f, 0.75f, dust_.at(x * ns * 1.6f + 30.f, y * ns * 1.6f + 60.f));
                    float b = band * glow * (1.f - 0.75f * lanes * band);
                    Rgb col = Rgb{2, 2, 6} + Rgb{70, 62, 80} * (b * 0.9f) + Rgb{120, 100, 80} * (std::pow(b, 3.f) * 0.8f);
                    float stars = star_field(float(x), float(y), 7.f * u_ + 3.f, 0.05f + 0.18f * band) +
                                  0.6f * star_field(x + 999.f, y + 333.f, 3.f * u_ + 2.f, 0.02f + 0.1f * band);
                    col = col + Rgb{220, 225, 255} * stars;
                    row[x] = pack(col);
                }
            }
        });
        // distant spiral galaxies
        for (int g = 0; g < 6; ++g) {
            float gx = frand(0.05f, 0.95f) * W, gy = frand(0.05f, 0.95f) * h_, gr = frand(14.f, 34.f) * u_;
            float tilt = frand(0.25f, 0.9f), rot = frand(0, kTau);
            Rgb gc = g % 2 ? Rgb{200, 180, 255} : Rgb{255, 220, 180};
            bg_.splat(gx, gy, gr * 0.35f, gc * 0.6f);
            for (int i = 0; i < 260; ++i) {
                float rr = std::pow(frand(), 0.7f), arm = (i % 2) * 3.1416f + std::log(rr + 0.05f) * 2.2f + frand(-0.3f, 0.3f);
                float px = std::cos(arm) * rr * gr, py = std::sin(arm) * rr * gr * tilt;
                bg_.splat(gx + px * std::cos(rot) - py * std::sin(rot), gy + px * std::sin(rot) + py * std::cos(rot), 1.1f * u_,
                          gc * (0.18f * (1.f - rr)));
            }
        }
        // two distant black holes: dark disc with a thin bright photon ring
        for (int k = 0; k < 2; ++k) {
            float hx = frand(0.1f, 0.9f) * W, hy = frand(0.1f, 0.9f) * h_, hr = frand(6.f, 10.f) * u_;
            bg_.circle(hx, hy, hr * 1.35f, 1.2f * u_, Rgb{255, 200, 140} * 0.7f);
            bg_.splat(hx, hy, hr * 2.6f, Rgb{255, 170, 110} * 0.12f);
            for (int y = int(hy - hr); y <= int(hy + hr); ++y)
                for (int x = int(hx - hr); x <= int(hx + hr); ++x)
                    if (x >= 0 && y >= 0 && x < W && y < h_ && (x - hx) * (x - hx) + (y - hy) * (y - hy) < hr * hr)
                        bg_.px[size_t(y) * W + x] = 0xff000000u;
        }
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        margin_ = int(w * 0.03f) + 2;
        S_ = h_ * 0.076f;
        tex_ = NoiseTex::make(256, 5, 601);
        dust_ = NoiseTex::make(256, 6, 602);
        buildBackground();
        // planets: radius, own base speed (faster inside), size, colour, gas giant, ring
        planets_.clear();
        const float radii[8] = {1.25f, 1.75f, 2.35f, 2.95f, 4.25f, 5.1f, 5.85f, 6.5f};
        const float sizes[8] = {0.16f, 0.25f, 0.27f, 0.21f, 0.58f, 0.5f, 0.37f, 0.35f};
        for (int i = 0; i < 8; ++i) {
            Planet p{};
            p.r = radii[i];
            p.speed = 0.85f / std::pow(p.r, 1.5f) * frand(0.9f, 1.1f);
            p.ang = frand(0, kTau);
            p.size = sizes[i];
            p.hue = i / 8.f + frand(-0.04f, 0.04f);
            p.gas = i >= 4;
            p.ring = i == 5 || i == 7;
            p.tilt = frand(0.15f, 0.45f);
            int nm = i == 0 ? 0 : i < 4 ? int(frand(0, 2.2f)) : int(frand(2, 4.5f));
            for (int m = 0; m < nm; ++m)
                p.moons.push_back({p.size * frand(1.9f, 3.6f), frand(1.5f, 3.5f) * (frand() < 0.5f ? -1 : 1), frand(0, kTau),
                                   frand(0.025f, 0.06f), frand(-0.4f, 0.4f), frand(0, 1)});
            planets_.push_back(p);
        }
        belt_.clear();
        for (int i = 0; i < 1700; ++i) belt_.push_back({frand(3.35f, 3.85f), frand(0, kTau), frand(-0.05f, 0.05f), frand(0.6f, 1.4f)});
        comets_.clear();
        bolts_.clear();
        proms_.clear();
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            // every body has its own speed; bass and beats drive the whole system faster
            const float drive = 0.6f + 1.0f * a.bass + 1.6f * a.beat_env;
            for (auto& p : planets_) {
                p.ang += fdt * p.speed * drive;
                p.spin += fdt * (p.gas ? 0.6f : 0.25f);
                for (auto& m : p.moons) m.ang += fdt * m.speed * drive;
            }
            for (auto& r : belt_) r.ang += fdt * 0.85f / std::pow(r.r, 1.5f) * drive;
            az_ += fdt * (0.03f + 0.05f * a.mid);
            camT_ += fdt * (1.f + 0.6f * a.mid);
            target_ = {2.6f * std::sin(camT_ * 0.11f), 0.f, 1.9f * std::sin(camT_ * 0.083f + 1.f)};
            elev_ = 0.5f + 0.24f * std::sin(camT_ * 0.061f + 0.5f);
            D_ = 11.f + 3.f * std::sin(camT_ * 0.047f + 2.f);
            if (a.beat)  // prominences rise from the sun's edge with the beat
                for (int i = 0; i < 1 + int(a.beat_strength * 1.5f); ++i)
                    proms_.push_back({frand(0, kTau), 0, frand(0.7f, 1.3f), 0.5f + 0.9f * a.beat_strength});
            for (auto& pr : proms_) pr.life += fdt;
            proms_.erase(std::remove_if(proms_.begin(), proms_.end(), [](const Prominence& pr) { return pr.life > pr.max; }), proms_.end());
            sunPulse_ = a.bass;
            flare_ = std::max(flare_ * std::pow(0.08f, fdt), a.beat ? 0.4f + 0.6f * a.beat_strength : 0.f);
            // comets: now and then, and with every drop
            bool drop = false;
            for (int i = 0; i < a.drops_n; ++i) drop |= a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - dt < a.drop_impact[i];
            if (t >= nextComet_ || drop) {
                float ang = frand(0, kTau), r0 = 11.f;
                V3 p{std::cos(ang) * r0, frand(-1.2f, 1.2f), std::sin(ang) * r0};
                // aimed past the sun (perihelion ~1.5–3)
                float side = frand(1.5f, 3.f) * (frand() < 0.5f ? -1 : 1);
                V3 aim{-std::sin(ang) * side, 0, std::cos(ang) * side};
                V3 dir{aim.x - p.x, aim.y - p.y, aim.z - p.z};
                float l = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
                float sp = frand(1.6f, 2.4f);
                comets_.push_back({p, {dir.x / l * sp, dir.y / l * sp, dir.z / l * sp}, 0});
                nextComet_ = t + frand(18, 35);
            }
            for (auto& cm : comets_) {  // gravity of the sun bends the path
                float r2 = cm.p.x * cm.p.x + cm.p.y * cm.p.y + cm.p.z * cm.p.z + 0.3f;
                float r = std::sqrt(r2), g = 9.f / r2;
                cm.v.x -= cm.p.x / r * g * fdt; cm.v.y -= cm.p.y / r * g * fdt; cm.v.z -= cm.p.z / r * g * fdt;
                cm.p.x += cm.v.x * fdt; cm.p.y += cm.v.y * fdt; cm.p.z += cm.v.z * fdt;
                cm.life += fdt;
            }
            comets_.erase(std::remove_if(comets_.begin(), comets_.end(), [](const Comet& cm) {
                return cm.life > 3 && cm.p.x * cm.p.x + cm.p.z * cm.p.z > 160.f;
            }), comets_.end());
            // intergalactic thunderstorm in the Milky Way
            if ((a.beat && a.beat_strength > 0.55f && frand() < 0.45f) || drop) {
                float t0 = frand(0.1f, 0.85f), x0, y0, x1, y1;
                bandPoint(t0, x0, y0);
                bandPoint(t0 + frand(0.05f, 0.15f), x1, y1);
                y0 += frand(-0.08f, 0.08f) * h_;
                y1 += frand(-0.08f, 0.08f) * h_;
                Bolt b;
                b.pts = {x0, y0};
                zigzag(b.pts, x0, y0, x1, y1, h_ * 0.06f, 6);
                b.life = b.max = 0.35f + 0.25f * a.beat_strength;
                bolts_.push_back(std::move(b));
                stormGlow_ = 1.f;
                stormX_ = (x0 + x1) * 0.5f;
                stormY_ = (y0 + y1) * 0.5f;
            }
            for (auto& b : bolts_) b.life -= fdt;
            bolts_.erase(std::remove_if(bolts_.begin(), bolts_.end(), [](const Bolt& b) { return b.life <= 0; }), bolts_.end());
            stormGlow_ *= std::pow(0.02f, fdt);
        }

        // --- background (copied with the eye's offset: it is "at infinity")
        int off = std::clamp(margin_ - int(std::lround(v.shift(1.f))), 0, 2 * margin_);
        const int BW = w_ + 2 * margin_;
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y)
                std::copy_n(&bg_.px[size_t(y) * BW + size_t(off)], size_t(w_), &c.px[size_t(y) * w_]);
        });
        const float bgs = v.shift(0.9f);
        if (stormGlow_ > 0.01f) c.splat(stormX_ + bgs, stormY_, h_ * 0.35f, pal(0.6f) * (0.35f * stormGlow_) + Rgb{60, 60, 90} * stormGlow_);
        for (const auto& b : bolts_) {
            bool on = b.life > b.max - 0.06f || std::fmod(b.life * 19.f, 1.f) < 0.6f;
            if (!on) continue;
            float k = b.life / b.max;
            for (size_t i = 2; i + 1 < b.pts.size(); i += 2) {
                c.line(b.pts[i - 2] + bgs, b.pts[i - 1], b.pts[i] + bgs, b.pts[i + 1], 6.f * u_, pal(0.62f) * (0.25f * k));
                c.line(b.pts[i - 2] + bgs, b.pts[i - 1], b.pts[i] + bgs, b.pts[i + 1], 1.3f * u_, Rgb{230, 235, 255} * (1.1f * k));
            }
        }

        // --- orbits (each planet glows with "its" frequency band) and the asteroid belt
        float sx, sy, d, k;
        for (size_t i = 0; i < planets_.size(); ++i) {
            const auto& p = planets_[i];
            float bv = band_lin(a, 0.08f + 0.84f * float(i) / 7.f);
            Rgb oc = pal(p.hue) * (0.06f + 0.35f * bv);
            float px0 = 0, py0 = 0;
            for (int s = 0; s <= 96; ++s) {
                float an = kTau * s / 96;
                project({std::cos(an) * p.r, 0, std::sin(an) * p.r}, sx, sy, d, k, v);
                if (s) c.line(px0, py0, sx, sy, 0.9f * u_, oc);
                px0 = sx; py0 = sy;
            }
        }
        for (const auto& r : belt_) {
            project({std::cos(r.ang) * r.r, r.y, std::sin(r.ang) * r.r}, sx, sy, d, k, v);
            c.splat(sx, sy, r.size * u_ * k, Rgb{150, 140, 130} * (0.35f + 0.4f * a.mid));
        }

        // --- bodies, painted far to near
        std::vector<Body> bodies;
        project({0, 0, 0}, sx, sy, d, k, v);
        bodies.push_back({d, 0, 0, 0, sx, sy, 0.55f * S_ * k * (1.f + 0.06f * sunPulse_), {0, 0, 0}});
        for (size_t i = 0; i < planets_.size(); ++i) {
            const auto& p = planets_[i];
            V3 pw{std::cos(p.ang) * p.r, 0, std::sin(p.ang) * p.r};
            project(pw, sx, sy, d, k, v);
            bodies.push_back({d, 1, int(i), 0, sx, sy, p.size * S_ * k, pw});
            for (size_t m = 0; m < p.moons.size(); ++m) {
                const auto& mo = p.moons[m];
                V3 mw{pw.x + std::cos(mo.ang) * mo.r, std::sin(mo.ang) * mo.r * mo.incl, pw.z + std::sin(mo.ang) * mo.r};
                project(mw, sx, sy, d, k, v);
                bodies.push_back({d, 2, int(i), int(m), sx, sy, mo.size * S_ * k, mw});
            }
        }
        for (size_t i = 0; i < comets_.size(); ++i) {
            project(comets_[i].p, sx, sy, d, k, v);
            bodies.push_back({d, 3, int(i), 0, sx, sy, 0.05f * S_ * k, comets_[i].p});
        }
        std::sort(bodies.begin(), bodies.end(), [](const Body& x, const Body& y) { return x.depth > y.depth; });

        Rgb sunCol = pal(0.12f) * 0.5f + Rgb{255, 220, 150} * 0.5f;
        for (const auto& b : bodies) {
            if (b.kind == 0) {  // sun: corona, glowing disc with boiling surface, flares on beats
                c.splat(b.sx, b.sy, b.rad * 4.5f, sunCol * (0.18f + 0.25f * sunPulse_ + 0.3f * flare_));
                c.splat(b.sx, b.sy, b.rad * 2.0f, sunCol * (0.5f + 0.4f * flare_));
                int r = int(b.rad) + 1;
                for (int y = int(b.sy) - r; y <= int(b.sy) + r; ++y) {
                    if (y < 0 || y >= h_) continue;
                    for (int x = int(b.sx) - r; x <= int(b.sx) + r; ++x) {
                        if (x < 0 || x >= w_) continue;
                        float nx = (x - b.sx) / b.rad, ny = (y - b.sy) / b.rad, r2 = nx * nx + ny * ny;
                        if (r2 >= 1.f) continue;
                        float boil = tex_.at(nx * 40.f + ft * 9.f, ny * 40.f - ft * 7.f);
                        float limb = std::sqrt(1.f - r2);
                        Rgb col = sunCol * (0.75f + 0.5f * boil) * (0.65f + 0.45f * limb) + Rgb{255, 255, 235} * (0.35f * limb * limb);
                        c.px[size_t(y) * w_ + x] = pack(col);
                    }
                }
                // flames around the limb: length from bass + spectrum, flicker, longer on the beat
                const int NR = 64;
                for (int f = 0; f < NR; ++f) {
                    float an = kTau * f / NR + ft * 0.05f;
                    float fl = tex_.at(f * 9.f, ft * 35.f);
                    float len = b.rad * (0.12f + 0.55f * band_at(a, float(f) / NR) * (0.4f + a.bass) + 0.55f * a.beat_env * fl + 0.15f * fl);
                    float ca = std::cos(an), sa = std::sin(an);
                    float x0 = b.sx + ca * b.rad * 0.95f, y0 = b.sy + sa * b.rad * 0.95f;
                    float x1 = b.sx + ca * (b.rad + len), y1 = b.sy + sa * (b.rad + len);
                    float wob = (fl - 0.5f) * len * 0.5f;  // flames lick sideways
                    // soft flame: wide faint glow + brighter core, tapering towards the tip
                    c.line(x0, y0, x1 - sa * wob, y1 + ca * wob, std::max(1.5f, b.rad * 0.16f), sunCol * (0.07f + 0.08f * fl));
                    c.line(x0, y0, (x0 + x1) * 0.5f - sa * wob * 0.5f, (y0 + y1) * 0.5f + ca * wob * 0.5f, std::max(0.8f, b.rad * 0.06f),
                           (sunCol * 0.7f + Rgb{255, 255, 220} * 0.3f) * (0.25f + 0.3f * fl));
                }
                // prominences: glowing arcs that rise from the edge and fall back
                for (const auto& pr : proms_) {
                    float q = pr.life / pr.max, rise = std::sin(q * 3.1416f);
                    float h = b.rad * pr.height * rise;
                    float px0 = 0, py0 = 0;
                    for (int s = 0; s <= 16; ++s) {
                        float u = float(s) / 16;
                        float an = pr.ang + (u - 0.5f) * 0.45f;
                        float rr = b.rad * 0.98f + h * std::sin(u * 3.1416f);
                        float x = b.sx + std::cos(an) * rr, y = b.sy + std::sin(an) * rr;
                        if (s) {
                            Rgb pc = sunCol * 0.6f + Rgb{255, 90, 40} * 0.4f;
                            c.line(px0, py0, x, y, std::max(1.5f, b.rad * 0.2f), pc * (0.12f * rise));
                            c.line(px0, py0, x, y, std::max(0.8f, b.rad * 0.07f), pc * (0.8f * rise));
                        }
                        px0 = x; py0 = y;
                    }
                }
            } else if (b.kind == 1 || b.kind == 2) {
                const Planet& p = planets_[size_t(b.idx)];
                V3 L = toCam({-b.world.x, -b.world.y, -b.world.z});
                if (b.kind == 1) {
                    float bv = band_lin(a, 0.08f + 0.84f * float(b.idx) / 7.f);
                    auto ring = [&](bool back) {  // a few thin ellipses, back half behind the planet
                        for (int rr = 0; rr < 4; ++rr) {
                            float rad = b.rad * (1.6f + rr * 0.22f);
                            Rgb rc = pal(p.hue + 0.1f) * (0.45f + 0.3f * bv) * (rr == 2 ? 0.5f : 1.f);
                            float px0 = 0, py0 = 0;
                            for (int s = 0; s <= 48; ++s) {
                                float an = kTau * s / 48;
                                bool isBack = std::sin(an) < 0;
                                float x = b.sx + std::cos(an) * rad, y = b.sy + std::sin(an) * rad * p.tilt;
                                if (s && isBack == back) c.line(px0, py0, x, y, std::max(0.7f, b.rad * 0.06f), rc);
                                px0 = x; py0 = y;
                            }
                        }
                    };
                    if (p.ring) ring(true);
                    sphere(c, b.sx, b.sy, b.rad, L, pal, p.hue, p.gas, p.spin, 0.2f + 0.8f * bv);
                    if (p.ring) ring(false);
                } else {
                    const Moon& mo = p.moons[size_t(b.sub)];
                    sphere(c, b.sx, b.sy, b.rad, L, pal, mo.hue, false, 0.f, 0.f);
                }
            } else {  // comet: nucleus + tail pointing away from the sun
                const Comet& cm = comets_[size_t(b.idx)];
                float r = std::sqrt(cm.p.x * cm.p.x + cm.p.y * cm.p.y + cm.p.z * cm.p.z) + 0.1f;
                float len = std::min(4.f, 6.f / r);
                for (int s = 30; s >= 0; --s) {
                    float q = float(s) / 30;
                    V3 tp{cm.p.x + cm.p.x / r * len * q, cm.p.y + cm.p.y / r * len * q, cm.p.z + cm.p.z / r * len * q};
                    float tx, ty, td, tk;
                    project(tp, tx, ty, td, tk, v);
                    c.splat(tx, ty, (2.f + 9.f * q) * u_ * tk, (pal(0.55f) * 0.6f + Rgb{120, 160, 255} * 0.4f) * (0.5f * (1.f - q)));
                }
                c.splat(b.sx, b.sy, 4.f * u_, Rgb{255, 255, 255} * 1.4f);
                c.splat(b.sx, b.sy, 12.f * u_, Rgb{180, 210, 255} * 0.35f);
            }
        }
    }
};

}  // namespace

std::unique_ptr<Effect> make_solarsystem() { return std::make_unique<SolarSystem>(); }

}  // namespace visualtv::viz::fx
