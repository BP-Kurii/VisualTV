// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// More visualizations: fire & smoke, black hole, synthwave.
#include "viz/fxutil.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace visualtv::viz::fx {

namespace {

// ------------------------------------------------------------- Fire & smoke ---
// Heat field on a coarse grid (classic demo fire with noise-driven turbulence), a smoke
// density field that rises from the cooling flame tips, and embers thrown up by beats.
class Fire : public Effect {
    struct Ember { float x, y, vx, vy, life, max, z, size, hue; };
    int w_ = 0, h_ = 0, gw_ = 0, gh_ = 0;
    float u_ = 1;
    std::vector<float> heat_, heat2_, smoke_, smoke2_;
    std::vector<float> fuel_, fuelTarget_;  // per column, changes smoothly (no horizontal bands)
    float power_ = 0.5f;
    std::vector<Ember> embers_;
    NoiseTex noise_;
    float time_ = 0, hue_ = 0;
    // glowing wisps (per eye, half resolution): the brightest flames and the sparks leave trails that rise, flicker
    // like hot air and fade; plus a soft glow (bloom) around the hottest parts
    Canvas wisp_[2];
    std::vector<Pixel> wtmp_;
    std::vector<float> glowA_, glowB_;

    float& H(std::vector<float>& f, int x, int y) { return f[size_t(y) * gw_ + size_t(x)]; }
    static float bil(const std::vector<float>& f, int gw, int gh, float x, float y) {
        x = std::clamp(x, 0.f, gw - 1.001f);
        y = std::clamp(y, 0.f, gh - 1.001f);
        int ix = int(x), iy = int(y);
        float fx = x - ix, fy = y - iy;
        const float* r0 = &f[size_t(iy) * gw + ix];
        const float* r1 = r0 + gw;
        return (r0[0] * (1 - fx) + r0[1] * fx) * (1 - fy) + (r1[0] * (1 - fx) + r1[1] * fx) * fy;
    }

    void step(const Analysis& a, float dt) {
        time_ += dt;
        // fuel along the bottom: spectrum-shaped (bass in the middle), louder = higher flames.
        // Every column has its own slowly wandering fuel and the music acts smoothed – a global,
        // per-frame change would climb up the fire as a horizontal band.
        const float target = 0.35f + 0.45f * a.level + 0.5f * a.bass + 0.35f * a.beat_env;
        power_ += (target - power_) * std::min(1.f, dt * 6.f);
        for (int x = 0; x < gw_; ++x) {
            if (frand() < dt * 6.f) fuelTarget_[size_t(x)] = frand() < 0.55f ? frand(0.85f, 1.35f) : frand(0.f, 0.35f);
            fuel_[size_t(x)] += (fuelTarget_[size_t(x)] - fuel_[size_t(x)]) * std::min(1.f, dt * 9.f);
            float b = band_at(a, float(x) / gw_ + 0.5f);
            float edge = smoothstep(0.f, 0.12f, float(x) / gw_) * smoothstep(0.f, 0.12f, 1.f - float(x) / gw_);
            float fuel = power_ * (0.55f + 0.75f * b) * edge * fuel_[size_t(x)];
            for (int y = gh_ - 2; y < gh_; ++y) H(heat_, x, y) = std::min(1.25f, fuel * frand(0.85f, 1.15f));
        }
        // rise with turbulence and cooling (taller flames with more bass); 3 sub-steps per frame so
        // the heat climbs fast and mostly upwards (sideways the noise only shifts it, no smearing)
        const float coolBase = 1.f / (gh_ * (0.34f + 0.3f * a.bass + 0.14f * a.beat_env));
        for (int sub = 0; sub < 3; ++sub) {
            const float tt = time_ * 45.f + sub * 7.f;
            for (int y = 0; y < gh_ - 2; ++y)
                for (int x = 0; x < gw_; ++x) {
                    // smooth (sub-cell) sideways drift – whole-cell jumps would leave horizontal seams
                    float drift = (noise_.at(x * 1.9f, y * 0.45f + tt) - 0.5f) * 1.8f;
                    float xf = std::clamp(x + drift, 0.f, gw_ - 1.001f);
                    int x0 = int(xf);
                    float fx = xf - x0;
                    int x1 = std::min(x0 + 1, gw_ - 1), xl = std::max(x0 - 1, 0), xr = std::min(x1 + 1, gw_ - 1);
                    float up1 = H(heat_, x0, y + 1) * (1 - fx) + H(heat_, x1, y + 1) * fx;
                    float up2 = H(heat_, x0, y + 2) * (1 - fx) + H(heat_, x1, y + 2) * fx;
                    float side = (H(heat_, xl, y + 1) + H(heat_, xr, y + 1)) * 0.5f;
                    float s = up1 * 0.62f + side * 0.16f + up2 * 0.22f;
                    float cool = coolBase * (0.35f + 1.3f * noise_.at(x * 2.7f + 90.f, y * 2.2f + tt * 1.3f));
                    H(heat2_, x, y) = std::max(0.f, s - cool);
                }
            for (int y = gh_ - 2; y < gh_; ++y)
                for (int x = 0; x < gw_; ++x) H(heat2_, x, y) = H(heat_, x, y);
            heat_.swap(heat2_);
        }
        // smoke: born at the cooling tips, drifts up and sideways, slowly fades
        for (int y = 0; y < gh_; ++y)
            for (int x = 0; x < gw_; ++x) {
                float wind = (noise_.at(x * 1.3f + 40.f, y * 1.3f + time_ * 18.f) - 0.5f) * 2.2f;
                float s = bil(smoke_, gw_, gh_, x + wind, y + 0.55f) * 0.985f;
                float hh = H(heat_, x, y);
                if (hh > 0.04f && hh < 0.25f) s += 0.035f * (0.25f - hh) / 0.21f;
                H(smoke2_, x, y) = std::min(1.f, s * 0.995f);
            }
        smoke_.swap(smoke2_);
        // embers on beats (and a few all the time with the treble)
        int n = a.beat ? int(8 + 26 * a.beat_strength) : (frand() < dt * (2.f + 8.f * a.treble) ? 1 : 0);
        for (int i = 0; i < n; ++i)
            embers_.push_back({frand(0.25f, 0.75f) * w_, h_ * frand(0.55f, 0.85f), frand(-60, 60) * u_,
                               -frand(220, 560) * u_ * (0.7f + a.beat_strength), 0, frand(1.4f, 3.2f), frand(-0.9f, 0.4f),
                               frand(1.4f, 3.f) * u_, frand(0.f, 0.15f)});
        for (auto& e : embers_) {
            e.life += dt;
            float turb = (noise_.at(e.x * 0.02f, e.y * 0.02f + time_ * 30.f) - 0.5f) * 300.f * u_;
            e.vx += turb * dt;
            e.vy += 60.f * u_ * dt;  // a little drag back
            e.x += e.vx * dt;
            e.y += e.vy * dt;
        }
        embers_.erase(std::remove_if(embers_.begin(), embers_.end(), [&](const Ember& e) { return e.life > e.max || e.y < -20; }),
                      embers_.end());
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        gw_ = std::max(64, w / 4);
        gh_ = std::max(36, h / 4);
        heat_.assign(size_t(gw_) * gh_, 0.f);
        heat2_ = heat_;
        smoke_ = heat_;
        smoke2_ = heat_;
        fuel_.assign(size_t(gw_), 0.5f);
        fuelTarget_.assign(size_t(gw_), 0.5f);
        noise_ = NoiseTex::make(256, 4, 77);
        embers_.clear();
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double, double dt, const View& v) override {
        if (v.primary && dt > 0) {
            step(a, float(dt));
            hue_ += float(dt) * 0.01f;
        }
        // the two fuel rows stay below the picture
        const float sx = float(gw_) / w_, sy = float(gh_ - 3) / h_;
        const float smokeShift = v.shift(0.55f), flameShift = v.shift(0.1f);
        Rgb base = pal(hue_ + 0.05f);
        Rgb smokeTint = pal(hue_ + 0.15f) * 0.08f + Rgb{36, 35, 40};
        const float glow = 0.10f + 0.25f * a.bass + 0.2f * a.beat_env;

        // --- glowing wisps (half resolution, per eye): moved up with a flickering sideways wobble like hot air,
        // fading; fed by the flame tips and the sparks
        Canvas& W = wisp_[std::clamp(v.index, 0, 1)];
        const int ww = std::max(2, w_ / 2), wh = std::max(2, h_ / 2);
        if (W.w != ww || W.h != wh) { W.resize(ww, wh); W.clear(0xff000000u); }
        {
            const float steps = std::max(0.f, v.fdt * 30.f);
            wtmp_ = W.px;
            const float rise = (1.4f + 1.2f * power_) * u_ * steps;
            const float wob = (0.6f + 2.2f * a.treble + 0.8f * a.beat_env) * u_ * steps;
            const uint32_t m = uint32_t(std::clamp(std::pow(0.9f, steps), 0.f, 1.f) * 256.f);
            const float fsx = float(gw_) / float(ww), fsy = float(gh_ - 3) / float(wh);
            const float hShift = flameShift * 0.5f;
            parallel_rows(wh, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    Pixel* o = &W.px[size_t(y) * size_t(ww)];
                    const float gy = (float(y) + 0.5f) * fsy - 0.5f;
                    for (int x = 0; x < ww; ++x) {
                        const float n = noise_.at(float(x) * 0.35f, float(y) * 0.35f + time_ * 40.f) - 0.5f;
                        const int ix = std::clamp(int(float(x) + n * 2.f * wob), 0, ww - 1), iy = std::clamp(int(float(y) + rise), 0, wh - 1);
                        const Pixel q = wtmp_[size_t(iy) * size_t(ww) + size_t(ix)];
                        uint32_t r = ((q >> 16) & 255) * m >> 8, g = ((q >> 8) & 255) * m >> 8, b = (q & 255) * m >> 8;
                        // the flame tips (hot, but not the solid base) feed in
                        const float hh = bil(heat_, gw_, gh_, (float(x) - hShift + 0.5f) * fsx - 0.5f, gy);
                        const float k = smoothstep(0.3f, 0.7f, hh) * (1.f - smoothstep(0.9f, 1.2f, hh));
                        if (k > 0.01f) {
                            const Rgb add = pal(hue_ + 0.12f + 0.2f * hh) * (0.09f * k);
                            r = std::min(255u, r + uint32_t(add.r)); g = std::min(255u, g + uint32_t(add.g)); b = std::min(255u, b + uint32_t(add.b));
                        }
                        o[x] = 0xff000000u | (r << 16) | (g << 8) | b;
                    }
                }
            });
            for (const auto& e : embers_) {  // the sparks leave a trail
                const float k = 1.f - e.life / e.max;
                const Rgb col = pal(hue_ + 0.25f + e.hue) * (1.4f * k) + Rgb{255, 220, 160} * (0.5f * k * k);
                W.splat((e.x + v.shift(e.z)) * 0.5f, e.y * 0.5f, e.size * 0.35f, col * 0.35f);
            }
        }
        // --- glow: the heat field (quarter resolution) blurred – two sliding box passes each way (radius 3 cells)
        glowA_.resize(heat_.size());
        glowB_.resize(heat_.size());
        for (size_t i = 0; i < heat_.size(); ++i) glowA_[i] = smoothstep(0.3f, 1.f, heat_[i]);
        for (int pass = 0; pass < 2; ++pass) {
            for (int y = 0; y < gh_; ++y) {
                const float* in = &glowA_[size_t(y) * size_t(gw_)];
                float* o = &glowB_[size_t(y) * size_t(gw_)];
                float sum = 0;
                for (int k = -3; k <= 3; ++k) sum += in[std::clamp(k, 0, gw_ - 1)];
                for (int x = 0; x < gw_; ++x) {
                    o[x] = sum / 7.f;
                    sum += in[std::min(gw_ - 1, x + 4)] - in[std::max(0, x - 3)];
                }
            }
            for (int x = 0; x < gw_; ++x) {
                float sum = 0;
                for (int k = -3; k <= 3; ++k) sum += glowB_[size_t(std::clamp(k, 0, gh_ - 1)) * size_t(gw_) + size_t(x)];
                for (int y = 0; y < gh_; ++y) {
                    glowA_[size_t(y) * size_t(gw_) + size_t(x)] = sum / 7.f;
                    sum += glowB_[size_t(std::min(gh_ - 1, y + 4)) * size_t(gw_) + size_t(x)] - glowB_[size_t(std::max(0, y - 3)) * size_t(gw_) + size_t(x)];
                }
            }
        }
        const Rgb glowCol = pal(hue_ + 0.18f) * (0.3f + 0.4f * a.beat_env + 0.15f * a.bass);
        const float wsx = float(ww) / float(w_), wsy = float(wh) / float(h_);

        // --- the picture: smoke, flames (with heat shimmer), the wisps and the glow in one pass
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                float vy = float(y) / h_;
                Rgb bg = Rgb{4, 3, 8} * (1 - vy) + Rgb{14, 7, 9} * vy + base * (glow * vy * vy * 0.6f);
                Pixel* out = &c.px[size_t(y) * w_];
                float gy = (y + 0.5f) * sy - 0.5f;
                // heat shimmer: each row wavers sideways a little, more higher up and with the highs
                const float shim = (0.25f + 0.9f * a.treble) * (1.15f - vy) * std::sin(gy * 0.9f + time_ * 13.f) +
                                   0.3f * (1.15f - vy) * std::sin(gy * 2.3f - time_ * 21.f) * a.treble;
                const float wy = (float(y) + 0.5f) * wsy - 0.5f;
                for (int x = 0; x < w_; ++x) {
                    float hh = bil(heat_, gw_, gh_, (x - flameShift + 0.5f) * sx - 0.5f + shim, gy);
                    float sm = bil(smoke_, gw_, gh_, (x - smokeShift + 0.5f) * sx - 0.5f + shim * 0.6f, gy);
                    float sa = std::min(0.7f, sm * 0.9f);
                    // smoke: grey with a hint of the colour scheme, lit from below by the flames
                    Rgb col = bg * (1 - sa) + smokeTint * sa + base * (sa * glow * 0.5f);
                    if (hh > 0.01f) {
                        float k = std::pow(std::min(hh, 1.f), 1.3f);
                        Rgb f = pal(hue_ + std::min(hh, 1.f) * 0.38f) * (1.7f * k);
                        float white = smoothstep(0.72f, 1.05f, hh);
                        col = col + f + Rgb{255, 245, 225} * (0.9f * white);
                    }
                    const float g = bil(glowA_, gw_, gh_, (x - flameShift + 0.5f) * sx - 0.5f, gy);
                    col = col + unpack(W.sample((float(x) + 0.5f) * wsx - 0.5f, wy)) + glowCol * g;
                    out[x] = pack(col);
                }
            }
        });
        for (const auto& e : embers_) {
            float k = 1.f - e.life / e.max;
            float flick = 0.6f + 0.4f * std::sin(e.life * 37.f + e.x);
            Rgb col = pal(hue_ + 0.25f + e.hue) * (1.4f * k * flick) + Rgb{255, 220, 160} * (0.5f * k * k);
            c.splat(e.x + v.shift(e.z), e.y, e.size * (0.6f + 0.4f * k), col);
        }
    }
};

// ------------------------------------------------------------- Black hole ---
// Gravitationally lensed star field and nebula, a tilted accretion disk whose far side
// bends over the shadow (photon ring), Doppler-brightened approaching side, beat flares
// running around the disk and polar jets on drops / very strong beats.
class BlackHole : public Effect {
    int w_ = 0, h_ = 0;   // render size (half of the output, upscaled at the end)
    int ow_ = 0, oh_ = 0; // output size
    float u_ = 1;
    Canvas small_;
    NoiseTex neb_, swirl_;
    float rot_ = 0, flare_ = 0, flareAng_ = 0, jet_ = 0, hue_ = 0, ringFlash_ = 0;
    // clumps of matter spiral in and hit the inner edge of the disk exactly on a beat
    struct Clump { double T, key; float s, tone, ang0, len; };
    BeatPlanner planner_;
    std::vector<Clump> clumps_;
    static constexpr float kFall = 1.8f;  // seconds from the outer edge to the inner one
    // position of a clump `tau` seconds before its impact (radius in units of the inner edge, disk angle)
    void clumpAt(const Clump& c, float tau, float& r, float& ang) const {
        float q = std::clamp(tau / kFall, 0.f, 1.f);
        r = 1.f + 2.2f * std::pow(q, 0.75f);
        ang = c.ang0 - 5.5f * (1.f - std::pow(q, 0.5f));  // speeds up while falling in
    }

public:
    void resize(int w, int h) override {
        ow_ = w; oh_ = h;
        w_ = (w + 1) / 2; h_ = (h + 1) / 2; u_ = h_ / 1080.f;
        small_.resize(w_, h_);
        neb_ = NoiseTex::make(256, 5, 91);
        swirl_ = NoiseTex::make(256, 4, 92);
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            rot_ += fdt * (0.35f + 1.4f * a.mid + 0.6f * a.beat_env);
            hue_ += fdt * 0.01f;
            planner_.plan(a, t, kFall, [&](double T, float s, float len, float tone, double key) {
                clumps_.push_back({T, key, s, tone, frand(0, kTau), len});
            });
            for (auto& cl : clumps_) {
                int i = BeatPlanner::find(a, cl.key);
                if (i >= 0) cl.len = std::max(cl.len, a.upcoming_len[i]);
                if (cl.T <= t && cl.T > t - dt) {  // impact: the disk flares up where it hits, the photon ring flashes
                    float r, an;
                    clumpAt(cl, 0, r, an);
                    flare_ = std::max(flare_, 0.6f + 0.6f * cl.s);
                    flareAng_ = an - rot_;
                    ringFlash_ = std::max(ringFlash_, 0.5f + 0.5f * cl.s);
                    if (cl.len > 0.6f) jet_ = std::max(jet_, 0.6f);  // a held bass: the hole spits jets
                }
            }
            clumps_.erase(std::remove_if(clumps_.begin(), clumps_.end(), [&](const Clump& cl) { return t > cl.T + std::min(cl.len, 1.5f) + 0.05; }), clumps_.end());
            ringFlash_ *= std::pow(0.03f, fdt);
            bool drop = false;
            for (int i = 0; i < a.drops_n; ++i) drop |= a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - dt < a.drop_impact[i];
            if (drop) jet_ = 1.f;
            flare_ *= std::pow(0.05f, fdt);
            jet_ *= std::pow(0.3f, fdt);
        }
        const float cx = w_ * 0.5f, cy = h_ * 0.5f;
        const float Rsh = h_ * 0.13f * (1.f + 0.06f * a.bass + 0.04f * a.beat_env);  // shadow radius
        const float rin = Rsh * 1.25f, rout = Rsh * 3.8f, cosT = 0.2f;              // disk seen almost edge-on
        const float lensK = Rsh * Rsh * 1.35f;
        // disparity is given in output pixels – the disk is computed at half resolution
        const float bgShift = v.shift(1.f) * 0.5f, backShift = v.shift(0.3f) * 0.5f, frontShift = v.shift(-0.4f) * 0.5f;
        float bandv[64];
        for (int i = 0; i < 64; ++i) bandv[i] = 0.6f + 0.9f * band_at(a, i / 64.f);
        const float ns = 256.f / (h_ * 1.4f);
        const float nebRot = ft * 0.02f, cr = std::cos(nebRot), sr = std::sin(nebRot);
        auto disk = [&](float dx, float dy, float& out_bright, float& out_temp, float& out_ang) {
            float yd = dy / cosT;
            float rd = std::sqrt(dx * dx + yd * yd);
            if (rd < rin * 0.9f || rd > rout * 1.05f) return false;
            float fade = smoothstep(rin * 0.9f, rin * 1.1f, rd) * (1 - smoothstep(rout * 0.8f, rout * 1.05f, rd));
            float temp = std::pow(std::clamp((rout - rd) / (rout - rin), 0.f, 1.f), 1.4f);
            float ang = std::atan2(yd, dx);
            float sw = ang - rot_ * std::pow(rin / rd, 1.5f) * 2.5f;           // inner parts orbit faster
            float tex = 0.45f + 0.75f * swirl_.at(rd / Rsh * 22.f, (sw / kTau) * 256.f * 2.f);
            float doppler = 1.f + 0.75f * std::cos(ang + 0.3f);                  // approaching side brighter
            float da = std::remainder(ang - (flareAng_ + rot_), kTau);
            float fl = flare_ * std::exp(-da * da * 6.f) * 1.8f;
            float bands = bandv[int((ang / kTau + 0.5f) * 63.99f)];
            out_bright = fade * temp * tex * doppler * bands + fl * fade;
            out_temp = temp;
            out_ang = ang;
            return true;
        };
        Rgb hot = pal(hue_ + 0.15f), cool = pal(hue_ + 0.45f);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * w_];
                float dy = y - cy;
                for (int x = 0; x < w_; ++x) {
                    // --- lensed background
                    float bx = x - cx - bgShift;
                    float r2 = bx * bx + dy * dy + 1.f;
                    float f = 1.f - lensK / r2;
                    float sxp = bx * f, syp = dy * f;
                    float nx = sxp * cr - syp * sr, ny = sxp * sr + syp * cr;
                    float nv = neb_.at(nx * ns + 300.f, ny * ns + 300.f);
                    float nb = smoothstep(0.45f, 1.f, nv);
                    Rgb col = Rgb{2, 2, 6} + pal(hue_ + 0.6f + nv * 0.3f) * (0.22f * nb * nb) +
                              Rgb{220, 225, 255} * star_field(nx + 5000.f, ny + 5000.f, 9.f * u_ + 4.f);
                    // --- far half of the disk (behind the hole)
                    float bri, temp, ang;
                    if (dy < 0 && disk(x - cx - backShift, dy, bri, temp, ang))
                        col = col + (cool * (1 - temp) + hot * temp) * (bri * 1.3f) + Rgb{255, 250, 240} * (bri * temp * temp * 0.5f);
                    // --- shadow + photon ring + lensed far side arching over the top
                    float hx = x - cx;
                    float rh = std::sqrt(hx * hx + dy * dy);
                    if (rh < Rsh * 1.04f) col = col * smoothstep(Rsh * 0.98f, Rsh * 1.04f, rh);
                    float ringd = (rh - Rsh * 1.08f) / (Rsh * 0.05f);
                    float rang = std::atan2(dy, hx);
                    float ring = std::exp(-ringd * ringd) * (0.7f + 0.8f * bandv[int((rang / kTau + 0.5f) * 63.99f)]);
                    float arcd = (rh - Rsh * 1.3f) / (Rsh * 0.16f);
                    float arc = dy < 0 ? std::exp(-arcd * arcd) * smoothstep(0.f, Rsh * 0.9f, -dy) : 0.f;
                    col = col + hot * (ring * (0.9f + 0.4f * a.beat_env + 1.2f * ringFlash_)) + (hot * 0.6f + cool * 0.4f) * (arc * 0.9f);
                    // --- near half of the disk (in front of the hole)
                    if (dy >= 0 && disk(x - cx - frontShift, dy, bri, temp, ang))
                        col = col + (cool * (1 - temp) + hot * temp) * (bri * 1.3f) + Rgb{255, 250, 240} * (bri * temp * temp * 0.5f);
                    // --- polar jets
                    if (jet_ > 0.02f) {
                        float ady = std::fabs(dy);
                        if (ady > Rsh * 0.6f) {
                            float wdt = Rsh * (0.1f + 0.25f * ady / h_);
                            float j = std::exp(-(hx * hx) / (wdt * wdt)) * jet_ * std::exp(-ady / (h_ * 0.45f));
                            col = col + (cool * 0.6f + Rgb{200, 220, 255} * 0.4f) * (j * 1.5f);
                        }
                    }
                    out[x] = pack(col);
                }
            }
        });
        // falling clumps with a glowing trail (a held bass: a long stream of matter); hidden behind the shadow
        for (const auto& cl : clumps_) {
            float tau0 = float(cl.T - t);
            Rgb cc = cl.tone < 0.4f ? hot * 0.6f + Rgb{255, 220, 170} * 0.4f : cool * 0.6f + Rgb{190, 210, 255} * 0.4f;
            float size = Rsh * (cl.tone < 0.4f ? 0.12f : 0.07f) * (0.7f + 0.6f * cl.s);
            int segs = 1 + int(std::min(cl.len, 1.5f) / 0.05f);
            for (int k = 0; k < segs; ++k) {
                float tau = tau0 + k * 0.05f;
                if (tau < 0 || tau > kFall) continue;
                for (int tr = 0; tr < 8; ++tr) {  // short trail behind the clump
                    float r, an;
                    clumpAt(cl, tau + tr * 0.03f, r, an);
                    float dx = std::cos(an) * r * rin, dy = std::sin(an) * r * rin * cosT;
                    bool behind = dy < 0;
                    float hx = dx, rh = std::sqrt(hx * hx + dy * dy);
                    if (behind && rh < Rsh * 1.05f) continue;
                    float sh = behind ? backShift : frontShift;
                    float fade = (1.f - tr / 8.f) * std::min(1.f, (kFall - tau) * 2.f) * (k ? 0.6f : 1.f);
                    float near = 1.f + 0.6f * (1.f - std::clamp(tau / kFall, 0.f, 1.f));  // brighter as it falls in
                    small_.splat(cx + dx + sh, cy + dy, size * (1.f - tr * 0.08f), cc * (0.9f * fade * near));
                }
            }
        }
        parallel_rows(oh_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &c.px[size_t(y) * ow_];
                float sy = (y + 0.5f) * 0.5f - 0.5f;
                for (int x = 0; x < ow_; ++x) out[x] = small_.sample((x + 0.5f) * 0.5f - 0.5f, sy);
            }
        });
    }
};

// -------------------------------------------------------------- Synthwave ---
class Synthwave : public Effect {
    struct Ripple { float z, strength; };
    struct Star { float x, y, ph; };
    // beat-timed: a wave in the grid and a neon arch over the road, both pass the camera exactly on the beat
    struct Pass { double T, key; float s, tone, len; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    float scroll_ = 0, sway_ = 0, sunFlash_ = 0;
    std::vector<Ripple> ripples_;
    std::vector<Pass> passes_;
    BeatPlanner planner_;
    static constexpr float kRollSpeed = 14.f, kPassZ = 1.2f;
    std::vector<Star> stars_;
    NoiseTex mount_;
    static constexpr float kCamH = 1.f, kFar = 40.f;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        mount_ = NoiseTex::make(256, 4, 123);
        stars_.clear();
        for (int i = 0; i < 160; ++i) stars_.push_back({frand(0, float(w)), frand(0, h * 0.42f), frand(0, kTau)});
        ripples_.clear();
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            const float tempo = std::clamp(planner_.bpm() / 120.f, 0.7f, 1.5f);
            scroll_ += fdt * (1.2f + 4.5f * a.bass + 2.5f * a.beat_env) * tempo;
            sway_ += fdt * (0.6f + a.mid);
            planner_.plan(a, t, 1.7, [&](double T, float s, float len, float tone, double key) { passes_.push_back({T, key, s, tone, len}); });
            for (auto& p : passes_) {
                int i = BeatPlanner::find(a, p.key);
                if (i >= 0) p.len = std::max(p.len, a.upcoming_len[i]);
                if (p.T <= t && p.T > t - dt) sunFlash_ = std::max(sunFlash_, 0.4f + 0.6f * p.s);
            }
            passes_.erase(std::remove_if(passes_.begin(), passes_.end(), [&](const Pass& p) { return t > p.T + 0.3; }), passes_.end());
            sunFlash_ *= std::pow(0.03f, fdt);
        }
        // grid waves: each reaches the camera exactly on its beat
        ripples_.clear();
        for (const auto& p : passes_) {
            float z = kPassZ + kRollSpeed * float(p.T - t);
            if (z > 0.3f && z < kFar) ripples_.push_back({z, (0.25f + 0.55f * p.s) * (p.tone < 0.4f ? 1.f : 0.6f)});
        }
        const float horizon = h_ * 0.58f, cx = w_ * 0.5f, F = h_ * 0.95f;
        auto lift = [&](float z) {  // grid height at depth z: beat waves + bass bounce
            float hgt = 0.06f * a.bass * std::sin(z * 0.9f - ft * 6.f);
            for (const auto& r : ripples_) {
                float d = (z - r.z) / 1.2f;
                hgt += r.strength * std::exp(-d * d);
            }
            return hgt;
        };
        auto depthOf = [](float z) { return std::clamp(1.f - 3.f / z, -0.85f, 1.f); };
        auto screenY = [&](float z) { return horizon + F * (kCamH - lift(z)) / z; };

        // --- sky, sun, floor (per pixel)
        Rgb skyTop = Rgb{6, 2, 18} + pal(0.62f) * 0.04f, skyHz = pal(0.02f) * 0.45f + Rgb{24, 2, 30};
        Rgb sunTop = pal(0.18f), sunBot = pal(0.0f);
        const float sunR = h_ * 0.21f * (1.f + 0.03f * a.bass + 0.04f * sunFlash_);
        const float sunY = horizon - h_ * 0.13f, sunX = cx + v.shift(0.9f);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &c.px[size_t(y) * w_];
                if (y >= horizon) {  // floor
                    float k = (y - horizon) / (h_ - horizon);
                    Rgb fl = Rgb{8, 2, 18} * (1 - k) + Rgb{2, 0, 6} * k + pal(0.02f) * (0.18f * std::exp(-k * 12.f));
                    Pixel p = pack(fl);
                    for (int x = 0; x < w_; ++x) out[x] = p;
                    continue;
                }
                float k = float(y) / horizon;
                Rgb sky = skyTop * (1 - k * k) + skyHz * (k * k);
                float dy = y - sunY, rel = dy / sunR;  // -1 top … +1 bottom of the sun
                for (int x = 0; x < w_; ++x) {
                    Rgb col = sky;
                    float dx = x - sunX;
                    float d = std::sqrt(dx * dx + dy * dy);
                    if (d < sunR) {
                        // stripes cut into the lower half, widening towards the horizon
                        bool gap = false;
                        if (rel > 0.05f) {
                            float ph = std::fmod(rel * 8.f + ft * 0.6f, 1.f);
                            gap = ph < 0.12f + rel * 0.35f;
                        }
                        if (!gap) {
                            float g = (rel + 1) * 0.5f;
                            Rgb s = sunTop * (1 - g) + sunBot * g;
                            float edge = 1.f - smoothstep(sunR - 2.f * u_, sunR, d);
                            col = col * (1 - edge) + s * (1.25f * edge);
                        }
                    } else {
                        col = col + sunBot * (0.35f * std::exp(-(d - sunR) / (h_ * 0.08f)) * (0.8f + 0.8f * sunFlash_));
                    }
                    out[x] = pack(col);
                }
            }
        });
        for (const auto& s : stars_) {
            float tw = 0.5f + 0.5f * std::sin(ft * 2.f + s.ph);
            c.splat(s.x + v.shift(1.f), s.y, 1.4f * u_, Rgb{230, 220, 255} * (0.35f + 0.5f * tw) * (1.f - s.y / (h_ * 0.42f)));
        }

        // --- neon mountains: two ridges, the crests dance with the spectrum
        for (int layer = 0; layer < 2; ++layer) {
            const int N = 64;
            float depth = layer == 0 ? 0.75f : 0.55f, sh = v.shift(depth);
            float amp = h_ * (layer == 0 ? 0.13f : 0.08f);
            std::vector<float> pts;
            pts.reserve(size_t(N + 3) * 2);
            for (int i = 0; i <= N; ++i) {
                float fx = float(i) / N;
                float center = 1.f - 0.75f * std::exp(-std::pow((fx - 0.5f) / 0.18f, 2.f));  // valley for the sun
                float m = mount_.at(fx * 60.f + layer * 97.f, 10.f + layer * 40.f);
                float b = band_at(a, fx + 0.5f);
                float hgt = amp * center * (0.35f + 0.9f * m + 0.6f * b);
                pts.push_back(fx * w_ + sh);
                pts.push_back(horizon - hgt);
            }
            std::vector<float> poly = pts;
            poly.push_back(w_ + 50.f + sh); poly.push_back(horizon + 1);
            poly.push_back(-50.f + sh); poly.push_back(horizon + 1);
            c.fill_poly(poly.data(), int(poly.size() / 2), layer == 0 ? Rgb{14, 4, 30} : Rgb{8, 2, 20});
            Rgb edge = pal(0.5f + layer * 0.1f) * (0.7f + 0.6f * a.mid);
            for (int i = 1; i <= N; ++i)
                c.line(pts[size_t(i - 1) * 2], pts[size_t(i - 1) * 2 + 1], pts[size_t(i) * 2], pts[size_t(i) * 2 + 1], 1.6f * u_, edge);
            for (int i = 0; i <= N; i += 4)  // low-poly wireframe hints
                c.line(pts[size_t(i) * 2], pts[size_t(i) * 2 + 1], pts[size_t(i) * 2] + (i % 8 ? 1 : -1) * w_ / N * 2.f,
                       horizon, 1.f * u_, edge * 0.25f);
        }
        c.line(0, horizon, float(w_), horizon, 2.f * u_, pal(0.02f) * (1.0f + 0.6f * a.beat_env));

        // --- the grid
        Rgb gridCol = pal(0.55f) * (1.4f + 0.8f * a.bass);
        float frac = scroll_ - std::floor(scroll_);
        for (int i = 1; i < int(kFar); ++i) {  // horizontal lines rolling towards the viewer
            float z = i - frac;
            if (z < 0.35f) continue;
            float y = screenY(z);
            if (y > h_ + 5) continue;
            float fade = std::exp(-z / 7.f);
            float sh = v.shift(depthOf(z));
            c.line(0 + sh, y, float(w_) + sh, y, (0.8f + 2.2f / z) * u_, gridCol * fade);
        }
        for (int k = -24; k <= 24; ++k) {  // lines towards the vanishing point
            float px = 0, py = 0;
            bool have = false;
            for (int s = 0; s <= 30; ++s) {
                float z = 0.45f * std::pow(kFar / 0.45f, float(s) / 30.f);
                float x = cx + F * k * 1.f / z + v.shift(depthOf(z));
                float y = screenY(z);
                float fade = std::exp(-z / 9.f);
                if (have) c.line(px, py, x, y, (0.8f + 1.6f / z) * u_, gridCol * fade);
                px = x; py = y; have = true;
            }
        }

        // --- neon arches over the road: they come out of the distance and pass overhead on the beat;
        //     a held bass: a row of arches (a light tunnel)
        for (const auto& p : passes_) {
            int n = p.len > 0.5f ? 1 + int(std::min(p.len, 0.9f) / 0.15f) : 1;
            Rgb col = pal(p.tone < 0.4f ? 0.02f : 0.55f) * (1.1f + 0.8f * p.s);
            for (int k = 0; k < n; ++k) {
                float z = kPassZ + kRollSpeed * (float(p.T - t) + k * 0.15f);
                if (z < 0.5f || z > kFar * 0.8f) continue;
                float fade = std::min(1.f, (kFar * 0.8f - z) / 8.f) * (k ? 0.45f : 1.f) * (0.35f + 0.65f * std::exp(-z / 10.f));
                float sh = v.shift(depthOf(z));
                float half = 2.2f, top = 2.6f;  // arch: two posts and a roof over the road
                float yb = screenY(z), yt = horizon + F * (kCamH - top) / z;
                float xl = cx - F * half / z + sh, xr = cx + F * half / z + sh;
                float wdt = (1.f + 4.f / z) * u_;
                Rgb glow = col * (0.25f * fade), core = (col * 0.6f + Rgb{255, 255, 255} * 0.4f) * fade;
                for (int pass = 0; pass < 2; ++pass) {
                    float wd = pass ? std::min(wdt, 5.f * u_) : std::min(wdt * 4.f, 14.f * u_);
                    Rgb cc = pass ? core : glow;
                    c.line(xl, yb, xl, yt, wd, cc);
                    c.line(xr, yb, xr, yt, wd, cc);
                    c.line(xl, yt, cx + sh, yt - F * 0.6f / z, wd, cc);  // pointed roof, like a neon pyramid
                    c.line(cx + sh, yt - F * 0.6f / z, xr, yt, wd, cc);
                }
            }
        }

        // --- palm silhouettes in the foreground
        for (int side = 0; side < 2; ++side) {
            float bx = side ? w_ * 0.9f : w_ * 0.1f, by = float(h_);
            float sh = v.shift(-0.35f);
            float lean = (side ? -1.f : 1.f) * w_ * 0.04f + std::sin(sway_ * 0.8f + side) * w_ * 0.006f;
            float tx = bx + lean, ty = h_ * 0.42f;
            Rgb dark{6, 1, 12};
            for (int pass = 0; pass < 2; ++pass) {  // neon rim first, then the black silhouette
            Rgb pc = pass == 0 ? pal(0.02f) * 0.35f : dark;
            float extra = pass == 0 ? 2.5f * u_ : 0.f;
            for (int s = 0; s < 12; ++s) {  // curved trunk
                float a0 = float(s) / 12, a1 = float(s + 1) / 12;
                float x0 = bx + (tx - bx) * a0 + std::sin(a0 * 3.f) * lean * 0.4f, y0 = by + (ty - by) * a0;
                float x1 = bx + (tx - bx) * a1 + std::sin(a1 * 3.f) * lean * 0.4f, y1 = by + (ty - by) * a1;
                c.line(x0 + sh, y0, x1 + sh, y1, (9.f - 5.f * a0) * u_ + extra, pc);
            }
            for (int f = 0; f < 7; ++f) {  // fronds
                float ang = -kTau * 0.5f + (f + 0.5f) / 7.f * kTau * 0.5f + std::sin(sway_ + f) * 0.06f;
                float len = h_ * (0.13f + 0.04f * std::sin(f * 2.3f));
                float px = tx, py = ty;
                for (int s = 1; s <= 10; ++s) {
                    float q = float(s) / 10;
                    float x = tx + std::cos(ang) * len * q;
                    float y = ty + std::sin(ang) * len * q + len * 0.55f * q * q;  // droop
                    c.line(px + sh, py, x + sh, y, (5.f - 3.5f * q) * u_ + extra, pc);
                    px = x; py = y;
                }
            }
            }
        }
    }
};

}  // namespace

std::unique_ptr<Effect> make_fire() { return std::make_unique<Fire>(); }
std::unique_ptr<Effect> make_blackhole() { return std::make_unique<BlackHole>(); }
std::unique_ptr<Effect> make_synthwave() { return std::make_unique<Synthwave>(); }

}  // namespace visualtv::viz::fx
