// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "viz/effects.hpp"
#include "viz/fxutil.hpp"
#include "viz/plugin_effects.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <cmath>
#include <random>

namespace visualtv::viz {

namespace {

using namespace fx;

// ------------------------------------------------------------------ Tunnel ---
// Classic demoscene texture tunnel via per-pixel lookup tables. The LUT is twice the
// screen size so the vanishing point can wander around without recomputation.
class Tunnel : public Effect {
    int w_ = 0, h_ = 0, W_ = 0;
    std::vector<uint8_t> u_, v_, shade_;
    float tex_[256][256];
    float z_ = 0, rot_ = 0, hue_ = 0, pass_ = 0;
    // light gates that fly towards the camera and pass it exactly on a beat
    struct Gate { double T, key; float s, tone, len; };
    fx::BeatPlanner planner_;
    std::vector<Gate> gates_;
    static constexpr float kGateFlight = 1.6f;

public:
    Tunnel() {
        for (int v = 0; v < 256; ++v)
            for (int u = 0; u < 256; ++u) {
                float ring = std::exp(-std::pow(float((u % 32) - 16), 2.f) / 6.f);       // rings along depth
                float rib = std::exp(-std::pow(float((v % 16) - 8), 2.f) / 3.f) * 0.55f;  // ribs along angle
                float grid = 0.12f + 0.08f * float(((u >> 4) ^ (v >> 3)) & 1);
                tex_[v][u] = std::min(1.f, ring + rib + grid);
            }
    }
    void resize(int w, int h) override {
        w_ = w; h_ = h; W_ = 2 * w;
        size_t n = size_t(2 * w) * size_t(2 * h);
        u_.resize(n); v_.resize(n); shade_.resize(n);
        for (int y = 0; y < 2 * h; ++y)
            for (int x = 0; x < 2 * w; ++x) {
                float dx = float(x - w), dy = float(y - h);
                float d = std::sqrt(dx * dx + dy * dy) + 0.5f;
                size_t i = size_t(y) * W_ + x;
                u_[i] = uint8_t(int(32.f * 256.f / (d / h * 256.f) * 8.f) & 255);
                v_[i] = uint8_t(int((std::atan2(dy, dx) / kTau + 0.5f) * 256.f * 2.f) & 255);
                shade_[i] = uint8_t(std::clamp(d / (h * 0.75f), 0.f, 1.f) * 255.f);
            }
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        if (v.primary && dt > 0) {
            planner_.plan(a, t, kGateFlight, [&](double T, float s, float len, float tone, double key) { gates_.push_back({T, key, s, tone, len}); });
            for (auto& g : gates_) {
                int i = fx::BeatPlanner::find(a, g.key);
                if (i >= 0) g.len = std::max(g.len, a.upcoming_len[i]);
                if (g.T <= t && g.T > t - dt) pass_ = std::max(pass_, 0.4f + 0.6f * g.s);
            }
            gates_.erase(std::remove_if(gates_.begin(), gates_.end(), [&](const Gate& g) { return t > g.T + g.len + 0.1; }), gates_.end());
            pass_ *= float(std::pow(0.02, dt));
        }
        const float tempo = std::clamp(planner_.bpm() / 120.f, 0.7f, 1.5f);
        z_ += float(dt) * (45.f + a.bass * 260.f + a.beat_env * 120.f) * tempo * (1.f + 1.6f * a.tension);  // faster towards the drop
        rot_ += float(dt) * (8.f + (a.mid - 0.3f) * 60.f);
        hue_ += float(dt) * (0.03f + a.treble * 0.15f);
        int ox = int(w_ * 0.5f + w_ * 0.28f * std::sin(t * 0.37) + w_ * 0.08f * std::sin(t * 1.3));
        int oy = int(h_ * 0.5f + h_ * 0.28f * std::sin(t * 0.51 + 1.0));
        ox = std::clamp(ox, 0, w_);
        oy = std::clamp(oy, 0, h_);
        int zs = int(z_) & 255, rs = int(rot_) & 255;
        float flash = 1.f + a.beat_env * 0.7f * (0.5f + a.beat_strength) + pass_;
        float bandv[256];
        for (int i = 0; i < 256; ++i) bandv[i] = 0.45f + 1.3f * band_at(a, i / 256.f);
        int hs = int(hue_ * 256.f);
        int shiftOf[256];  // depth from the "shade" LUT: vanishing point far behind, walls in front
        for (int i = 0; i < 256; ++i) shiftOf[i] = int(std::lround(v.shift(1.f - 1.6f * i / 255.f)));
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                size_t row = size_t(y + oy) * W_;
                Pixel* out = &c.px[size_t(y) * w_];
                for (int x = 0; x < w_; ++x) {
                    int sx = ox + x;
                    if (v.sep != 0) sx = std::clamp(sx - shiftOf[shade_[row + size_t(sx)]], 0, W_ - 1);
                    size_t li = row + size_t(sx);
                    int tu = (u_[li] + zs) & 255, tv = (v_[li] + rs) & 255;
                    float b = tex_[tv][tu] * bandv[v_[li]] * (shade_[li] / 255.f) * flash;
                    const Rgb& col = pal.at(tu + (tv >> 1) + hs);
                    out[x] = pack(col.r * b, col.g * b, col.b * b);
                }
            }
        });
        // gates: grow from the vanishing point and leave the screen exactly on their beat;
        // a held bass becomes a row of gates (a tunnel of light)
        const float vpx = float(w_ - ox), vpy = float(h_ - oy);
        const float rpass = std::hypot(float(w_), float(h_)) * 0.55f, u = h_ / 1080.f;
        for (const auto& g : gates_) {
            int n = std::clamp(int(g.len / 0.07f) + 1, 1, 30);
            for (int k = 0; k < n; ++k) {
                float tau = float(g.T - t) + k * 0.07f;
                if (tau < -0.03f || tau > kGateFlight) continue;
                float r = rpass / (1.f + 21.f * std::max(0.f, tau));
                float near = r / rpass;
                float gx = vpx + (w_ * 0.5f - vpx) * near, gy = vpy + (h_ * 0.5f - vpy) * near;
                float sh = v.shift(std::clamp(1.f - 1.8f * near, -0.8f, 1.f));
                float fadeIn = std::min(1.f, (kGateFlight - tau) * 3.f);
                Rgb col = pal(hue_ + g.tone * 0.5f + 0.25f) * ((0.5f + 0.8f * g.s) * fadeIn * (k ? 0.6f : 1.f));
                float thick = std::min(6.f * u + 1.f, std::max(1.2f, r * (g.tone < 0.4f ? 0.03f : 0.012f)));
                c.circle(gx + sh, gy, r, thick * 2.5f, col * 0.35f);
                c.circle(gx + sh, gy, r, thick, col * 0.6f + Rgb{255, 255, 255} * (0.5f + 0.4f * near) * fadeIn);
            }
        }
    }
};

// --------------------------------------------------------------- Fireworks ---
// Night sky (gradient, twinkling stars, moon, drifting haze lit by the explosions),
// rockets launched by beats, and a skyline whose windows switch on and off over time.
class Fireworks : public Effect {
    struct P {
        float x, y, vx, vy, life, max, size;
        Rgb col;
        bool rocket;
        int kind;  // -1 flash, 0 peony, 1 ring, 2 willow, 3 crackle
        float z;   // stereo depth (-1 in front … +1 behind)
        double boom = -1;  // rockets timed to a beat: explode exactly at this time
        float tone = 0.5f; // rockets: sound of their beat (0 deep … 1 bright) → kind of shell
        double key = -1;   // rockets: their beat in the look-ahead (for the held-bass length)
    };
    struct Planned { double launch, boom; float strength, apex, tone; double key; };
    struct Window {
        int x, y, w, h;
        bool on;
        float timer, level;
        Rgb col;
        bool tv;  // flickering blue TV light
    };
    struct Building {
        int x0, x1, top;
        float shade;
        bool antenna;
        float blink;  // phase offset of the red aircraft light
    };
    struct Star { float x, y, phase, speed, size; };

    std::vector<P> ps_;
    std::vector<Building> bld_;
    std::vector<Window> win_;
    std::vector<Star> stars_;
    std::vector<Rgb> skyRow_;
    NoiseTex haze_;
    Canvas trails_[2];  // per eye
    Rgb ambient_{};
    int w_ = 0, h_ = 0;
    float u_ = 1;
    double last_launch_ = 0;
    std::vector<Planned> planned_;   // rockets waiting for their launch time
    fx::BeatPlanner planner_;        // coming beats (predicted from the tempo for live sources)
    static constexpr float kRocketG = 0.9f;  // rocket gravity in screen heights / s^2

    // Rocket that reaches its apex (and explodes) exactly at `boom`.
    void launch_timed(const Palette& pal, const Planned& pl, double now) {
        const float strength = pl.strength;
        const double boom = pl.boom;
        launch(pal, strength);
        P& r = ps_.back();
        r.tone = pl.tone;
        r.key = pl.key;
        float tf = float(std::max(0.2, boom - now));
        r.vy = -kRocketG * h_ * tf;  // apex after tf seconds
        r.boom = boom;
    }
    // Plan rockets for the beats that are coming: deep beats → big shells, bright ones → several small
    // crackling ones. With little look-ahead (live sources) the planner predicts the beat from the tempo.
    void plan_beats(const Analysis& a, double t) {
        planner_.plan(a, t, 1.45, [&](double T, float s, float, float tone, double key) {
            const bool bright = tone > 0.6f;
            int n = 1 + int(s * 2.f) + (bright ? 1 : 0);
            for (int k = 0; k < n; ++k) {
                float st = bright && k > 0 ? s * 0.5f : s;
                // desired apex height → flight time; the strongest beats fly highest, small shells lower
                float apexY = h_ * (bright ? frand(0.22f, 0.5f) : frand(0.12f, 0.40f)) * (1.1f - 0.3f * st);
                double tf = std::sqrt(2.0 * (h_ - apexY) / (kRocketG * h_));
                double avail = T - t - 0.03;
                if (tf > avail) {  // seen late: fly lower, but still burst on the beat
                    tf = std::max(0.25, avail);
                    apexY = h_ - 0.5f * kRocketG * h_ * float(tf * tf);
                }
                planned_.push_back({T - tf, T, st, apexY, tone, key});
            }
        });
    }

    void launch(const Palette& pal, float strength) {
        P r{};
        r.x = frand(w_ * 0.12f, w_ * 0.88f);
        r.y = float(h_);
        float apex = h_ * frand(0.12f, 0.40f) * (1.1f - 0.3f * strength);  // stronger beats fly higher
        r.vy = -std::sqrt(2.f * kRocketG * h_ * (h_ - apex));
        r.vx = frand(-0.06f, 0.06f) * h_;
        r.life = 10;
        r.size = 2.2f * u_;
        r.col = pal(frand());
        r.rocket = true;
        r.kind = frand() < 0.2f ? 1 : frand() < 0.25f ? 2 : 0;
        r.max = 1.f + strength;  // rockets: max - 1 = explosion strength
        r.z = frand(-0.45f, 0.75f);
        ps_.push_back(r);
    }
    void explode(const P& r, const Palette& pal, const Analysis& a) {
        float strength = r.max - 1.f;
        // the shell follows the sound of its beat: a held bass burns down as a long willow, deep beats
        // become big golden chrysanthemums, bright ones small crackling shells
        int kind = r.kind;
        float held = 0;
        if (r.key >= 0) {
            int i = fx::BeatPlanner::find(a, r.key);
            if (i >= 0) held = a.upcoming_len[i];
        }
        float sizeK = 1.f, lifeK = 1.f;
        bool gold = false;
        if (held > 0.45f) { kind = 2; lifeK = std::min(2.f, 0.8f + held * 0.6f); gold = frand() < 0.6f; }
        else if (r.boom > 0 && r.tone < 0.3f) { kind = frand() < 0.25f ? 1 : 0; sizeK = 1.2f; gold = frand() < 0.4f; }
        else if (r.boom > 0 && r.tone > 0.6f) { kind = 3; sizeK = 0.6f; }
        int n = int((110 + strength * 190) * (kind == 3 ? 0.6f : sizeK));
        float base = frand();
        float speed = h_ * (0.22f + strength * 0.22f) * sizeK;
        Rgb main = gold ? Rgb{255, 185, 80} : pal(base);
        for (int i = 0; i < n; ++i) {
            P s{};
            s.x = r.x; s.y = r.y;
            float ang = frand(0, kTau);
            float sp = kind == 1 ? speed : speed * std::sqrt(frand(0.05f, 1.f));
            s.vx = std::cos(ang) * sp + r.vx * 0.3f;
            s.vy = std::sin(ang) * sp + r.vy * 0.2f;
            s.life = s.max = (kind == 2 ? frand(2.2f, 3.2f) : kind == 3 ? frand(0.8f, 1.3f) : frand(1.1f, 2.0f)) * lifeK;
            s.size = (kind == 2 ? 1.6f : kind == 3 ? 1.4f : 2.2f) * u_ * frand(0.7f, 1.2f);
            s.col = gold ? Rgb{255, frand(150, 210), frand(50, 110)} : pal(base + frand(-0.06f, 0.06f));
            s.kind = kind;
            s.rocket = false;
            s.z = r.z;
            ps_.push_back(s);
        }
        P f{};
        f.x = r.x; f.y = r.y; f.life = f.max = 0.25f; f.size = 60 * u_ * (0.6f + strength) * sizeK;
        f.col = Rgb{255, 240, 220}; f.kind = -1; f.z = r.z;
        ps_.push_back(f);
        // the whole sky picks up the colour of the burst
        ambient_ = ambient_ + main * (0.18f + 0.25f * strength);
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        ps_.clear();
        trails_[0].resize(w, h);
        trails_[1].resize(w, h);
        haze_ = NoiseTex::make(256, 5, 7);
        skyRow_.resize(size_t(h));
        for (int y = 0; y < h; ++y) {
            float k = float(y) / h;  // 0 top … 1 bottom
            Rgb top{3, 4, 16}, mid{14, 12, 42}, horizon{48, 26, 62};
            skyRow_[size_t(y)] = k < 0.6f ? top * (1 - k / 0.6f) + mid * (k / 0.6f)
                                          : mid * (1 - (k - 0.6f) / 0.4f) + horizon * ((k - 0.6f) / 0.4f);
        }
        stars_.clear();
        for (int i = 0; i < 260; ++i)
            stars_.push_back({frand(0, float(w)), frand(0, h * 0.7f), frand(0, kTau), frand(0.5f, 3.f), frand(0.6f, 1.6f) * u_});
        // skyline: buildings with window grids
        bld_.clear();
        win_.clear();
        int x = 0;
        while (x < w) {
            Building b{};
            int bw = int(frand(60, 170) * u_);
            b.x0 = x;
            b.x1 = std::min(w, x + bw);
            b.top = h - int(frand(0.07f, 0.26f) * h);
            b.shade = frand(0.7f, 1.2f);
            b.antenna = frand() < 0.3f;
            b.blink = frand(0, 1);
            bld_.push_back(b);
            int cw = std::max(4, int(16 * u_)), ch = std::max(5, int(20 * u_));
            int ww = std::max(2, int(8 * u_)), wh = std::max(3, int(10 * u_));
            for (int wy = b.top + ch / 2; wy + wh < h - int(6 * u_); wy += ch)
                for (int wx = b.x0 + cw / 2; wx + ww < b.x1 - cw / 3; wx += cw) {
                    Window win{};
                    win.x = wx; win.y = wy; win.w = ww; win.h = wh;
                    win.on = frand() < 0.35f;
                    win.level = win.on ? 1.f : 0.f;
                    win.timer = frand(1.f, 25.f);
                    win.tv = frand() < 0.08f;
                    float warm = frand();
                    win.col = win.tv ? Rgb{120, 160, 255} : warm < 0.7f ? Rgb{255, 196, 110} : Rgb{255, 235, 190};
                    win_.push_back(win);
                }
            x = b.x1 + int(frand(0, 14) * u_);
        }
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ff = v.fdt * 30.f;
        Canvas& trails = trails_[v.index];
        trails.fade(std::pow(0.86f, ff), std::pow(0.85f, ff), std::pow(0.88f, ff));
        if (v.primary && dt > 0) {
            // explosions land on the beat: rockets start early enough to reach their apex in time
            plan_beats(a, t);
            for (auto it = planned_.begin(); it != planned_.end();) {
                if (it->launch <= t) {
                    launch_timed(pal, *it, t);
                    last_launch_ = t;
                    it = planned_.erase(it);
                } else ++it;
            }
            if (planned_.empty() && t - last_launch_ > 1.8) {  // keep the sky alive in quiet parts
                launch(pal, 0.2f);
                last_launch_ = t;
            }
        }

        // --- particles into the trail layer --------------------------------
        const float g = h_ * 0.32f;
        const float drag = std::pow(0.985f, fdt * 60.f);
        std::vector<P> born;
        for (auto& p : ps_) {
            p.life -= fdt;
            if (p.kind == -1) {
                float k = std::max(0.f, p.life / p.max);
                trails.splat(p.x + v.shift(p.z), p.y, p.size * (1.5f - k), p.col * (0.35f * k));
                continue;
            }
            if (p.rocket) {
                p.vy += kRocketG * h_ * fdt;
                p.x += p.vx * fdt;
                p.y += p.vy * fdt;
                float zs = v.shift(p.z);
                trails.splat(p.x + zs, p.y, p.size, Rgb{255, 200, 120} * 0.9f);
                trails.splat(p.x + zs + frand(-2, 2) * u_, p.y + frand(4, 14) * u_, p.size * 0.7f, Rgb{255, 120, 40} * 0.5f);
                if (v.primary && (p.boom > 0 ? t >= p.boom - 0.5 * fdt : p.vy >= 0)) {  // beat time (timed) or apex
                    born.push_back(p);
                    p.life = 0;
                }
                continue;
            }
            float gk = p.kind == 2 ? 1.6f : p.kind == 3 ? 0.7f : 1.f;
            p.vx *= drag;
            p.vy = p.vy * drag + g * gk * fdt;
            p.x += p.vx * fdt;
            p.y += p.vy * fdt;
            float k = std::max(0.f, p.life / p.max);
            if (p.kind == 3 && k < 0.45f) {  // crackle: the stars burst into white flickering sparks
                if (frand() < 0.35f) trails.splat(p.x + v.shift(p.z), p.y, p.size * frand(1.f, 2.4f), Rgb{255, 250, 235} * frand(1.2f, 2.4f));
                continue;
            }
            float tw = k < 0.3f ? (frand() < 0.5f ? 1.4f : 0.2f) : 1.f;
            float br = (0.4f + 1.2f * k) * tw * (1.0f + a.treble * 0.6f);
            trails.splat(p.x + v.shift(p.z), p.y, std::max(1.6f, p.size * (0.7f + 0.5f * k)), p.col * br);
        }
        for (auto& r : born) explode(r, pal, a);
        ps_.erase(std::remove_if(ps_.begin(), ps_.end(), [&](const P& p) { return p.life <= 0 || p.y > h_ * 1.1f; }), ps_.end());

        ambient_ = ambient_ * std::pow(0.12f, fdt);
        ambient_.r = std::min(ambient_.r, 140.f);
        ambient_.g = std::min(ambient_.g, 140.f);
        ambient_.b = std::min(ambient_.b, 140.f);

        // --- sky + haze lit by the explosions + trail layer ----------------
        const float hs = 256.f / (h_ * 0.9f);
        const float drift = float(t) * 6.f;
        const float hazeShift = v.shift(0.85f);  // the sky is far behind the screen
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                const Rgb& sky = skyRow_[size_t(y)];
                float vy = float(y) / h_;
                float band = smoothstep(0.05f, 0.35f, vy) * (1 - smoothstep(0.55f, 0.85f, vy));  // haze layer height
                float light = 0.35f + 0.65f * (1 - vy);
                Pixel* out = &c.px[size_t(y) * w_];
                const Pixel* tr = &trails.px[size_t(y) * w_];
                for (int x = 0; x < w_; ++x) {
                    float n = haze_.at((x - hazeShift) * hs * 0.6f + drift, y * hs * 1.8f);
                    float hz = smoothstep(0.45f, 0.9f, n) * band;
                    Rgb base = sky + Rgb{22, 18, 40} * hz + ambient_ * (light * (0.25f + 1.6f * hz));
                    Rgb l = unpack(tr[x]);
                    out[x] = pack(base.r + l.r, base.g + l.g, base.b + l.b);
                }
            }
        });

        // stars and moon (washed out a bit while the sky is lit)
        float wash = 1.f - std::min(0.7f, (ambient_.r + ambient_.g + ambient_.b) / 300.f);
        for (auto& s : stars_) {
            float tw = 0.5f + 0.5f * std::sin(float(t) * s.speed + s.phase);
            c.splat(s.x + v.shift(1.f), s.y, s.size * (1.f + tw * 0.6f), Rgb{200, 210, 255} * (0.35f + 0.65f * tw) * wash);
        }
        float mx = w_ * 0.82f + v.shift(1.f), my = h_ * 0.16f, mr = h_ * 0.045f;
        c.splat(mx, my, mr * 4.5f, Rgb{60, 60, 80} * 0.5f);
        c.splat(mx, my, mr * 1.25f, Rgb{255, 250, 225} * 2.2f);
        c.splat(mx + mr * 0.35f, my - mr * 0.15f, mr * 0.3f, Rgb{-40, -40, -30});  // crater hint

        // --- skyline ------------------------------------------------------------
        int beatToggles = (v.primary && a.beat) ? 1 + int(a.beat_strength * 4) : 0;
        const int bs = int(std::lround(v.shift(-0.3f)));  // the skyline stands in front of the screen
        for (int i = 0; i < beatToggles && !win_.empty(); ++i) {
            auto& wv = win_[size_t(frand(0, float(win_.size() - 1)))];
            wv.on = !wv.on;
            wv.timer = frand(2.f, 20.f);
        }
        for (auto& b : bld_) {
            Rgb col = Rgb{10, 9, 20} * b.shade + ambient_ * 0.10f;
            int x0 = (b.x0 == 0 ? -64 : b.x0) + bs, x1 = (b.x1 >= w_ ? w_ + 64 : b.x1) + bs;
            c.fill_rect(x0, b.top, x1, h_, col);
            c.fill_rect(x0, b.top, x1, b.top + std::max(1, int(2 * u_)), col + Rgb{25, 20, 40} + ambient_ * 0.3f);  // roof edge
            if (b.antenna) {
                float ax = (b.x0 + b.x1) * 0.5f + bs, ah = 40 * u_;
                c.line(ax, float(b.top), ax, b.top - ah, 1.2f * u_, Rgb{40, 40, 60});
                bool lit = std::fmod(float(t) + b.blink, 1.6f) < 0.25f || a.beat_env > 0.7f;
                if (lit) c.splat(ax, b.top - ah, 6 * u_, Rgb{255, 40, 40} * 1.6f);
            }
        }
        for (auto& wv : win_) {
            wv.timer -= fdt;
            if (wv.timer <= 0) {
                wv.on = !wv.on;
                wv.timer = wv.on ? frand(4.f, 30.f) : frand(3.f, 25.f);
            }
            float target = wv.on ? 1.f : 0.f;
            wv.level += (target - wv.level) * std::min(1.f, fdt * 5.f);
            if (wv.level < 0.02f) continue;
            float k = wv.level;
            if (wv.tv) k *= 0.55f + 0.45f * std::sin(float(t) * 13.f + wv.x) * (0.5f + a.mid);
            c.fill_rect(wv.x + bs, wv.y, wv.x + wv.w + bs, wv.y + wv.h, wv.col * (0.75f * k));
        }
    }
};

// ---------------------------------------------------------------- Neon ring ---
class NeonRing : public Effect {
    int w_ = 0, h_ = 0;
    float spin_ = 0;

public:
    void resize(int w, int h) override { w_ = w; h_ = h; }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        float zoom = 0.985f - a.bass * 0.025f - a.beat_env * 0.02f;
        c.feedback(zoom, 0.004f + a.mid * 0.01f, std::pow(0.86f, v.fdt * 30.f));
        spin_ += float(dt) * (0.1f + a.mid * 0.6f);
        const float cx = w_ * 0.5f, cy = h_ * 0.5f, u = h_ / 1080.f;
        float r0 = h_ * (0.17f + a.bass * 0.06f + a.beat_env * 0.035f);
        const int n = 96;
        for (int i = 0; i < n; ++i) {
            float x = float(i) / n;
            float bv = band_at(a, x);
            float ang = spin_ + x * kTau;
            float ca = std::cos(ang), sa = std::sin(ang);
            float len = h_ * (0.02f + 0.30f * bv);
            Rgb col = pal(x + float(t) * 0.05f) * (0.45f + 0.9f * bv);
            float s0 = v.shift(-0.1f), s1 = v.shift(-0.2f - 0.8f * bv);  // loud bars reach out of the screen
            c.line(cx + ca * r0 + s0, cy + sa * r0, cx + ca * (r0 + len) + s1, cy + sa * (r0 + len), 3.2f * u, col);
        }
        // oscilloscope circle inside
        float px0 = 0, py0 = 0;
        const int m = 180;
        for (int i = 0; i <= m; ++i) {
            float ang = -spin_ * 1.5f + kTau * i / m;
            float s = a.wave_l[(i * (Analysis::kWave - 1) / m)];
            float rr = r0 * (0.72f + 0.22f * s);
            float px1 = cx + std::cos(ang) * rr + v.shift(-0.1f), py1 = cy + std::sin(ang) * rr;
            if (i) c.line(px0, py0, px1, py1, 2.f * u, pal(0.5f + float(t) * 0.05f) * 0.9f);
            px0 = px1; py0 = py1;
        }
        c.splat(cx + v.shift(0.4f), cy, r0 * 0.55f, pal(float(t) * 0.05f + 0.25f) * (0.15f + 0.5f * a.beat_env));
    }
};

// ------------------------------------------------------------------ Plasma ---
class Plasma : public Effect {
    int w_ = 0, h_ = 0, sw_ = 0, sh_ = 0, RW_ = 0;
    std::vector<uint16_t> radial_;
    std::vector<uint8_t> small_;
    float sinT_[1024];
    float p1_ = 0, p2_ = 0, p3_ = 0, p4_ = 0, hue_ = 0;

public:
    Plasma() {
        for (int i = 0; i < 1024; ++i) sinT_[i] = std::sin(i * kTau / 1024.f);
    }
    void resize(int w, int h) override {
        w_ = w; h_ = h; sw_ = (w + 1) / 2; sh_ = (h + 1) / 2; RW_ = sw_ * 2;
        radial_.resize(size_t(RW_) * size_t(sh_ * 2));
        for (int y = 0; y < sh_ * 2; ++y)
            for (int x = 0; x < RW_; ++x)
                radial_[size_t(y) * RW_ + x] = uint16_t(int(std::sqrt(float((x - sw_) * (x - sw_) + (y - sh_) * (y - sh_))) * 2048.f / sh_) & 1023);
        small_.resize(size_t(sw_) * sh_);
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        float e = 0.4f + a.level * 0.8f + a.beat_env * 0.8f;
        p1_ += float(dt) * 90 * e; p2_ += float(dt) * 70 * e; p3_ += float(dt) * 55 * e; p4_ -= float(dt) * 120 * e;
        hue_ += float(dt) * (20 + a.treble * 80) + a.beat_env * 2;
        int ox = int(sw_ * 0.5f + sw_ * 0.4f * std::sin(t * 0.3)), oy = int(sh_ * 0.5f + sh_ * 0.4f * std::cos(t * 0.23));
        const float k1 = 1024.f / sw_ * 3.1f, k2 = 1024.f / sh_ * 2.4f, k3 = 1024.f / (sw_ + sh_) * 4.0f;
        parallel_rows(sh_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y)
                for (int x = 0; x < sw_; ++x) {
                    float v = sinT_[int(x * k1 + p1_) & 1023] + sinT_[int(y * k2 + p2_) & 1023] +
                              sinT_[int((x + y) * k3 + p3_) & 1023] +
                              sinT_[(radial_[size_t(y + oy) * RW_ + x + ox] + int(p4_)) & 1023];
                    small_[size_t(y) * sw_ + x] = uint8_t(int((v + 4.f) * 64.f) & 255);
                }
        });
        float br = 0.35f + a.level * 0.35f + a.beat_env * 0.45f;
        int hs = int(hue_);
        // contrast curve: dark valleys between glowing ridges
        float ridge[256];
        for (int i = 0; i < 256; ++i) {
            float k = 0.5f + 0.5f * std::sin(i * kTau / 64.f);
            ridge[i] = 0.15f + 0.85f * k * k * k;
        }
        const int ps = int(std::lround(v.shift(0.7f)));
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                const uint8_t* srow = &small_[size_t(y / 2) * sw_];
                Pixel* out = &c.px[size_t(y) * w_];
                for (int x = 0; x < w_; ++x) {
                    uint8_t pv = srow[std::clamp(x - ps, 0, w_ - 1) / 2];
                    const Rgb& col = pal.at((pv >> 1) + hs);
                    float k = br * ridge[pv];
                    out[x] = pack(col.r * k, col.g * k, col.b * k);
                }
            }
        });
        // stereo oscilloscope lines
        float u = h_ / 1080.f;
        for (int ch = 0; ch < 2; ++ch) {
            const float* wv = ch ? a.wave_r : a.wave_l;
            float yc = h_ * (ch ? 0.62f : 0.38f);
            float px0 = 0, py0 = 0;
            for (int i = 0; i < Analysis::kWave; i += 4) {
                float px1 = float(i) / (Analysis::kWave - 1) * w_ + v.shift(-0.5f);
                float py1 = yc + wv[i] * h_ * 0.12f;
                if (i) c.line(px0, py0, px1, py1, 2.5f * u, Rgb{255, 255, 255} * (0.25f + 0.35f * a.level));
                px0 = px1; py0 = py1;
            }
        }
    }
};

// --------------------------------------------------------------- Hyperspace ---
class Hyperspace : public Effect {
    struct S { float x, y, z, hue; };
    std::vector<S> stars_;
    int w_ = 0, h_ = 0;
    float rot_ = 0, warp_ = 0;
    // bright streak bursts that rush past exactly on a beat
    struct Burst { double T; float s, tone, ang; std::vector<S> pts; };
    fx::BeatPlanner planner_;
    std::vector<Burst> bursts_;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h;
        stars_.resize(1600);
        for (auto& s : stars_) s = {frand(-1, 1), frand(-1, 1), frand(0.05f, 1), frand()};
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        c.fade(std::pow(0.55f, v.fdt * 30.f));
        if (v.primary && dt > 0) {
            planner_.plan(a, t, 1.5, [&](double T, float s, float, float tone, double) {
                Burst b{T, s, tone, frand(0, kTau), {}};
                int n = 6 + int(s * 10.f);
                for (int i = 0; i < n; ++i) {
                    float an = b.ang + frand(-0.9f, 0.9f) + (i % 2) * 3.1416f, r = frand(0.15f, 0.45f);
                    b.pts.push_back({std::cos(an) * r, std::sin(an) * r, 0.f, tone * 0.5f + frand(-0.05f, 0.05f)});
                }
                bursts_.push_back(std::move(b));
            });
            bursts_.erase(std::remove_if(bursts_.begin(), bursts_.end(), [&](const Burst& b) { return t > b.T + 0.1; }), bursts_.end());
            bool drop = false;
            for (int i = 0; i < a.drops_n; ++i) drop |= a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - dt < a.drop_impact[i];
            warp_ = std::max(warp_ * float(std::pow(0.25, dt)), drop ? 1.f : 0.f);
        }
        const float tempo = std::clamp(planner_.bpm() / 120.f, 0.7f, 1.5f);
        float speed = (0.18f + a.bass * 1.1f + a.beat_env * 1.6f * (0.5f + a.beat_strength)) * tempo * (1.f + 2.f * a.tension * a.tension) + 3.f * warp_;
        rot_ += float(dt) * (a.mid - 0.25f) * 0.8f;
        float cr = std::cos(rot_), sr = std::sin(rot_);
        const float cx = w_ * 0.5f, cy = h_ * 0.5f, f = h_ * 0.45f, u = h_ / 1080.f;
        if (warp_ > 0.02f) c.splat(cx + v.shift(1.f), cy, h_ * 0.8f, Rgb{200, 210, 255} * (0.25f * warp_));
        for (const auto& b : bursts_) {  // depth from the time left: at the beat they reach the camera
            for (const auto& p : b.pts) {
                // 1/z grows evenly in time: the balls grow steadily and leave the screen exactly on the beat
                const float zT = std::hypot(p.x, p.y) * 0.75f;
                auto zAt = [&](float tau) { return 1.f / (1.f / zT - (1.f / zT - 1.f) * std::min(1.f, tau / 1.5f)); };
                float tau = float(b.T - t);
                if (tau < 0 || tau > 1.5f) continue;
                float z = zAt(tau), zp = zAt(tau + 0.05f);
                float x = p.x * cr - p.y * sr, y = p.x * sr + p.y * cr;
                float sx = cx + x / z * f + v.shift(2.f * z - 1.f), sy = cy + y / z * f;
                float px = cx + x / zp * f + v.shift(2.f * zp - 1.f), py = cy + y / zp * f;
                float near = 1 - z;
                Rgb col = pal(p.hue + float(t) * 0.02f) * (0.4f + 1.2f * near * near * b.s) + Rgb{255, 255, 255} * (near * near * near * 0.9f);
                float wdt = (1.5f + 5.f * near * near) * u * (b.tone < 0.4f ? 1.4f : 0.8f);
                c.line(px, py, sx, sy, wdt * 3.f, col * 0.25f);  // glow: stands out from the star field
                c.line(px, py, sx, sy, wdt, col);
                // glowing head: the bursts are light balls that grow out of the star field
                Rgb hc = pal(p.hue + 0.5f) * 0.6f + Rgb{255, 255, 255} * 0.4f;
                c.splat(sx, sy, h_ * (0.006f + 0.045f * near * near), hc * (0.35f + 0.6f * near));
                c.splat(sx, sy, h_ * (0.002f + 0.012f * near * near), Rgb{255, 255, 255} * 1.5f);
            }
        }
        c.splat(cx + v.shift(1.f), cy, h_ * 0.35f, pal(float(t) * 0.03f) * (0.05f + 0.12f * a.mid));
        for (auto& s : stars_) {
            float zPrev = s.z;
            s.z -= speed * float(dt);
            if (s.z <= 0.02f) {
                if (v.primary) s = {frand(-1, 1), frand(-1, 1), 1.f, frand()};
                continue;
            }
            float x = s.x * cr - s.y * sr, y = s.x * sr + s.y * cr;
            float sx = cx + x / s.z * f + v.shift(2.f * s.z - 1.f), sy = cy + y / s.z * f;
            float zt = std::min(1.f, zPrev + speed * 0.04f);
            float px = cx + x / zt * f + v.shift(2.f * zt - 1.f), py = cy + y / zt * f;
            if (sx < -50 || sy < -50 || sx > w_ + 50 || sy > h_ + 50) {
                if (v.primary) s = {frand(-1, 1), frand(-1, 1), 1.f, frand()};
                continue;
            }
            float near = 1 - s.z;
            Rgb col = pal(s.hue + float(t) * 0.02f) * (0.25f + 0.9f * near * near) + Rgb{255, 255, 255} * (0.6f * near * near * near);
            c.line(px, py, sx, sy, (0.8f + 2.6f * near) * u, col);
        }
    }
};

// --------------------------------------------------------------- Dreamwave ---
// Milkdrop-like: zooming/rotating feedback + Lissajous figure + beat rings.
class Dreamwave : public Effect {
    int w_ = 0, h_ = 0;
    float ang_ = 0;

public:
    void resize(int w, int h) override { w_ = w; h_ = h; }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        float zoom = 0.965f - a.bass * 0.035f - a.beat_env * 0.02f;
        float rot = 0.012f * std::sin(t * 0.21) + (a.mid - 0.3f) * 0.012f;
        float swirl = 0.02f * std::sin(t * 0.13);
        float f = std::pow(0.955f, v.fdt * 30.f);
        c.feedback(zoom, rot, f, swirl, 0.0025f + a.treble * 0.004f, float(t));
        // slow colour drift
        float d = v.fdt * 30.f;
        c.fade(std::pow(0.995f + 0.004f * std::sin(t * 0.7f), d), std::pow(0.99f, d), std::pow(0.995f + 0.004f * std::cos(t * 0.5f), d));

        ang_ += float(dt) * (0.15f + a.mid * 0.5f);
        const float cx = w_ * 0.5f, cy = h_ * 0.5f, s = h_ * 0.33f, u = h_ / 1080.f;
        float ca = std::cos(ang_), sa = std::sin(ang_);
        float px0 = 0, py0 = 0;
        for (int i = 0; i < Analysis::kWave; i += 2) {
            float lx = a.wave_l[i], ry = a.wave_r[i];
            float x = (lx - ry) * 0.7071f, y = (lx + ry) * 0.7071f;  // 45° mid/side view
            float px1 = cx + (x * ca - y * sa) * s * 0.8f + v.shift(-0.5f), py1 = cy + (x * sa + y * ca) * s * 0.8f;
            if (i) c.line(px0, py0, px1, py1, 2.4f * u, pal(float(i) / Analysis::kWave * 0.5f + float(t) * 0.07f) * (0.35f + a.level * 0.5f));
            px0 = px1; py0 = py1;
        }
        if (a.beat) c.circle(cx, cy, h_ * (0.08f + 0.18f * a.beat_strength), 3.f * u, pal(float(t) * 0.1f + 0.5f) * 1.2f);
        {
            const int petals = 6, m = 240;
            float fx0 = 0, fy0 = 0;
            for (int i = 0; i <= m; ++i) {
                float th = kTau * i / m;
                float rr = h_ * (0.10f + 0.05f * a.bass + 0.06f * a.bands[(i * 7) % 24] * std::fabs(std::sin(petals * 0.5f * th + ang_)));
                float fx1 = cx + std::cos(th - ang_ * 0.5f) * rr + v.shift(-0.2f), fy1 = cy + std::sin(th - ang_ * 0.5f) * rr;
                if (i) c.line(fx0, fy0, fx1, fy1, 1.6f * u, pal(th / kTau + float(t) * 0.05f) * 0.55f);
                fx0 = fx1; fy0 = fy1;
            }
        }
        // bottom spectrum glow dots
        for (int b = 0; b < Analysis::kBands; b += 2) {
            float x = (b + 0.5f) / Analysis::kBands * w_ + v.shift(0.3f);
            c.splat(x, h_ - 20 * u - a.bands[b] * h_ * 0.12f, 5 * u, pal(float(b) / Analysis::kBands) * (0.3f + a.bands[b]));
        }
    }
};

template <class T> std::unique_ptr<Effect> make() { return std::make_unique<T>(); }

}  // namespace

static std::vector<EffectInfo> build_effects() {
    std::vector<EffectInfo> l = {
        {"tunnel", "Tunnel", "Flug durch einen Neon-Tunnel – Bass gibt Gas, die Wände leuchten im Spektrum", &make<Tunnel>},
        {"fireworks", "Feuerwerk", "Raketen steigen vorab auf und explodieren genau auf dem Beat", &make<Fireworks>},
        {"neonring", "Neon-Ring", "Kreisförmiges Spektrum mit Warp-Sog nach außen", &make<NeonRing>},
        {"plasma", "Plasma", "Demoszene-Plasma mit Stereo-Oszilloskop", &make<Plasma>},
        {"hyperspace", "Hyperraum", "Sternenflug mit Warp-Antrieb im Takt", &make<Hyperspace>},
        {"dreamwave", "Traumwelle", "Psychedelisches Feedback mit Lissajous-Figuren", &make<Dreamwave>},
        {"stage", "Bühne 3D", "Rotierender 3D-Equalizer, Scheinwerfer im Takt durch den Nebel", &fx::make_stage},
        {"tube", "Röhre", "Flug durch eine kurvige Röhre – Wände und Farben folgen dem Beat", &fx::make_tube},
        {"storm", "Gewitter", "Blitze im Beat, leuchtende Wolken und Regen", &fx::make_storm},
        {"bars", "Spektrum-Balken", "Klassischer Equalizer mit Spiegelung, Peaks und Funken", &fx::make_bars},
        {"galaxy", "Partikel-Galaxie", "Rotierende Spiralgalaxie, Schockwellen im Takt", &fx::make_galaxy},
        {"fire", "Feuer & Rauch", "Flammen nach dem Spektrum, aufsteigender Rauch, Funkenflug im Beat", &fx::make_fire},
        {"blackhole", "Schwarzes Loch", "Gravitationslinse, leuchtende Akkretionsscheibe, Jets bei Drops", &fx::make_blackhole},
        {"synthwave", "Synthwave", "Neon-Gitter rollt heran, gestreifte Sonne, Berge tanzen im Spektrum", &fx::make_synthwave},
        {"nebula", "Nebelflug", "Flug durch farbige kosmische Gaswolken, die im Bass aufleuchten", &fx::make_nebula},
        {"planet", "Planet mit Ringen", "Gasriese mit Partikelringen, die auf die Frequenzbänder reagieren, und Monden", &fx::make_planet},
        {"aurora", "Polarlicht", "Lichtvorhänge über Bergen und See, wogen mit den Mitten", &fx::make_aurora},
        {"lasers", "Lasershow", "Laserfächer schwenken im Takt durch den Nebel, Muster wechseln", &fx::make_lasers},
        {"ocean", "Ozean", "Mondbeschienenes Meer, die Dünung wächst mit dem Bass", &fx::make_ocean},
        {"solarsystem", "Sonnensystem", "Planeten mit Monden und Ringen kreisen im Takt, Kometen, Milchstraße mit Gewitter", &fx::make_solarsystem},
        {"orbs", "Beat-Ansturm", "Kugeln, Quallen und lange Bass-Schlangen fliegen im Takt heran und zerplatzen vor der Kamera", &fx::make_orbs},
        {"shooter", "Weltraum-Shooter", "Ein Raumschiff weicht im Takt Asteroiden aus und schießt Gegner genau auf dem Beat ab – wie ein Arcade-Spiel", &fx::make_shooter},
        {"disco", "Disco", "Dunkler Club im Nebel: Diskokugel, Scheinwerfer, Laser, Lichterorgel, Lauflicht und Stroboskop", &fx::make_disco},
        {"coderain", "Code-Regen", "Fallende Zeichen in mehreren Ebenen – leuchten im Beat auf und formen drehende 3D-Figuren", &fx::make_coderain},
        {"reef", "Korallenriff", "Unter Wasser: Lichtstrahlen beleuchten ein buntes Riff, Korallen wachsen mit dem Spektrum, ein Fischschwarm stiebt im Beat auseinander, Quallen pulsieren", &fx::make_reef},
        {"fireflies", "Glühwürmchen", "Sommernacht über einer Wiese – Glühwürmchen blinken im Takt, beim Drop leuchten alle auf", &fx::make_fireflies},
        {"volcano", "Vulkan", "Nachts am Vulkan: Lavafontäne spielt mit dem Bass, Lavaflüsse mit glühender Kruste, Aschesäule; beim Drop Ausbruch mit Druckwelle", &fx::make_volcano},
        {"desert", "Wüstennacht", "Tiefflug über mondbeschienene Dünen, Sterne leuchten mit dem Spektrum, Sternschnuppen; beim Drop ein Meteorschauer", &fx::make_desert},
        {"liquidmetal", "Flüssigmetall", "Chrom-Tropfen: das Spektrum treibt Stacheln heraus wie bei Ferrofluid, Tropfen werden im Beat weggeschleudert", &fx::make_liquidmetal},
        {"fractal", "Fraktalflug", "Endloser Flug in das Apfelmännchen, Tempo nach dem Bass, Farben rollen im Takt", &fx::make_fractal},
        {"cubewall", "Würfelwand", "Wand aus Würfeln: jede Spalte drückt mit ihrem Frequenzband heraus, Wellen im Beat, beim Drop fliegt sie auseinander", &fx::make_cubewall},
        {"djbooth", "DJ-Pult", "Aus Sicht des DJs: Player mit echter Wellenform, Mischpult, springende Menge, Lichtkegel, Lichterorgel, Lauflicht, Discokugel; beim Drop Strobo und Hände hoch", &fx::make_djbooth},
        {"dancefloor", "Tanzfläche", "Silhouetten-Tänzer im Bühnenlicht, Tanzstil nach Genre oder Klang: Clubtanz, Pop-Solotanz, Breakdance mit Schnitten und Bullet-Time, Lambada, Tango, Headbangen, Schmusetanz, Jumpstyle, Rockband, Rap, Ballett, Kawaii-Metal, 90er-Dance, Bhangra, Hakken, Rock'n'Roll, Schunkeln und Polonaise, 70er-Disco, 60er-Twist", &fx::make_dancefloor},
        {"oneline", "Eine Linie", "Eine einzige Neonlinie ist der Boden und wächst zu Figuren: Spaziergänger, Tänzer, Reiter, Katze, Hund, Vogel, Haus, Auto, Herz, Baum, Delfin, Augen, Musiknoten, Bassboxen, ein rundlicher Kerl, ein großer Falke im Flügelschlag – sie verwandelt sich von einer in die nächste; dazwischen kleine Szenen (Wanderung über Berg und Tal, zwei begegnen sich, Kamera wirbelt, ein Herz steigt auf, jemand läuft auf die Kamera zu); Kamerafahrten im Rhythmus, beim Drop ein pulsierender Ring; lange Leuchtspuren, dahinter ein Flug durch Lichter und Neonringe, die aus der Tiefe herankommen (in 3D bis vor den Bildschirm)", &fx::make_oneline},
        {"firebeasts", "Feuertiere", "Tiere aus Neonlinien, die brennen: ein Leopard sprintet oder schleicht durch die nächtliche Savanne, ein Turmfalke steht im Rüttelflug am Nachthimmel – Flammen züngeln aus ihren Konturen, beim Drop gehen sie ganz in Flammen auf und die Augen glühen", &fx::make_firebeasts},
        {"neoncity", "Neon-Stadt", "Nasse Straße bei Nacht: jedes Leuchtschild hängt an einem Frequenzband, Läden, Autos, Regen, Spiegelungen; beim Drop ein Blitz", &fx::make_neoncity},
        {"pulsar", "Pulsar", "Ein Neutronenstern dreht sich – sein Lichtstrahl trifft genau auf jedem Beat, Magnetfeld, Sternbeben beim Drop", &fx::make_pulsar},
        {"rhythmrun", "Rhythmus-Lauf", "Eine Leuchtfigur läuft und springt: Hindernisse kommen genau auf den Beats, Lichtkugeln dazwischen", &fx::make_rhythmrun},
        {"kaleido", "Kaleidoskop", "Spiegelt wechselnde Effekte zu einem rotierenden Mandala", &fx::make_kaleido},
    };
    for (auto& e : plugin_effects(l)) l.push_back(std::move(e));
    // names and descriptions in the chosen language (effect.<id>.name / .desc; plugins: <plugin>/<ext>.name …)
    for (auto& e : l) {
        e.name = i18n::tr_or("effect." + e.id + ".name", e.name);
        e.description = i18n::tr_or("effect." + e.id + ".desc", e.description);
    }
    return l;
}

namespace {
std::mutex effects_mu;
std::vector<std::unique_ptr<const std::vector<EffectInfo>>>& effect_lists() {  // every version ever built
    static std::vector<std::unique_ptr<const std::vector<EffectInfo>>> v;
    return v;
}
std::atomic<const std::vector<EffectInfo>*> effects_cur{nullptr};
}  // namespace

const std::vector<EffectInfo>& effects() {
    if (const auto* l = effects_cur.load(std::memory_order_acquire)) return *l;
    std::lock_guard<std::mutex> g(effects_mu);
    if (!effects_cur.load()) {
        effect_lists().push_back(std::make_unique<const std::vector<EffectInfo>>(build_effects()));
        effects_cur.store(effect_lists().back().get(), std::memory_order_release);
    }
    return *effects_cur.load();
}

void reload_effects() {
    std::lock_guard<std::mutex> g(effects_mu);
    // old lists are kept (tiny): code that still iterates one, or an engine about to create from it, stays safe
    effect_lists().push_back(std::make_unique<const std::vector<EffectInfo>>(build_effects()));
    effects_cur.store(effect_lists().back().get(), std::memory_order_release);
}

const EffectInfo* find_effect(const std::string& id) {
    for (auto& e : effects())
        if (e.id == id) return &e;
    return nullptr;
}

}  // namespace visualtv::viz
