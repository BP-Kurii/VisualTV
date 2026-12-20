// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Formwelle – shipped as a plugin (and the reference example for writing visualization plugins).
// Like Dreamwave, but with shapes; see the comment on the class.
#include "visualtv_sdk.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

using namespace lgsdk;

namespace {

// -------------------------------------------------------------- Shapewave ---
// Like Dreamwave, but with shapes: a heart, a bottle, a plus, a dollar sign, a spade … drawn as outlines
// whose walls tremble with the waveform (the melody) inside the zooming feedback, with echoes around them.
// Every 16 beats (or on a drop) the outline morphs smoothly into the next shape and stays for a while.
// Bass hits light up a random screen edge along its whole length; a drop lights all four.
// All shapes are resampled to the same number of points by arc length, starting at the top and running in
// the same direction, so the morph is a plain point-by-point blend.
class Shapewave {
    using Pt = std::pair<float, float>;
    using Shape = std::vector<Pt>;
    static constexpr int kN = 480;
    int w_ = 0, h_ = 0;
    std::vector<Shape> shapes_;
    // two independent shapes: the trembling wave in front and the big echo outlines in the background
    struct Morph { int cur = 0, next = 0, beats = 0; float t = 1.f, hold = 0; };
    Morph fg_, bg_;
    float pulse_ = 0;
    float edge_[4] = {0, 0, 0, 0};  // light bars along the top/bottom/left/right edge, flashed by the bass
    float edgeHue_[4] = {0, 0.25f, 0.5f, 0.75f};
    int lastEdge_ = -1;

    static void arc(Shape& s, float cx, float cy, float rx, float ry, float a0, float a1, int n) {
        for (int i = 0; i <= n; ++i) {
            const float a = a0 + (a1 - a0) * i / n;
            s.push_back({cx + std::cos(a) * rx, cy + std::sin(a) * ry});
        }
    }
    // outline of a line of width 2w along `c` (open polyline): left side forward, then left side back
    static Shape stroke(const Shape& c, float w) {
        Shape out;
        for (int pass = 0; pass < 2; ++pass) {
            const int n = int(c.size());
            for (int k = 0; k < n; ++k) {
                const int i = pass ? n - 1 - k : k, d = pass ? -1 : 1;
                const Pt& p = c[size_t(i)];
                const Pt& a = c[size_t(std::clamp(i - d, 0, n - 1))];
                const Pt& b = c[size_t(std::clamp(i + d, 0, n - 1))];
                float tx = b.first - a.first, ty = b.second - a.second, l = std::hypot(tx, ty);
                if (l < 1e-5f) continue;
                out.push_back({p.first - ty / l * w, p.second + tx / l * w});
            }
        }
        return out;
    }
    // normalise to [-1,1], counter-clockwise, resampled to kN points starting at the top
    static Shape finish(Shape s) {
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (auto& p : s) { x0 = std::min(x0, p.first); x1 = std::max(x1, p.first); y0 = std::min(y0, p.second); y1 = std::max(y1, p.second); }
        const float mx = (x0 + x1) * 0.5f, my = (y0 + y1) * 0.5f, sc = 2.f / std::max(x1 - x0, y1 - y0);
        float area = 0;
        for (size_t i = 0; i < s.size(); ++i) {
            auto& p = s[i];
            p = {(p.first - mx) * sc, (p.second - my) * sc};
        }
        for (size_t i = 0; i < s.size(); ++i) {
            const auto& p = s[i]; const auto& q = s[(i + 1) % s.size()];
            area += p.first * q.second - q.first * p.second;
        }
        if (area < 0) std::reverse(s.begin(), s.end());
        size_t st = 0;
        float best = -1e9f;
        for (size_t i = 0; i < s.size(); ++i) {
            const float sc2 = s[i].second - 2.f * std::fabs(s[i].first);
            if (sc2 > best) { best = sc2; st = i; }
        }
        std::rotate(s.begin(), s.begin() + long(st), s.end());
        std::vector<float> acc(s.size() + 1, 0.f);
        for (size_t i = 0; i < s.size(); ++i) {
            const auto& p = s[i]; const auto& q = s[(i + 1) % s.size()];
            acc[i + 1] = acc[i] + std::hypot(q.first - p.first, q.second - p.second);
        }
        Shape r(kN);
        size_t j = 0;
        for (int k = 0; k < kN; ++k) {
            const float d = acc.back() * k / kN;
            while (j + 1 < s.size() && acc[j + 1] < d) ++j;
            const auto& p = s[j]; const auto& q = s[(j + 1) % s.size()];
            const float seg = acc[j + 1] - acc[j], f = seg > 0 ? (d - acc[j]) / seg : 0.f;
            r[size_t(k)] = {p.first + (q.first - p.first) * f, p.second + (q.second - p.second) * f};
        }
        return r;
    }
    void build() {
        shapes_.clear();
        Shape s;
        auto heart = [](Shape& o, float flip) {
            for (int i = 0; i < 120; ++i) {
                const float t = kTau * i / 120, st = std::sin(t);
                o.push_back({16.f * st * st * st / 17.f, flip * (13.f * std::cos(t) - 5.f * std::cos(2 * t) - 2.f * std::cos(3 * t) - std::cos(4 * t)) / 17.f});
            }
        };
        heart(s, 1.f); shapes_.push_back(finish(s));                                        // heart
        s.clear(); heart(s, -1.f); s.push_back({-0.3f, -1.15f}); s.push_back({0.3f, -1.15f});  // spade
        shapes_.push_back(finish(s));
        s = {{-0.38f, -1.f}, {0.38f, -1.f}, {0.38f, 0.15f}};                                  // bottle
        arc(s, 0.13f, 0.15f, 0.25f, 0.32f, 0.f, kTau / 4, 8);
        for (auto p : Shape{{0.13f, 0.85f}, {0.17f, 0.88f}, {0.17f, 1.f}, {-0.17f, 1.f}, {-0.17f, 0.88f}, {-0.13f, 0.85f}}) s.push_back(p);
        arc(s, -0.13f, 0.15f, 0.25f, 0.32f, kTau / 4, kTau / 2, 8);
        shapes_.push_back(finish(s));
        s.clear();                                                                           // plus
        for (auto p : Shape{{0.3f, 1}, {-0.3f, 1}, {-0.3f, 0.3f}, {-1, 0.3f}, {-1, -0.3f}, {-0.3f, -0.3f}, {-0.3f, -1}, {0.3f, -1}, {0.3f, -0.3f}, {1, -0.3f}, {1, 0.3f}, {0.3f, 0.3f}})
            s.push_back(p);
        shapes_.push_back(finish(s));
        s.clear();                                                                           // dollar sign
        {
            Shape c;
            const float d = kTau / 360.f;
            arc(c, 0.f, 0.42f, 0.42f, 0.42f, 25 * d, 90 * d, 8);
            c.push_back({0.f, 1.15f}); c.push_back({0.f, 0.84f});
            arc(c, 0.f, 0.42f, 0.42f, 0.42f, 90 * d, 270 * d, 18);
            arc(c, 0.f, -0.42f, 0.42f, 0.42f, 90 * d, -90 * d, 18);
            c.push_back({0.f, -1.15f}); c.push_back({0.f, -0.84f});
            arc(c, 0.f, -0.42f, 0.42f, 0.42f, -90 * d, -155 * d, 8);
            s = stroke(c, 0.1f);
        }
        shapes_.push_back(finish(s));
        s.clear();                                                                           // five-pointed star
        for (int i = 0; i < 10; ++i) { const float a = kTau / 4 + kTau * i / 10, r = i % 2 ? 0.42f : 1.f; s.push_back({std::cos(a) * r, std::sin(a) * r}); }
        shapes_.push_back(finish(s));
        s.clear();                                                                           // club
        {
            const float cx[3] = {0, -0.47f, 0.47f}, cy[3] = {0.45f, -0.12f, -0.12f};
            for (int i = 1; i < 179; ++i) {
                const float a = -kTau / 4 + kTau * i / 180, dx = std::cos(a), dy = std::sin(a);
                float r = 0.3f;
                for (int k = 0; k < 3; ++k) {  // far intersection of the ray with each lobe (radius 0.42)
                    const float b = dx * cx[k] + dy * cy[k], c2 = cx[k] * cx[k] + cy[k] * cy[k] - 0.42f * 0.42f, disc = b * b - c2;
                    if (disc > 0) r = std::max(r, b + std::sqrt(disc));
                }
                s.push_back({dx * r, 0.05f + dy * r});
            }
            s.push_back({-0.28f, -1.1f}); s.push_back({0.28f, -1.1f});
        }
        shapes_.push_back(finish(s));
        s = {{0, 1}, {-0.72f, 0}, {0, -1}, {0.72f, 0}};                                       // diamond
        shapes_.push_back(finish(s));
        s.clear();                                                                           // eighth note
        {
            Shape c;
            arc(c, 0.f, 0.9f, 0.5f, 0.55f, -kTau * 0.18f, kTau * 0.25f - 0.6f, 8);  // flag
            c.push_back({0.f, 1.f});
            c.push_back({0.f, -0.62f});
            arc(c, -0.3f, -0.7f, 0.3f, 0.22f, 0.25f, 0.25f - kTau, 20);  // round the note head
            c.push_back({0.f, -0.62f});
            s = stroke(c, 0.08f);
        }
        shapes_.push_back(finish(s));
        s = {{-0.1f, 1}, {0.45f, 1}, {0.1f, 0.2f}, {0.45f, 0.2f}, {-0.35f, -1}, {-0.05f, -0.1f}, {-0.4f, -0.1f}};  // lightning
        shapes_.push_back(finish(s));
        s.clear();                                                                           // crescent moon
        {
            const float d = kTau / 360.f;
            arc(s, 0.f, 0.f, 0.9f, 0.9f, 50 * d, 310 * d, 40);
            arc(s, 0.35f, 0.f, 0.726f, 0.726f, -71.7f * d, -288.3f * d, 30);
        }
        shapes_.push_back(finish(s));
        s.clear();                                                                           // infinity
        {
            Shape c;
            for (int i = 0; i <= 100; ++i) {
                const float t = kTau * i / 100, sn = std::sin(t), dn = 1.f + sn * sn;
                c.push_back({std::cos(t) / dn, 1.25f * sn * std::cos(t) / dn});
            }
            s = stroke(c, 0.07f);
        }
        shapes_.push_back(finish(s));
        s = {{-0.9f, -0.6f}, {0.9f, -0.6f}, {0.9f, 0.7f}, {0.5f, 0.1f}, {0.f, 0.8f}, {-0.5f, 0.1f}, {-0.9f, 0.7f}};  // crown
        shapes_.push_back(finish(s));
        s.clear();                                                                           // house
        for (auto p : Shape{{0, 1}, {-1, 0.1f}, {-0.7f, 0.1f}, {-0.7f, -0.9f}, {0.7f, -0.9f}, {0.7f, 0.1f}, {1, 0.1f}}) s.push_back(p);
        shapes_.push_back(finish(s));
        s.clear();                                                                           // flower
        for (int i = 0; i < 180; ++i) { const float a = kTau * i / 180, r = 0.55f + 0.45f * std::fabs(std::cos(2.5f * a)); s.push_back({std::cos(a) * r, std::sin(a) * r}); }
        shapes_.push_back(finish(s));
        const float dg = kTau / 360.f;
        // pictogram person (as on traffic lights / toilet doors), feet at y = -1, head on top
        auto person = [&](float ox, bool woman) {
            Shape r = woman ? Shape{{0.07f, 0.56f}, {0.25f, 0.5f}, {0.33f, 0.45f}, {0.38f, 0.36f}, {0.38f, -0.1f}, {0.29f, -0.1f}, {0.29f, 0.3f},
                                    {0.24f, 0.3f}, {0.2f, 0.08f}, {0.44f, -0.45f}, {0.16f, -0.45f}, {0.16f, -1.f}, {0.05f, -1.f}, {0.05f, -0.45f}}
                            : Shape{{0.07f, 0.56f}, {0.25f, 0.5f}, {0.33f, 0.45f}, {0.38f, 0.36f}, {0.38f, -0.1f}, {0.29f, -0.1f}, {0.29f, 0.3f},
                                    {0.25f, 0.3f}, {0.25f, -1.f}, {0.03f, -1.f}, {0.03f, -0.2f}};
            Shape o = r;
            for (auto it = r.rbegin(); it != r.rend(); ++it) o.push_back({-it->first, it->second});
            arc(o, 0.f, 0.8f, 0.21f, 0.21f, 250 * dg, -70 * dg, 24);
            for (auto& p : o) p.first += ox;
            return o;
        };
        // start a closed outline at the point nearest (x, y)
        auto startAt = [](Shape o, float x, float y) {
            size_t b = 0;
            for (size_t i = 0; i < o.size(); ++i)
                if (std::hypot(o[i].first - x, o[i].second - y) < std::hypot(o[b].first - x, o[b].second - y)) b = i;
            std::rotate(o.begin(), o.begin() + long(b), o.end());
            o.push_back(o.front());
            return o;
        };
        shapes_.push_back(finish(person(0.f, false)));                                       // man
        shapes_.push_back(finish(person(0.f, true)));                                        // woman
        {                                                                                    // woman + man holding hands
            Shape m = startAt(person(-0.5f, false), -0.12f, -0.1f), w = startAt(person(0.5f, true), 0.12f, -0.1f);
            m.insert(m.end(), w.begin(), w.end());
            shapes_.push_back(finish(m));
        }
        {                                                                                    // broken heart
            auto hp = [](float t) {
                const float st = std::sin(t);
                return Pt{16.f * st * st * st / 17.f, (13.f * std::cos(t) - 5.f * std::cos(2 * t) - 2.f * std::cos(3 * t) - std::cos(4 * t)) / 17.f};
            };
            const Shape crack = {{0.f, 0.29f}, {-0.12f, 0.05f}, {0.1f, -0.2f}, {-0.08f, -0.45f}, {0.08f, -0.7f}, {0.f, -1.f}};
            Shape L = crack, R;
            for (int i = 0; i <= 60; ++i) L.push_back(hp(kTau / 2 + kTau / 2 * i / 60));
            for (int i = 0; i <= 60; ++i) R.push_back(hp(kTau / 2 * i / 60));
            for (auto it = crack.rbegin(); it != crack.rend(); ++it) R.push_back(*it);
            s.clear();
            for (auto& p : L) s.push_back({p.first * std::cos(0.08f) - p.second * std::sin(0.08f) - 0.08f, p.first * std::sin(0.08f) + p.second * std::cos(0.08f)});
            for (auto& p : R) s.push_back({p.first * std::cos(-0.08f) - p.second * std::sin(-0.08f) + 0.08f, p.first * std::sin(-0.08f) + p.second * std::cos(-0.08f)});
            shapes_.push_back(finish(s));
        }
        s = {{-1.f, 0.25f}, {0.2f, 0.25f}, {0.2f, 0.6f}, {1.f, 0.f}, {0.2f, -0.6f}, {0.2f, -0.25f}, {-1.f, -0.25f}};  // arrow
        shapes_.push_back(finish(s));
        s = {{-0.85f, 1.f}, {0.85f, 1.f}, {0.06f, 0.05f}, {0.06f, -0.8f}, {0.5f, -0.94f}, {0.5f, -1.f},     // cocktail glass
             {-0.5f, -1.f}, {-0.5f, -0.94f}, {-0.06f, -0.8f}, {-0.06f, 0.05f}};
        shapes_.push_back(finish(s));
        {                                                                                    // small omega ω
            Shape c;
            arc(c, -0.45f, 0.1f, 0.42f, 0.65f, 160 * dg, 360 * dg, 22);
            arc(c, 0.45f, 0.1f, 0.42f, 0.65f, 180 * dg, 380 * dg, 22);
            shapes_.push_back(finish(stroke(c, 0.1f)));
        }
        {                                                                                    // capital omega Ω
            Shape c = {{-0.9f, -0.9f}, {-0.38f, -0.9f}};
            arc(c, 0.f, 0.12f, 0.8f, 0.8f, 240 * dg, -60 * dg, 40);
            c.push_back({0.38f, -0.9f}); c.push_back({0.9f, -0.9f});
            shapes_.push_back(finish(stroke(c, 0.1f)));
        }
        s = {{0.f, -0.4f}, {-0.1f, -0.4f}, {-0.2f, 1.f}, {0.2f, 1.f}, {0.1f, -0.4f}, {0.f, -0.4f}};       // exclamation mark
        arc(s, 0.f, -0.8f, 0.17f, 0.17f, 90 * dg, 90 * dg - kTau, 24);
        shapes_.push_back(finish(s));
        {                                                                                    // pair of beamed eighth notes ♫
            Shape c;
            arc(c, -0.7f, -0.72f, 0.28f, 0.2f, 0.3f, 0.3f - kTau, 22);
            c.push_back({-0.43f, 0.75f});
            c.push_back({0.78f, 0.92f});
            c.push_back({0.78f, -0.5f});
            arc(c, 0.5f, -0.55f, 0.28f, 0.2f, 0.3f, 0.3f - kTau, 22);
            shapes_.push_back(finish(stroke(c, 0.08f)));
        }
    }
    int pick(int a, int b) const {
        int n;
        do n = int(frand(0, float(shapes_.size()))) % int(shapes_.size()); while (n == a || n == b);
        return n;
    }
    // a finished shape stays at least 6 s (and 16 beats); a drop may cut that short only after 5 s
    void step(Morph& m, const Morph& other, bool beat, bool drop, float fdt) {
        if (m.t >= 1.f) m.hold += fdt;
        if (beat && m.t >= 1.f) ++m.beats;
        if (m.t >= 1.f && ((m.beats >= 16 && m.hold > 6.f) || m.hold > 15.f || (drop && m.hold > 5.f))) {
            m.cur = m.next; m.next = pick(m.cur, other.next); m.t = 0.f; m.beats = 0; m.hold = 0;
        }
        if (m.t < 1.f) m.t = std::min(1.f, m.t + fdt / 1.6f);
    }
    // the blended outline of a morph, rotated
    void outline(const Morph& mo, float rot, std::vector<float>& px, std::vector<float>& py) const {
        const float m = mo.t * mo.t * (3.f - 2.f * mo.t);
        const Shape& A = shapes_[size_t(mo.cur)];
        const Shape& B = shapes_[size_t(mo.next)];
        const float cr = std::cos(rot), sr = std::sin(rot);
        px.resize(kN); py.resize(kN);
        for (int i = 0; i < kN; ++i) {
            const float x = A[size_t(i)].first + (B[size_t(i)].first - A[size_t(i)].first) * m;
            const float y = A[size_t(i)].second + (B[size_t(i)].second - A[size_t(i)].second) * m;
            px[size_t(i)] = x * cr - y * sr; py[size_t(i)] = x * sr + y * cr;
        }
    }

public:
    void resize(int w, int h) {
        w_ = w; h_ = h;
        if (shapes_.empty()) {
            build();
            fg_.cur = fg_.next = int(frand(0, float(shapes_.size()))) % int(shapes_.size());
            bg_.cur = bg_.next = pick(fg_.cur, -1);
            bg_.beats = 8; bg_.hold = 3.f;  // the background changes half a cycle later than the wave
        }
    }
    void render(Canvas& c, const VtAnalysis& a, const Palette& pal, double t, double dt, const View& v) {
        const float fdt = float(dt), ft = float(t);
        if (v.primary() && dt > 0) {
            const bool drop = a.drop != 0;
            step(fg_, bg_, a.beat != 0, drop, fdt);
            step(bg_, fg_, a.beat != 0, drop && fg_.t >= 1.f, fdt);
            pulse_ = std::max(pulse_ * std::pow(0.02f, fdt), a.beat ? 0.4f + 0.6f * a.beat_strength : 0.f);
            if (drop) pulse_ = 1.5f;
            for (float& e : edge_) e *= std::pow(0.008f, fdt);
            if (a.beat && a.bass > 0.3f) {
                int k;
                do k = int(frand(0, 4)) & 3; while (k == lastEdge_);
                lastEdge_ = k;
                edge_[k] = std::max(edge_[k], std::min(1.f, 0.35f + 0.8f * a.bass * (0.5f + 0.5f * a.beat_strength)));
                edgeHue_[k] = frand();
            }
            if (drop) for (int k = 0; k < 4; ++k) { edge_[k] = 1.f; edgeHue_[k] = frand(); }
        }
        // feedback trails like Dreamwave
        const float zoom = 0.965f - a.bass * 0.03f - a.beat_env * 0.02f;
        c.feedback(zoom, 0.004f * std::sin(t * 0.17), std::pow(0.93f, v.fdt() * 30.f), 0.006f * std::sin(t * 0.11), 0.001f + a.treble * 0.002f, ft);
        const float d = v.fdt() * 30.f;
        c.fade(std::pow(0.995f + 0.004f * std::sin(t * 0.6f), d), std::pow(0.99f, d), std::pow(0.995f + 0.004f * std::cos(t * 0.45f), d));

        // edge lights: a soft glow band along the whole side (stacked strips, fading inwards)
        for (int k = 0; k < 4; ++k) {
            if (edge_[k] < 0.02f) continue;
            const Rgb col = pal(edgeHue_[k]) * (1.f - 0.25f * edge_[k]) + Rgb{255, 255, 255} * (0.25f * edge_[k]);
            const float depth = h_ * 0.28f;
            const int n = 28;
            for (int i = 0; i < n; ++i) {
                const float d0 = depth * std::pow(float(i) / n, 1.6f), d1 = depth * std::pow(float(i + 1) / n, 1.6f);
                const float f = edge_[k] * std::exp(-5.f * float(i) / n) * (i == 0 ? 3.f : 1.1f);
                float q[8];
                if (k == 0) { const float y0 = d0, y1 = d1; const float t[8] = {0, y0, float(w_), y0, float(w_), y1, 0, y1}; std::copy(t, t + 8, q); }
                else if (k == 1) { const float y0 = h_ - d0, y1 = h_ - d1; const float t[8] = {0, y0, float(w_), y0, float(w_), y1, 0, y1}; std::copy(t, t + 8, q); }
                else if (k == 2) { const float x0 = d0, x1 = d1; const float t[8] = {x0, 0, x1, 0, x1, float(h_), x0, float(h_)}; std::copy(t, t + 8, q); }
                else { const float x0 = w_ - d0, x1 = w_ - d1; const float t[8] = {x0, 0, x1, 0, x1, float(h_), x0, float(h_)}; std::copy(t, t + 8, q); }
                c.fill_poly(q, 4, col * f, 1.f, true);
            }
        }

        const float u = h_ / 1080.f, S = h_ * 0.3f * (1.f + 0.06f * pulse_);
        const float cx = w_ * 0.5f, cy = h_ * 0.5f;
        static thread_local std::vector<float> fx, fy, bx, by;
        outline(fg_, 0.18f * std::sin(ft * 0.23f) + 0.18f * std::sin(fg_.t * 3.14159f), fx, fy);
        outline(bg_, -0.12f * std::sin(ft * 0.17f) - 0.18f * std::sin(bg_.t * 3.14159f), bx, by);
        const float amp = 0.035f + 0.11f * a.mid + 0.06f * a.beat_env;  // how much the walls tremble
        // echoes: an inner copy and three outer ones, each trembling with a different part of the waveform
        const float scales[5] = {0.5f, 1.f, 1.3f, 1.62f, 1.98f}, bright[5] = {0.45f, 1.f, 0.6f, 0.38f, 0.22f}, thick[5] = {1.4f, 2.8f, 1.9f, 1.5f, 1.2f};
        for (int e = 0; e < 5; ++e) {
            const float sc = S * scales[e], sh = v.shift(-0.5f + 0.25f * e);
            const std::vector<float>& px = e < 2 ? fx : bx;  // inner copy + wave: front shape; echoes: background shape
            const std::vector<float>& py = e < 2 ? fy : by;
            float x0 = 0, y0 = 0, xf = 0, yf = 0;
            for (int i = 0; i <= kN; ++i) {
                const int k = i % kN, kp = (k + kN - 1) % kN, kn = (k + 1) % kN;
                float nx = py[size_t(kn)] - py[size_t(kp)], ny = -(px[size_t(kn)] - px[size_t(kp)]);
                const float nl = std::hypot(nx, ny) + 1e-6f;
                nx /= nl; ny /= nl;
                const int wi = (k * VT_WAVE / kN + e * 97) % VT_WAVE;
                const float wv = (a.wave_l[size_t(wi)] + a.wave_r[size_t((wi + 1) % VT_WAVE)] + a.wave_l[size_t((wi + 2) % VT_WAVE)]) / 3.f;
                const float rip = std::sin(k * kTau * 6.f / kN + ft * 3.f + e) * band_lin(a, float(k) / kN) * 0.4f;
                const float off = (wv * 0.75f + rip) * amp * (e == 0 ? 0.6f : 1.f);
                const float x = cx + sh + (px[size_t(k)] + nx * off) * sc, y = cy - (py[size_t(k)] + ny * off) * sc;
                if (i == 0) { xf = x; yf = y; }
                else c.line(x0, y0, i == kN ? xf : x, i == kN ? yf : y, thick[e] * u,
                            pal(float(k) / kN + ft * 0.05f + e * 0.12f) * (bright[e] * (0.45f + 0.55f * a.level + 0.3f * pulse_)));
                x0 = x; y0 = y;
            }
        }
        c.splat(cx + v.shift(-0.3f), cy, h_ * 0.1f, pal(ft * 0.07f + 0.5f) * (0.02f + 0.06f * pulse_));
        // spectrum glow dots at the bottom (as in Dreamwave)
        for (int b = 0; b < VT_BANDS; b += 2) {
            const float x = (b + 0.5f) / VT_BANDS * w_ + v.shift(0.3f);
            c.splat(x, h_ - 20 * u - a.bands[b] * h_ * 0.1f, 5 * u, pal(float(b) / VT_BANDS) * (0.25f + a.bands[b]));
        }
    }
};

const VtVisualization kShapewave = visualization<Shapewave>(
    "shapewave", "Formwelle",
    "Wie Traumwelle, aber mit Formen: Herz, Flasche, Plus, Dollar, Pik, Stern … – vorne eine Form als zitternde Welle, "
    "dahinter eine zweite; sie fließen zeitversetzt in die nächste, der Bass lässt die Bildränder aufleuchten");
const VtExtension kExt[] = {extension(VT_EXT_VISUALIZATION, &kShapewave)};

}  // namespace

VTSDK_PLUGIN(plugin_info("de.visualtv.formwelle", "Formwelle", kExt)
                 .version("1.0")
                 .author("Patrick Baumgartner")
                 .released("2026-11-07")
                 .about("Visualisierung mit 25 Formen, die mit der Melodie zittern und ineinander übergehen")
                 .license_("Apache-2.0"))
