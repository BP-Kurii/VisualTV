// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// One line: a single neon line runs across the screen as the ground and keeps rising out of it into figures – a
// walker, a dancer, a rider on a galloping horse, a cat, a bird on a string, a house with smoke, a car, a heart, a
// tree, a leaping dolphin – and sinks back into the ground. Every figure is one continuous stroke (parts retraced
// where needed); from one figure to the next the line morphs (both resampled by arc length). The figures move to
// the beat; on a drop the line jumps up into a ring that pulses with the spectrum. Glowing echoes (feedback) and
// soft lights in the background that flash on the beat.
#include "viz/fxutil.hpp"
#include "viz/neon.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <vector>

namespace visualtv::viz::fx {

namespace {

constexpr float kPi = 3.14159265f;
float wrapAngle(float a) { return std::remainder(a, kTau); }

using neon::P2;

// A pen that draws one continuous stroke (figure units: 1 = figure height, y up, ground at y = 0).
struct Pen {
    std::vector<P2> p;
    void to(float x, float y) {
        const P2 q{x, y};
        if (!p.empty()) {  // straight segments are sampled, so morphing has points to work with
            const P2 a = p.back();
            const int n = std::max(1, int(std::hypot(q.x - a.x, q.y - a.y) / 0.03f));
            for (int i = 1; i < n; ++i) p.push_back(a + (q - a) * (float(i) / float(n)));
        }
        p.push_back(q);
    }
    void to(P2 q) { to(q.x, q.y); }
    // from the current point around an ellipse (centre c, radii rx/ry) and back to where it started
    void loop(P2 c, float rx, float ry, float a0, float dir = 1.f, int n = 28) {
        for (int i = 0; i <= n; ++i) {
            const float a = a0 + dir * kTau * float(i) / float(n);
            p.push_back({c.x + rx * std::cos(a), c.y + ry * std::sin(a)});
        }
    }
    // out to q and back again (a limb drawn by retracing)
    void spike(P2 from, P2 q) { to(q); to(from); }
};

P2 polar(P2 o, float len, float ang) { return {o.x + len * std::sin(ang), o.y - len * std::cos(ang)}; }  // ang 0 = down

// --- the figures. ph = beat phase (beats, continuous), e = energy 0…1. Each starts at x = -kHalf and ends at +kHalf
// on the ground.
constexpr float kHalf = 0.75f;

void walker(Pen& d, float ph, float e) {
    const float s = std::sin(ph * kPi);  // one step per beat
    const P2 hip{0, 0.46f + 0.02f * std::abs(s)}, neck{0.03f, 0.8f + 0.02f * std::abs(s)};
    d.to(-kHalf, 0);
    const P2 back = polar(hip, 0.46f, -0.45f * s), front = polar(hip, 0.46f, 0.45f * s);
    d.to(back.x, 0); d.to(back.x, back.y); d.to(hip);
    d.to(neck);
    d.spike(neck, polar(neck, 0.32f, 0.5f * s + 0.2f));
    d.to(neck.x + 0.02f, neck.y + 0.03f);
    d.loop({neck.x + 0.02f, neck.y + 0.13f}, 0.1f, 0.1f, -kPi * 0.5f);  // the head
    d.spike(neck, polar(neck, 0.32f, -0.5f * s - 0.2f - 0.6f * e * std::max(0.f, s)));
    d.to(hip);
    d.to(front.x, front.y);
    d.to(kHalf, 0);
}

void dancer(Pen& d, float ph, float e) {
    const float b = std::abs(std::sin(ph * kPi)), sw = std::sin(ph * kPi * 0.5f);
    const P2 hip{0.06f * sw, 0.44f - 0.05f * b}, neck{0.04f * sw, 0.8f - 0.05f * b};
    d.to(-kHalf, 0);
    d.to(-0.2f, 0); d.to(hip.x - 0.08f, 0.22f - 0.04f * b); d.to(hip);
    d.to(neck);
    // arms: up on the beat, more energy = higher
    const float up = 2.4f + 0.5f * e * b;
    d.spike(neck, polar(polar(neck, 0.18f, -1.3f), 0.2f, -up + 0.4f * sw));
    d.loop({neck.x, neck.y + 0.12f}, 0.1f, 0.1f, -kPi * 0.5f);
    d.spike(neck, polar(polar(neck, 0.18f, 1.3f), 0.2f, up + 0.4f * sw));
    d.to(hip);
    d.to(hip.x + 0.08f, 0.22f - 0.04f * b); d.to(0.2f, 0);
    d.to(kHalf, 0);
}

void rider(Pen& d, float ph, float) {
    const float g = ph * kPi, bob = 0.04f * std::abs(std::sin(g));
    const P2 hip{-0.3f, 0.5f + bob}, sh{0.22f, 0.52f + bob};
    auto leg = [&](P2 top, float a) {  // a two-part leg, retraced
        const P2 knee = polar(top, 0.24f, a), hoof = polar(knee, 0.24f, a * 0.4f - 0.35f * std::sin(a * 3.f));
        d.to(knee); d.to(hoof); d.to(knee); d.to(top);
    };
    d.to(-kHalf, 0);
    const P2 hf = polar(polar(hip, 0.24f, 0.6f * std::sin(g)), 0.24f, 0.2f);
    d.to(hf.x, 0); d.to(hf); d.to(hip);
    leg(hip, -0.6f * std::sin(g + 1.2f));
    d.spike(hip, {hip.x - 0.22f, hip.y - 0.05f + 0.08f * std::sin(g * 2.f)});  // the tail
    // the back, with the rider on it
    const P2 seat{-0.05f, 0.56f + bob};
    d.to(seat);
    const P2 rn{-0.02f, 0.9f + bob};
    d.to(rn);
    d.loop({rn.x + 0.01f, rn.y + 0.09f}, 0.075f, 0.075f, -kPi * 0.5f);
    d.spike(rn, {0.28f, 0.72f + bob});  // the arm to the reins
    d.to(seat);
    d.spike(seat, {0.02f, 0.36f + bob});  // the rider's leg
    d.to(sh);
    // neck and head
    const P2 poll{0.4f, 0.82f + bob + 0.03f * std::sin(g)};
    d.to(poll);
    d.to(poll.x + 0.04f, poll.y + 0.07f);  // the ear
    d.to(poll.x + 0.2f, poll.y - 0.1f);    // the nose
    d.to(poll.x + 0.07f, poll.y - 0.12f);
    d.to(sh.x + 0.05f, sh.y - 0.04f);
    leg(sh, 0.6f * std::sin(g + 2.4f));
    const P2 ff = polar(polar(sh, 0.24f, -0.6f * std::sin(g + 0.6f)), 0.24f, -0.2f);
    d.to(ff); d.to(ff.x, 0);
    d.to(kHalf, 0);
}

void cat(Pen& d, float ph, float) {
    const float tail = std::sin(ph * kPi * 0.5f);
    d.to(-kHalf, 0);
    d.to(-0.3f, 0);
    // tail curling out of the ground
    d.to(-0.42f, 0.05f); d.to(-0.5f + 0.06f * tail, 0.22f); d.to(-0.44f + 0.1f * tail, 0.36f); d.to(-0.36f + 0.06f * tail, 0.3f);
    d.to(-0.4f + 0.03f * tail, 0.18f); d.to(-0.28f, 0.04f);
    d.to(-0.32f, 0.22f); d.to(-0.24f, 0.42f); d.to(-0.08f, 0.52f);  // the round back
    d.to(-0.1f, 0.66f); d.to(-0.08f, 0.8f);  // left ear
    d.to(0.0f, 0.72f); d.to(0.1f, 0.8f);     // right ear
    d.to(0.1f, 0.62f); d.to(0.04f, 0.52f);
    d.to(0.08f, 0.3f); d.to(0.06f, 0.04f); d.to(0.12f, 0.0f);  // chest, front paw
    d.to(kHalf, 0);
}

void bird(Pen& d, float ph, float e) {
    const float f = std::sin(ph * kPi * 2.f);  // two flaps per beat
    const P2 b{0.1f + 0.1f * std::sin(ph * 0.4f), 0.85f + 0.06f * std::sin(ph * 0.7f)};
    d.to(-kHalf, 0);
    d.to(-0.1f, 0);
    // the string up to the bird (a slack curve)
    for (int i = 1; i <= 10; ++i) {
        const float k = float(i) / 10.f;
        d.to(-0.1f + (b.x + 0.1f) * k + 0.06f * std::sin(k * kPi), b.y * k);
    }
    const float wing = 0.28f + 0.06f * e;
    d.to(b.x - wing, b.y + 0.12f * f); d.to(b.x - wing * 0.5f, b.y + 0.03f + 0.2f * f);
    d.to(b); d.to(b.x + wing * 0.5f, b.y + 0.03f + 0.2f * f); d.to(b.x + wing, b.y + 0.12f * f);
    d.to(b);
    for (int i = 9; i >= 0; --i) {  // back down the string
        const float k = float(i) / 10.f;
        d.to(-0.1f + (b.x + 0.1f) * k + 0.06f * std::sin(k * kPi), b.y * k);
    }
    d.to(kHalf, 0);
}

void house(Pen& d, float ph, float) {
    d.to(-kHalf, 0);
    d.to(-0.32f, 0); d.to(-0.32f, 0.42f); d.to(0.f, 0.68f);  // wall, roof
    d.to(0.12f, 0.58f); d.to(0.12f, 0.74f);                  // chimney
    for (int i = 1; i <= 24; ++i) {  // smoke curling up
        const float k = float(i) / 24.f;
        d.to(0.12f + 0.1f * k * std::sin(k * 9.f + ph * 1.5f), 0.74f + 0.4f * k);
    }
    for (int i = 23; i >= 0; --i) {
        const float k = float(i) / 24.f;
        d.to(0.16f + 0.1f * k * std::sin(k * 9.f + ph * 1.5f + 0.6f), 0.74f + 0.4f * k);
    }
    d.to(0.18f, 0.74f); d.to(0.18f, 0.53f); d.to(0.32f, 0.42f); d.to(0.32f, 0);
    d.to(0.08f, 0); d.to(0.08f, 0.24f); d.to(-0.06f, 0.24f); d.to(-0.06f, 0);  // the door
    d.to(kHalf, 0);
}

void car(Pen& d, float ph, float e) {
    const float b = 0.02f * std::abs(std::sin(ph * kPi)) * (1.f + e);
    auto wheel = [&](float x, float a0) {  // from the bottom round the rim, then a spoke shows it rolling
        d.to(x, 0);
        d.loop({x, 0.09f}, 0.09f, 0.09f, -kPi * 0.5f, -1.f, 20);
        d.to(x, 0.09f);
        d.to(x + 0.08f * std::cos(a0), 0.09f + 0.08f * std::sin(a0));
        d.to(x, 0.09f);
        d.to(x, 0);
    };
    d.to(-kHalf, 0);
    wheel(-0.32f, -ph * kPi);
    d.to(-0.45f, 0.1f + b); d.to(-0.46f, 0.26f + b); d.to(-0.2f, 0.3f + b);  // bonnet
    d.to(-0.1f, 0.48f + b); d.to(0.2f, 0.48f + b); d.to(0.3f, 0.3f + b);     // cabin
    d.to(0.46f, 0.27f + b); d.to(0.47f, 0.1f + b);
    wheel(0.3f, -ph * kPi);
    d.to(kHalf, 0);
}

void heart(Pen& d, float ph, float e) {
    const float k = 0.85f + 0.15f * std::exp(-4.f * (ph - std::floor(ph))) * (0.5f + e);  // beats like a heart
    d.to(-kHalf, 0);
    d.to(0, 0); d.to(0, 0.1f);
    for (int i = 0; i <= 60; ++i) {  // the classic heart curve, starting at the tip
        const float t = kPi + kTau * float(i) / 60.f;
        const float x = 16.f * std::pow(std::sin(t), 3.f);
        const float y = 13.f * std::cos(t) - 5.f * std::cos(2.f * t) - 2.f * std::cos(3.f * t) - std::cos(4.f * t);
        d.to(x * 0.022f * k, 0.45f + 0.024f * k * y + 0.12f);
    }
    d.to(0, 0.1f); d.to(0, 0);
    d.to(kHalf, 0);
}

void tree(Pen& d, float ph, float e) {
    const float sway = 0.08f * std::sin(ph * kPi * 0.5f);
    std::function<void(P2, float, float, int)> branch = [&](P2 o, float len, float ang, int depth) {
        const P2 tip = {o.x + len * std::sin(ang), o.y + len * std::cos(ang)};
        d.to(tip);
        if (depth > 0) {
            branch(tip, len * 0.68f, ang - 0.5f - 0.1f * e + sway, depth - 1);
            branch(tip, len * 0.68f, ang + 0.5f + 0.1f * e + sway, depth - 1);
        }
        d.to(o);
    };
    d.to(-kHalf, 0);
    d.to(-0.06f, 0); d.to(-0.03f, 0.05f);
    branch({-0.03f, 0.05f}, 0.32f, sway, 4);
    d.to(0.03f, 0.05f); d.to(0.06f, 0);
    d.to(kHalf, 0);
}

void dolphin(Pen& d, float ph, float) {
    const float j = ph * 0.25f - std::floor(ph * 0.25f);  // one leap per bar, out of the waves and back in
    const float h = std::sin(j * kPi);
    const float x0 = -0.45f + 0.9f * j, y0 = 0.5f * h;
    const float ang = std::clamp(0.9f * std::cos(j * kPi), -0.75f, 0.75f);  // nose up, then down
    const float ca = std::cos(ang), sa = std::sin(ang);
    auto R = [&](float x, float y) { return P2{x0 + x * ca - y * sa, y0 + x * sa + y * ca}; };
    auto wave = [&](float x) { return 0.03f * std::sin(x * 14.f + ph * 2.f); };
    d.to(-kHalf, wave(-kHalf));
    // the sea up to where the dolphin is (fine steps: smooth waves)
    for (float x = -kHalf + 0.02f; x < x0 - 0.3f; x += 0.02f) d.to(x, wave(x));
    // the body: a smooth outline (tail fluke, back with the fin, snout, belly) as a closed loop
    static const float body[][2] = {{-0.3f, 0.0f},  {-0.36f, 0.07f}, {-0.33f, 0.01f}, {-0.36f, -0.06f}, {-0.27f, -0.005f},
                                    {-0.16f, 0.04f}, {-0.05f, 0.075f}, {0.0f, 0.13f},  {0.03f, 0.08f},   {0.12f, 0.07f},
                                    {0.2f, 0.045f},  {0.27f, 0.02f},   {0.3f, 0.005f}, {0.24f, -0.01f},  {0.12f, -0.04f},
                                    {0.0f, -0.05f},  {-0.14f, -0.035f}, {-0.24f, -0.01f}, {-0.3f, 0.0f}};
    for (const auto& b : body) d.to(R(b[0], b[1]));
    for (float x = x0 - 0.28f; x <= kHalf; x += 0.02f) d.to(std::max(x, x0 + 0.32f), wave(std::max(x, x0 + 0.32f)));
    d.to(kHalf, wave(kHalf));
}

// Two eyes looking at you: the line climbs up into the left eye, crosses over the bridge of the nose into the
// right one and down again; the pupils glance about (jumping on the beat), now and then a blink.
void eyes(Pen& d, float ph, float e, float lb) {
    const float bar = std::floor(lb / 4.f);
    const float look = std::sin(bar * 2.3f) * 0.09f, lookY = std::cos(bar * 1.7f) * 0.03f;
    const float fr = ph - std::floor(ph);
    const bool blink = int(lb) % 8 == 7 && fr < 0.35f;
    const float open = blink ? 0.15f : 1.f + 0.15f * e * std::exp(-6.f * fr);  // wide open on the beat
    // an eye from its left corner to its right one: the upper lid, the lower lid back (a detour up into the pupil on
    // the way), then the upper lid once more (retraced) – so the line leaves at the right corner
    auto eye = [&](float cx) {
        const P2 c{cx, 0.7f};
        const float rx = 0.27f, ry = 0.15f * open;
        auto upper = [&]() {
            for (int i = 0; i <= 20; ++i) {
                const float t = float(i) / 20.f;
                d.p.push_back({c.x - rx * std::cos(t * kPi), c.y + ry * std::sin(t * kPi)});
            }
        };
        upper();
        for (int i = 0; i <= 10; ++i) {  // lower lid: right corner → bottom
            const float t = float(i) / 20.f;
            d.p.push_back({c.x + rx * std::cos(t * kPi), c.y - ry * std::sin(t * kPi)});
        }
        if (!blink) {
            const P2 pc{c.x + look, c.y + lookY * open};
            const float pr = std::min(0.1f, ry * 0.8f);
            d.to(pc.x, pc.y - pr);
            d.loop(pc, pr, pr, -kPi * 0.5f, 1.f, 20);
            d.loop(pc, pr * 0.4f, pr * 0.4f, -kPi * 0.5f, 1.f, 12);  // (the shine: a smaller turn inside)
            d.to(c.x, c.y - ry);
        }
        for (int i = 10; i <= 20; ++i) {  // bottom → left corner
            const float t = float(i) / 20.f;
            d.p.push_back({c.x + rx * std::cos(t * kPi), c.y - ry * std::sin(t * kPi)});
        }
        upper();
    };
    d.to(-kHalf, 0);
    d.to(-0.66f, 0); d.to(-0.64f, 0.35f); d.to(-0.62f, 0.7f);  // up to the left eye's outer corner
    eye(-0.33f);
    d.to(-0.06f, 0.7f); d.to(0.f, 0.62f); d.to(0.06f, 0.7f);  // over the bridge of the nose
    eye(0.33f);
    d.to(0.62f, 0.7f); d.to(0.64f, 0.35f); d.to(0.66f, 0);
    d.to(kHalf, 0);
}

// a dog (side view): wagging tail, ears flopping, it barks on the beat (the jaw drops)
void dog(Pen& d, float ph, float e) {
    const float fr = ph - std::floor(ph), bark = std::exp(-7.f * fr) * (0.6f + 0.4f * e);
    const float wag = std::sin(ph * kPi * 4.f);
    const float step = std::sin(ph * kPi) * 0.15f;
    d.to(-kHalf, 0);
    d.to(-0.32f + 0.04f * step, 0); d.to(-0.3f, 0.2f);                       // back leg
    d.to(-0.33f, 0.3f);                                                       // haunch
    d.to(-0.38f, 0.36f); d.to(-0.46f + 0.04f * wag, 0.5f); d.to(-0.43f + 0.05f * wag, 0.52f); d.to(-0.36f, 0.4f);  // tail
    d.to(-0.3f, 0.4f); d.to(0.12f, 0.42f);                                    // back
    d.to(0.18f, 0.52f); d.to(0.2f, 0.6f);                                     // neck
    d.to(0.16f, 0.66f); d.to(0.12f, 0.6f + 0.02f * wag); d.to(0.13f, 0.5f + 0.02f * wag); d.to(0.18f, 0.6f);  // floppy ear
    d.to(0.24f, 0.66f); d.to(0.32f, 0.62f); d.to(0.42f, 0.58f);               // head, snout
    d.to(0.42f, 0.54f); d.to(0.33f, 0.53f);                                   // upper jaw
    d.to(0.4f, 0.53f - 0.08f * bark); d.to(0.31f, 0.5f - 0.03f * bark);       // lower jaw (barking)
    d.to(0.22f, 0.46f); d.to(0.2f, 0.36f);                                    // throat, chest
    d.to(0.2f - 0.04f * step, 0.2f); d.to(0.22f - 0.04f * step, 0);          // front leg
    d.to(0.24f, 0); d.to(0.12f, 0.2f); d.to(0.1f, 0.3f);                       // other front leg up to the belly
    d.to(-0.2f, 0.3f);                                                        // belly
    d.to(-0.22f, 0.15f); d.to(-0.2f + 0.04f * step, 0);                      // other back leg
    d.to(kHalf, 0);
}

// music notes dancing on the beat: a beamed pair and a single eighth note
void notes(Pen& d, float ph, float e) {
    const float fr = ph - std::floor(ph);
    auto hop = [&](float off) { const float f = fr - off - std::floor(fr - off); return 0.1f * (1.f + e) * std::sin(std::min(1.f, f * 2.f) * kPi); };
    auto head = [&](P2 c) {  // a tilted, filled-looking oval: two turns
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i <= 18; ++i) {
                const float a = kPi * 0.5f + kTau * float(i) / 18.f, r = k ? 0.6f : 1.f;
                const float x = 0.07f * r * std::cos(a), y = 0.05f * r * std::sin(a);
                d.p.push_back({c.x + x * 0.9f - y * 0.45f, c.y + x * 0.45f + y * 0.9f});
            }
    };
    const float h1 = hop(0.f), h2 = hop(0.25f), h3 = hop(0.5f);
    d.to(-kHalf, 0);
    // the pair: up to the first head, stem, beam, second stem, second head, back
    const P2 a1{-0.42f, 0.32f + h1}, a2{-0.12f, 0.42f + h2};
    d.to(a1.x + 0.06f, 0); d.to(a1.x + 0.06f, a1.y);
    head(a1);
    d.to(a1.x + 0.06f, a1.y + 0.03f); d.to(a1.x + 0.06f, a1.y + 0.45f);
    d.to(a2.x + 0.06f, a2.y + 0.45f); d.to(a2.x + 0.06f, a2.y + 0.38f); d.to(a1.x + 0.06f, a1.y + 0.38f);  // the double beam
    d.to(a1.x + 0.06f, a1.y + 0.45f); d.to(a2.x + 0.06f, a2.y + 0.45f); d.to(a2.x + 0.06f, a2.y + 0.03f);
    head(a2);
    d.to(a2.x + 0.06f, a2.y); d.to(a2.x + 0.06f, 0);
    // the single note with its flag
    const P2 b{0.26f, 0.36f + h3};
    d.to(b.x + 0.06f, 0); d.to(b.x + 0.06f, b.y);
    head(b);
    d.to(b.x + 0.06f, b.y + 0.03f); d.to(b.x + 0.06f, b.y + 0.48f);
    d.to(b.x + 0.14f, b.y + 0.36f); d.to(b.x + 0.18f, b.y + 0.24f); d.to(b.x + 0.15f, b.y + 0.3f); d.to(b.x + 0.06f, b.y + 0.38f);
    d.to(b.x + 0.06f, 0);
    d.to(kHalf, 0);
}

// two bass boxes: the woofers pump with the beat, the tweeters wobble
void speakers(Pen& d, float ph, float e) {
    const float fr = ph - std::floor(ph), pump = std::exp(-5.f * fr) * (0.5f + 0.5f * e);
    auto box = [&](float x0) {
        const float w = 0.3f, h = 0.62f, cx = x0 + w * 0.5f;
        d.to(x0, 0); d.to(x0, h); d.to(x0 + w, h); d.to(x0 + w, 0);
        d.to(cx, 0); d.to(cx, 0.06f);
        const float rw = 0.1f + 0.025f * pump;
        d.to(cx, 0.2f - rw);
        d.loop({cx, 0.2f}, rw, rw, -kPi * 0.5f, 1.f, 26);                           // woofer
        d.loop({cx, 0.2f}, rw * 0.35f, rw * 0.35f, -kPi * 0.5f, 1.f, 14);           // its dust cap
        d.to(cx, 0.2f + rw); d.to(cx, 0.44f);
        const float rt = 0.045f + 0.008f * pump * std::sin(ph * kPi * 8.f);
        d.loop({cx, 0.44f + rt}, rt, rt, -kPi * 0.5f, 1.f, 16);                     // tweeter
        d.to(cx, 0.2f + rw); d.to(cx, 0.2f - rw); d.to(cx, 0.06f); d.to(cx, 0);
        d.to(x0 + w, 0);
    };
    d.to(-kHalf, 0);
    box(-0.6f);
    box(0.3f);
    d.to(kHalf, 0);
}

// a round little fellow (not a stick figure): feet, a bean of a body with a face, waving mitts
void buddy(Pen& d, float ph, float e) {
    const float s = std::sin(ph * kPi), b = std::abs(s), wave = std::sin(ph * kPi * 2.f);
    const float tilt = 0.12f * s;
    auto R = [&](float x, float y) {  // the body tilts from side to side (waddle)
        return P2{x * std::cos(tilt) - (y - 0.1f) * std::sin(tilt), 0.1f + x * std::sin(tilt) + (y - 0.1f) * std::cos(tilt) + 0.03f * b};
    };
    d.to(-kHalf, 0);
    d.to(-0.2f, 0);
    d.loop({-0.13f, 0.035f}, 0.08f, 0.035f, kPi, -1.f, 14);  // left foot
    d.to(R(-0.1f, 0.1f));
    // the body: a bean from the bottom left round over the top to the bottom right, a mitt waving out of each side
    for (int i = 0; i <= 40; ++i) {
        const float a = kPi * 1.35f - kPi * 1.7f * float(i) / 40.f;
        P2 q = R(0.3f * std::cos(a), 0.42f + 0.34f * std::sin(a));
        d.p.push_back(q);
        if (i == 8 || i == 32) {  // a mitt
            const float side = i == 8 ? -1.f : 1.f, up = i == 8 ? 0.15f + 0.2f * e * std::max(0.f, wave) : 0.1f * wave;
            const P2 m = R(side * 0.48f, 0.5f + up);
            d.to(m); d.loop({m.x + side * 0.04f, m.y}, 0.045f, 0.045f, side > 0 ? kPi : 0.f, 1.f, 12); d.to(q);
        }
        if (i == 20) {  // the face: in through the top, two eyes and a smile, out again
            const P2 top = q;
            d.to(R(-0.1f, 0.55f)); d.loop(R(-0.1f, 0.58f), 0.03f, 0.04f, -kPi * 0.5f, 1.f, 10);
            for (int k = 0; k <= 10; ++k) {
                const float t = kPi * (1.15f + 0.7f * float(k) / 10.f);
                d.p.push_back(R(0.13f * std::cos(t), 0.48f + 0.08f * std::sin(t)));
            }
            d.to(R(0.1f, 0.55f)); d.loop(R(0.1f, 0.58f), 0.03f, 0.04f, -kPi * 0.5f, 1.f, 10);
            d.to(top);
        }
    }
    d.to(0.13f, 0.035f);
    d.loop({0.13f, 0.035f}, 0.08f, 0.035f, kPi, 1.f, 14);  // right foot
    d.to(0.2f, 0);
    d.to(kHalf, 0);
}

// The hovering kestrel (neon.hpp: kestrel_hover), big, hanging in the line: the line comes in at the left wing tip,
// runs round the whole bird – head with eyes and beak, the right wing, a leg with talons, the fanned tail, the other
// leg, the left wing – and (the upper outline retraced) leaves at the right wing tip. The wings beat on the beat,
// twice as fast when it's loud (a hover is quick); every two bars it banks a little and turns its head.
void falcon(Pen& d, float ph, float e, float lb) {
    const int seg = int(lb / 8.f);
    static const float kTilt[] = {0.f, 0.12f, -0.08f, 0.18f};
    static const float kLook[] = {0.f, 1.f, -0.6f, 0.7f};
    const float tr = std::clamp((lb - float(seg) * 8.f - 6.f) / 2.f, 0.f, 1.f), kk = tr * tr * (3 - 2 * tr);
    const float rot = kTilt[seg % 4] + (kTilt[(seg + 1) % 4] - kTilt[seg % 4]) * kk;
    const float look = kLook[seg % 4] + (kLook[(seg + 1) % 4] - kLook[seg % 4]) * kk;
    const float rate = e > 0.6f ? 2.f : 1.f;
    const float fr = ph * rate - std::floor(ph * rate);
    const float down = fr < 0.45f ? std::sin(fr / 0.45f * kPi * 0.5f) : std::cos((fr - 0.45f) / 0.55f * kPi * 0.5f);
    const neon::Kestrel k = neon::kestrel_hover(down, look);
    // (the wings at about the height of the ground line, the tail hanging below)
    const float S = 0.95f;
    const P2 c0{0.f, 0.31f - 0.03f * down};
    auto T = [&](P2 q) { return P2{c0.x + S * (q.x * std::cos(rot) - q.y * std::sin(rot)), c0.y + S * (q.x * std::sin(rot) + q.y * std::cos(rot))}; };
    auto run = [&](const std::vector<P2>& v, int per = 4) {
        std::vector<P2> t;
        for (const P2& q : v) t.push_back(T(q));
        neon::catmull_rom(d.p, t, per);
    };
    auto pts = [&](const std::vector<P2>& v) { for (const P2& q : v) d.to(T(q)); };
    auto upper = [&]() { run(k.leftLead); d.to(T(k.neckL)); run(k.head); d.to(T(k.shR)); run(k.rightLead); };
    // in from the left onto the left wing tip (the wings reach beyond the figure's usual width: start further out)
    const P2 tipL = T(k.leftLead.front());
    const float x0 = std::min(-kHalf, tipL.x - 0.3f);
    d.to(-kHalf, 0);
    d.to(x0, 0);
    for (int i = 1; i <= 10; ++i) {
        const float k2 = float(i) / 10.f, e2 = k2 * k2 * (3 - 2 * k2);
        d.to(x0 + (tipL.x - 0.03f - x0) * k2, tipL.y * e2);
    }
    d.to(tipL);
    run(k.leftLead);
    d.to(T(k.neckL));
    run(k.head);
    {  // the face (a detour): eyes, the hooked beak pointing down
        const P2 back = d.p.back();
        const float er = k.eyeRadius * S;
        const P2 eL = T(k.eyeL), eR = T(k.eyeR);
        d.to(eL.x - er, eL.y); d.loop(eL, er, er, kPi, -1.f, 10);
        pts(k.beak);
        d.to(eR.x - er, eR.y); d.loop(eR, er, er, kPi, -1.f, 10);
        d.to(back);
    }
    d.to(T(k.shR));
    run(k.rightLead);
    pts(k.rightTip);
    run(k.rightTrail);
    run(k.flankR);
    pts(k.legR);
    pts(k.tail);
    pts(k.legL);
    run(k.flankL);
    run(k.leftTrail);
    pts(k.leftTip);
    upper();  // (retraced) over to the right wing tip, and out to the right
    const P2 tipR = d.p.back();
    const float x1 = std::max(kHalf, tipR.x + 0.3f);
    for (int i = 1; i <= 10; ++i) {
        const float k2 = float(i) / 10.f, e2 = k2 * k2 * (3 - 2 * k2);
        d.to(tipR.x + (x1 - tipR.x) * k2, tipR.y * (1.f - e2));
    }
    d.to(kHalf, 0);
}

// --- scenes: little stories over several bars (lb = beats since the scene began)

// A person at x on the ground (height gy), facing dir (+1 right, −1 left). walk 0…1 swings the legs, lean bends
// towards dir, pony: a ponytail. The pen arrives on the ground to the left and leaves on the ground to the right.
int g_hairBow = 0;  // duo: the second one wears a ponytail (0) or a bow on top of the head (1), chosen per scene

void person(Pen& d, float ph, float e, float x, float gy, float dir, float walk, float lean, bool pony, float reach = 0.f) {
    const float s = std::sin(ph * kPi) * walk;
    auto pd = [&](P2 o, float len, float ang) { return P2{o.x + dir * len * std::sin(ang), o.y - len * std::cos(ang)}; };
    const P2 hip{x, gy + 0.46f + 0.02f * std::abs(s)};
    const P2 neck{x + dir * (0.03f + 0.17f * lean), gy + 0.8f - 0.06f * lean};
    P2 f1 = pd(hip, 0.46f, -0.45f * s), f2 = pd(hip, 0.46f, 0.45f * s);
    if (f1.x > f2.x) std::swap(f1, f2);
    d.to(f1.x, gy); d.to(f1); d.to(hip); d.to(neck);
    const P2 head{neck.x + dir * (0.02f + 0.06f * lean), neck.y + 0.13f};
    // (reach: the arms go round the partner – down and forward to the partner's waist)
    d.spike(neck, reach > 0 ? pd(neck, 0.3f, 0.35f + 0.6f * reach) : pd(neck, 0.32f, 0.5f * s + 0.2f));
    d.to(head.x - dir * 0.0f, head.y - 0.1f);
    if (pony && g_hairBow) {  // a bow on top of the head: |><|, drawn on the way round the head
        for (int i = 1; i <= 14; ++i) {
            const float a = -kPi * 0.5f + dir * kPi * float(i) / 14.f;
            d.p.push_back({head.x + 0.1f * std::cos(a), head.y + 0.1f * std::sin(a)});
        }
        const P2 c0{head.x, head.y + 0.12f};
        const float wob = 0.01f * std::sin(ph * kPi * 2.f);
        d.to(c0);
        d.to(c0.x - 0.08f, c0.y + 0.04f + wob); d.to(c0.x - 0.08f, c0.y - 0.04f + wob); d.to(c0);
        d.to(c0.x + 0.08f, c0.y + 0.04f - wob); d.to(c0.x + 0.08f, c0.y - 0.04f - wob); d.to(c0);
        d.to(head.x, head.y + 0.1f);
        for (int i = 1; i <= 14; ++i) {
            const float a = kPi * 0.5f + dir * kPi * float(i) / 14.f;
            d.p.push_back({head.x + 0.1f * std::cos(a), head.y + 0.1f * std::sin(a)});
        }
        pony = false;
    } else {
        d.loop(head, 0.1f, 0.1f, -kPi * 0.5f);
    }
    if (pony) {  // out of the back of the head, swinging with the beat
        const P2 root{head.x - dir * 0.09f, head.y + 0.04f};
        d.to(root);
        d.to(root.x - dir * 0.08f, root.y - 0.02f + 0.03f * std::sin(ph * kPi * 2.f));
        d.to(root.x - dir * 0.15f, root.y - 0.1f + 0.05f * std::sin(ph * kPi * 2.f + 0.8f));
        d.to(root.x - dir * 0.08f, root.y - 0.03f);
        d.to(root);
        // along the head back down to its bottom
        const float a0 = std::atan2(root.y - head.y, root.x - head.x), a1 = -kPi * 0.5f;
        const float da = wrapAngle(a1 - a0);
        for (int i = 1; i <= 10; ++i) {
            const float a = a0 + da * float(i) / 10.f;
            d.p.push_back({head.x + 0.1f * std::cos(a), head.y + 0.1f * std::sin(a)});
        }
    }
    d.to(neck);
    d.spike(neck, reach > 0 ? pd(neck, 0.28f, 0.35f + 0.85f * reach) : pd(neck, 0.32f, -0.5f * s - 0.2f - 0.5f * e * std::max(0.f, s)));
    d.to(hip); d.to(f2); d.to(f2.x, gy);
}

// over hill and dale: the land scrolls by under the walker, his feet follow the slope
float dale(float x, float lb) {
    const float taper = std::sin(std::clamp((x + kHalf) / (2.f * kHalf), 0.f, 1.f) * kPi);
    return 0.14f * taper * (std::sin(x * 3.2f + lb * 0.45f) + 0.5f * std::sin(x * 7.1f + lb * 0.8f));
}
void journey(Pen& d, float ph, float e, float lb) {
    d.to(-kHalf, 0);
    for (float x = -kHalf; x < -0.25f; x += 0.02f) d.to(x, dale(x, lb));
    const float gy = dale(0.f, lb);
    person(d, ph, e, 0.f, gy, 1.f, 1.f, 0.15f, false);
    for (float x = 0.25f; x <= kHalf; x += 0.02f) d.to(x, dale(x, lb));
    d.to(kHalf, 0);
}

// two meet: they walk towards each other, bump into each other (the camera starts to spin, faster and faster),
// come together again, lean in – and a heart rises out of the line between them
constexpr float kDuoBeats = 48.f;
void duo(Pen& d, float ph, float e, float lb) {
    float xa;
    float walk = 0.f, lean = 0.f, reach = 0.f, heartK = 0.f;
    if (lb < 12.f) { xa = -0.62f + 0.48f * (lb / 12.f); walk = 1.f; }                       // walking up
    else if (lb < 16.f) xa = -0.14f - 0.16f * std::sin((lb - 12.f) / 4.f * kPi * 0.5f);     // the bump: thrown back
    else if (lb < 30.f) { xa = -0.3f; }                                                      // (the spin)
    else if (lb < 38.f) { xa = -0.3f + 0.06f * ((lb - 30.f) / 8.f); walk = 0.6f; }          // closer again
    else {  // the kiss: leaning in until the heads touch (head centre at ±0.09, radius 0.1), arms round each other
        const float k = std::min(1.f, (lb - 38.f) / 3.f);
        lean = 0.6f * k; reach = k;
        xa = -0.24f - 0.04f * k;  // head x = xa + 0.05 + 0.23 · lean
        heartK = std::clamp((lb - 40.f) / 4.f, 0.f, 1.f);
    }
    d.to(-kHalf, 0);
    person(d, ph, e, xa, 0.f, 1.f, walk, lean, false, reach);
    if (heartK > 0.f) {  // the line rises from between them into a heart
        // (up between them, past the heads, and the heart opens above them)
        const float k = heartK * (0.9f + 0.1f * std::exp(-4.f * (ph - std::floor(ph))));
        const float top = 0.3f + 0.95f * heartK;  // the tip of the heart rises to 1.25
        d.to(0.f, 0.f); d.to(0.f, top);
        for (int i = 0; i <= 48; ++i) {
            const float tt = kPi + kTau * float(i) / 48.f;
            const float hx = 16.f * std::pow(std::sin(tt), 3.f);
            const float hy = 13.f * std::cos(tt) - 5.f * std::cos(2.f * tt) - 2.f * std::cos(3.f * tt) - std::cos(4.f * tt);
            d.to(hx * 0.011f * k, top + 0.19f * k + 0.0115f * k * hy);
        }
        d.to(0.f, top); d.to(0.f, 0.f);
    }
    person(d, ph + 1.f, e, -xa, 0.f, -1.f, walk, lean, true, reach);
    d.to(kHalf, 0);
}

// towards the camera: seen from the front, growing with every step until it fills the screen
constexpr float kApproachBeats = 24.f;
void approach(Pen& d, float ph, float e, float lb) {
    const float sc = 0.45f * std::pow(5.f, std::clamp(lb / kApproachBeats, 0.f, 1.f));
    const float s = std::sin(ph * kPi);
    auto S = [&](float x, float y) { return P2{x * sc, y * sc}; };
    const float l1 = 0.08f * std::max(0.f, s), l2 = 0.08f * std::max(0.f, -s);  // the foot that is lifted
    d.to(-kHalf, 0);
    d.to(S(-0.12f, 0)); d.to(S(-0.11f, l1)); d.to(S(-0.09f, 0.22f + l1)); d.to(S(-0.05f, 0.46f));  // left leg
    d.to(S(0.05f, 0.46f)); d.to(S(0.09f, 0.22f + l2)); d.to(S(0.11f, l2)); d.to(S(0.09f, 0.22f + l2)); d.to(S(0.05f, 0.46f));
    d.to(S(0.0f, 0.46f)); d.to(S(0.0f, 0.8f));
    d.spike(S(0.0f, 0.8f), S(-0.24f, 0.55f + 0.1f * s));                     // arms swinging
    d.to(S(0.0f, 0.83f));
    d.loop(S(0.0f, 0.95f), 0.11f * sc, 0.12f * sc, -kPi * 0.5f);
    d.spike(S(0.0f, 0.8f), S(0.24f, 0.55f - 0.1f * s));
    d.to(S(0.0f, 0.46f)); d.to(S(0.05f, 0.46f)); d.to(S(0.09f, 0.22f + l2)); d.to(S(0.11f, l2)); d.to(S(0.12f, 0));
    (void)e;
    d.to(kHalf, 0);
}

// on the road / across country: the car or the rider stays in the middle while things pass by (drawn by the
// effect along the whole ground, see roadside). Riding: every other 4 bars a gallop – twice the stride rate.
bool galloping(float lb) { return int(lb / 16.f) % 2 == 1; }
void drive(Pen& d, float ph, float e, float) { car(d, ph * 2.f, e); }
void ride(Pen& d, float ph, float e, float lb) { rider(d, galloping(lb) ? ph * 2.f : ph, e); }

// things by the roadside / in the country, rising out of the ground line at x (size s): 0 tree, 1 fir, 2 house,
// 3 lamp post, 4 rock, 5 bush. Local units like the figures, the stroke starts and ends on the ground at x ± w.
void roadside(Pen& d, int kind, float sway) {
    switch (kind) {
        case 0:  // tree: trunk, a cloud of a crown
            d.to(-0.04f, 0); d.to(-0.03f, 0.3f);
            for (int i = 0; i <= 18; ++i) {
                const float a = -kPi * 0.5f - 0.3f - (kTau - 0.6f) * float(i) / 18.f;
                const float r = 0.2f * (1.f + 0.12f * std::sin(float(i) * 2.1f));
                d.p.push_back({sway + r * std::cos(a), 0.48f + r * std::sin(a)});
            }
            d.to(0.03f, 0.3f); d.to(0.04f, 0);
            break;
        case 1:  // fir
            d.to(-0.03f, 0); d.to(-0.03f, 0.08f); d.to(-0.2f, 0.08f); d.to(-0.06f + sway * 0.3f, 0.3f); d.to(-0.15f + sway * 0.5f, 0.3f);
            d.to(sway, 0.62f); d.to(0.15f + sway * 0.5f, 0.3f); d.to(0.06f + sway * 0.3f, 0.3f); d.to(0.2f, 0.08f); d.to(0.03f, 0.08f);
            d.to(0.03f, 0);
            break;
        case 2:  // house with a window
            d.to(-0.22f, 0); d.to(-0.22f, 0.28f); d.to(0.f, 0.45f); d.to(0.22f, 0.28f); d.to(0.22f, 0);
            d.to(0.12f, 0); d.to(0.12f, 0.08f); d.to(0.12f, 0.2f); d.to(0.02f, 0.2f); d.to(0.02f, 0.1f); d.to(0.12f, 0.1f); d.to(0.12f, 0.f);
            break;
        case 3:  // lamp post
            d.to(-0.02f, 0); d.to(-0.02f, 0.62f); d.to(0.12f, 0.66f); d.to(0.14f, 0.6f); d.to(0.1f, 0.6f); d.to(0.12f, 0.66f);
            d.to(0.02f, 0.62f); d.to(0.02f, 0);
            break;
        case 4:  // rock
            d.to(-0.2f, 0); d.to(-0.16f, 0.1f); d.to(-0.05f, 0.17f); d.to(0.08f, 0.14f); d.to(0.17f, 0.07f); d.to(0.2f, 0);
            break;
        default:  // bush
            d.to(-0.16f, 0);
            for (int i = 0; i <= 14; ++i) {
                const float a = kPi - kPi * float(i) / 14.f;
                const float r = 0.15f * (1.f + 0.18f * std::abs(std::sin(float(i) * 1.7f)));
                d.p.push_back({r * std::cos(a) + sway * 0.3f, 0.02f + r * std::sin(a) * 0.9f});
            }
            d.to(0.16f, 0);
            break;
    }
}

template <void (*F)(Pen&, float, float)> void still(Pen& d, float ph, float e, float) { F(d, ph, e); }
struct FigureDef {
    void (*draw)(Pen&, float ph, float e, float lb);
    float beats;  // how long it stays
    int scene;    // 0 a figure (free camera), 1 journey, 2 duo, 3 approach, 4 drive, 5 ride, 6 a figure with a still camera
};
const FigureDef kFigures[] = {{still<walker>, 32, 0}, {still<dancer>, 32, 0}, {ride, 32, 5},         {still<cat>, 32, 0},
                              {still<bird>, 32, 0},   {still<house>, 32, 0},  {drive, 32, 4},        {still<heart>, 32, 0},
                              {still<tree>, 32, 0},   {still<dolphin>, 32, 0}, {journey, 32, 1},     {duo, kDuoBeats, 2},
                              {approach, kApproachBeats, 3}, {eyes, 24, 0},  {still<dog>, 32, 0},   {still<notes>, 32, 0},
                              {still<speakers>, 32, 0}, {still<buddy>, 32, 0}, {falcon, 48, 6}};
constexpr int kFigureCount = int(sizeof kFigures / sizeof kFigures[0]);

// the drop: a ring above the ground, its radius following the spectrum
void ring(Pen& d, const Analysis& a, float ph) {
    d.to(-kHalf, 0);
    d.to(0, 0);
    const P2 c{0, 0.55f};
    d.to(0, 0.2f);
    for (int i = 0; i <= 96; ++i) {
        const float t = -kPi * 0.5f + kTau * float(i) / 96.f;
        const float r = 0.33f + 0.12f * a.bands[(i * 5 + int(ph * 4.f)) % Analysis::kBands];
        d.p.push_back({c.x + r * std::cos(t), c.y + r * std::sin(t)});
    }
    d.to(0, 0.2f);
    d.to(0, 0);
    d.to(kHalf, 0);
}

// resample a stroke to n points evenly spaced along its length
std::vector<P2> resample(const std::vector<P2>& in, int n) {
    std::vector<float> acc(in.size(), 0.f);
    for (size_t i = 1; i < in.size(); ++i) acc[i] = acc[i - 1] + std::hypot(in[i].x - in[i - 1].x, in[i].y - in[i - 1].y);
    std::vector<P2> out(static_cast<size_t>(n));
    const float total = acc.back();
    size_t j = 1;
    for (int k = 0; k < n; ++k) {
        const float s = total * float(k) / float(n - 1);
        while (j + 1 < in.size() && acc[j] < s) ++j;
        const float seg = acc[j] - acc[j - 1];
        const float f = seg > 1e-6f ? (s - acc[j - 1]) / seg : 0.f;
        out[size_t(k)] = in[j - 1] + (in[j] - in[j - 1]) * std::clamp(f, 0.f, 1.f);
    }
    return out;
}

class OneLine : public Effect {
    int w_ = 0, h_ = 0;
    int fig_ = 0, prev_ = 0;
    float morph_ = 1.f;   // 0 → 1: from the previous figure to the current one
    double beats_ = 0;    // continuous beat count (phase)
    double lastBeat_ = -1;
    float period_ = 0.5f;
    int beatN_ = 0;
    float dropK_ = 0;     // the ring after a drop
    float flash_ = 0;
    float scroll_ = 0;    // the hills move along
    float pass_ = 0;      // drive / ride: how far the things by the way have moved (figure units)
    // the camera circles round the plane of the line (yaw around the vertical axis): standing, slow, fast or
    // swinging, changing every 8 bars; the speed follows how many beats came in the last 3 s
    int camMode_ = 0;
    double figT_ = -1;     // when the current figure came (-1: not yet started)
    double figBeat_ = 0;   // … and at which beat
    float prevLb_ = 0;     // the previous figure's own clock when it was left (for the morph)
    float yaw_ = 0, yawVel_ = 0, camDir_ = 1.f, dolly_ = 1.f;
    std::vector<double> recent_;  // beat times of the last 3 s
    std::vector<std::array<float, 4>> lights_;  // background lights: x, y, hue, glow
    std::vector<P2> pts_;  // the line in figure units (both eyes)
    Canvas bloom_;         // the neon halo: the line drawn again at a quarter of the resolution, blurred, added on top
    Canvas trails_[2];     // per eye: the long neon trails (only the line and the lights, no halo – that would pile up)
    // the flight through a space of lights behind the line: sparks and rings come out of the depth towards the viewer
    // (in 3D from far behind the screen to in front of it); faster on the beat, streaking through the trails
    struct Spark { float x, y, z, hue; };
    std::vector<Spark> sparks_;
    std::vector<std::array<float, 2>> rings_;  // z, hue
    std::vector<float> blurTmp_;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h;
        lights_.clear();
        sparks_.clear();
        for (int i = 0; i < 170; ++i) sparks_.push_back({frand(-5.f, 5.f), frand(-3.f, 3.f), frand(0.6f, 9.f), frand(0, 1)});
        rings_.clear();
        for (int i = 0; i < 14; ++i) lights_.push_back({frand(0.03f, 0.97f), frand(0.06f, 0.55f), frand(0, 1), 0.f});
        do fig_ = int(frand(0, float(kFigureCount) - 0.01f));
        while (kFigures[fig_].scene >= 1 && kFigures[fig_].scene <= 3);
        // calibration aid: VISUALTV_ONELINE=<n> starts with figure / scene n (see kFigures: 10 journey, 11 duo,
        // 12 approach, 13 eyes, 14 dog, 15 notes, 16 speakers, 17 buddy, 18 falcon; VISUALTV_ONELINE_BOW=1: the bow in the duo)
        if (const char* f = std::getenv("VISUALTV_ONELINE"); f && *f) fig_ = std::clamp(std::atoi(f), 0, kFigureCount - 1);
        g_hairBow = std::getenv("VISUALTV_ONELINE_BOW") ? 1 : int(frand() < 0.5f);
        prev_ = fig_;
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float u = h_ / 1080.f;
        if (v.primary) {
            // beat phase: from the beats, between them from the tempo
            if (a.beat) {
                if (lastBeat_ >= 0) period_ = std::clamp(float(t - lastBeat_), 0.25f, 1.2f) * 0.3f + period_ * 0.7f;
                lastBeat_ = t;
                ++beatN_;
                beats_ = std::floor(beats_) + 1.0;
                for (auto& L : lights_)  // some lights flash up on the beat
                    if (frand() < 0.25f + 0.3f * a.beat_strength) { L[3] = 1.f; L[2] = frand(0, 1); }
                recent_.push_back(t);
                if (beatN_ % 32 == 16 || beatN_ % 32 == 0) {  // a new way to move the camera every 4 bars
                    const float r = frand();
                    camMode_ = r < 0.25f ? 0 : r < 0.55f ? 1 : r < 0.8f ? 2 : 3;  // still, slow, fast, swing
                    camDir_ = frand() < 0.5f ? -1.f : 1.f;
                }

            } else {
                beats_ += dt / std::max(0.25f, period_);
                beats_ = std::min(beats_, std::floor(beats_) + 0.999);
            }
            if (figT_ < 0) { figT_ = t; figBeat_ = beats_; }  // the first frame (also when starting in the middle of a song)
            {  // the next figure / scene when this one has had its bars (by the beat clock, which runs on between beats)
                const FigureDef& f = kFigures[fig_];
                const float lb = float(beats_ - figBeat_);
                if (lb >= f.beats || t - figT_ > double(f.beats) * 0.9) {
                    prevLb_ = lb;
                    figT_ = t;
                    figBeat_ = beats_;
                    prev_ = fig_;
                    // scenes come now and then (a third of the time), figures otherwise
                    const bool scene = frand() < 0.3f;
                    do fig_ = int(frand(0, float(kFigureCount) - 0.01f));
                    while (fig_ == prev_ || ((kFigures[fig_].scene >= 1 && kFigures[fig_].scene <= 3) != scene));
                    if (kFigures[fig_].scene == 2) g_hairBow = frand() < 0.5f ? 1 : 0;
                    morph_ = 0.f;
                }
                const float lb2 = float(beats_ - figBeat_);
                if (f.scene == 2 && lb2 >= 12.f && lb2 - float(dt / std::max(0.25f, period_)) < 12.f) flash_ = 1.f;  // the bump
                if (f.scene == 3 && lb2 >= kApproachBeats - 1.f && morph_ >= 1.f) flash_ = std::max(flash_, 0.6f);
            }
            if (drop_now(a, t, dt)) { dropK_ = 1.f; flash_ = 1.f; }
            morph_ = std::min(1.f, morph_ + float(dt) / std::max(0.4f, period_ * 2.f));
            dropK_ = std::max(0.f, dropK_ - float(dt) * 0.18f);
            flash_ *= std::pow(0.04f, float(dt));
            {
                const int sc0 = kFigures[fig_].scene;
                const float lb0 = float(beats_ - figBeat_);
                // passing by: the car 0.6 figure units per beat, the horse 0.35 trotting, 0.8 galloping
                const float perBeat = sc0 == 4 ? 0.6f * (0.8f + 0.4f * a.energy) : sc0 == 5 ? (galloping(lb0) ? 0.8f : 0.35f) : 0.f;
                pass_ += float(dt) / std::max(0.25f, period_) * perBeat;
                scroll_ += float(dt) * (sc0 == 1 ? 0.07f / std::max(0.25f, period_) : (sc0 == 4 || sc0 == 5) ? perBeat * 0.12f / std::max(0.25f, period_)
                                                                                                : 0.05f + 0.1f * a.energy);
            }
            for (auto& L : lights_) L[3] *= std::pow(0.2f, float(dt));
            {  // the flight: speed with the beat and the energy
                const float sp = float(dt) * (1.2f + 2.5f * a.energy + 9.f * a.beat_env * a.beat_env + 6.f * flash_);
                for (auto& q : sparks_) {
                    q.z -= sp;
                    if (q.z < 0.5f) q = {frand(-5.f, 5.f), frand(-3.f, 3.f), frand(8.f, 10.f), frand(0, 1)};
                }
                if (a.beat && a.beat_strength > 0.45f && beatN_ % 2 == 0) rings_.push_back({9.5f, frand(0, 1)});
                for (auto& r : rings_) r[0] -= sp * 0.8f;
                rings_.erase(std::remove_if(rings_.begin(), rings_.end(), [](const auto& r) { return r[0] < 0.6f; }), rings_.end());
            }
            // camera: beats per second over the last 3 s set the pace
            while (!recent_.empty() && t - recent_.front() > 3.0) recent_.erase(recent_.begin());
            const float bps = float(recent_.size()) / 3.f;
            float target = 0;
            if (camMode_ == 1) target = camDir_ * 0.12f * bps;                     // slow orbit
            else if (camMode_ == 2) target = camDir_ * (0.35f + 0.25f * a.energy) * bps;  // fast orbit
            const int sc = kFigures[fig_].scene;
            const float lbc = float(beats_ - figBeat_);
            if (sc == 2 && lbc >= 16.f && lbc < 30.f) {  // after the bump: spinning, faster and faster, then it calms down
                const float k = (lbc - 16.f) / 14.f;
                target = camDir_ * (0.6f + 6.f * k * k) * (k < 0.85f ? 1.f : (1.f - k) / 0.15f);
            } else if (sc != 0) {
                target = 0;  // scenes: the camera mostly looks at it
            }
            yawVel_ += (target - yawVel_) * std::min(1.f, float(dt) * (sc == 2 ? 3.f : 1.5f));
            if (sc != 0 && !(sc == 2 && lbc >= 16.f && lbc < 30.f)) {
                yaw_ += (std::round(yaw_ / kPi) * kPi - yaw_) * std::min(1.f, float(dt) * 1.2f);
            } else if (camMode_ == 3) {  // swinging to and fro on the bar
                const float sw = 0.7f * std::sin(float(beats_) * kPi * 0.25f);
                yaw_ += (sw - wrapAngle(yaw_)) * std::min(1.f, float(dt) * 3.f);
            } else if (camMode_ == 0) {
                yaw_ += (std::round(yaw_ / kPi) * kPi - yaw_) * std::min(1.f, float(dt) * 0.8f);  // settle facing it
            }
            yaw_ += yawVel_ * float(dt);
            dolly_ += ((camMode_ == 2 && sc == 0 ? 0.88f : 1.f) - dolly_) * std::min(1.f, float(dt));

            // the line: the current figure (morphing from the previous one), the ring on a drop
            const float ph = float(beats_), e = a.energy;
            Pen cur, old;
            kFigures[fig_].draw(cur, ph, e, float(beats_ - figBeat_));
            constexpr int N = 900;
            std::vector<P2> pc = resample(cur.p, N);
            if (morph_ < 1.f) {
                kFigures[prev_].draw(old, ph, e, prevLb_);
                const std::vector<P2> po = resample(old.p, N);
                const float k = morph_ * morph_ * (3 - 2 * morph_);
                for (int i = 0; i < N; ++i) pc[size_t(i)] = po[size_t(i)] + (pc[size_t(i)] - po[size_t(i)]) * k;
            }
            if (dropK_ > 0.f) {
                Pen r;
                ring(r, a, ph);
                const std::vector<P2> pr = resample(r.p, N);
                const float k = std::min(1.f, dropK_ * 2.5f);
                const float kk = k * k * (3 - 2 * k);
                for (int i = 0; i < N; ++i) pc[size_t(i)] = pc[size_t(i)] + (pr[size_t(i)] - pc[size_t(i)]) * kk;
            }
            pts_ = std::move(pc);
        }

        // --- long neon trails (like Traumwelle): the line's echoes drift outwards, swirling slowly, and fade over a
        // few seconds; kept on their own layer, the halo is laid on fresh every frame
        Canvas& tr = trails_[std::clamp(v.index, 0, 1)];
        if (tr.w != w_ || tr.h != h_) { tr.resize(w_, h_); tr.clear(0xff000000u); }
        {
            const float zoom = 1.008f + 0.014f * a.beat_env + 0.02f * flash_;
            const float rot = 0.004f * std::sin(float(t) * 0.21f) + 0.003f * a.mid;
            const float swirl = 0.02f * std::sin(float(t) * 0.13f);
            tr.feedback(zoom, rot, std::pow(0.94f, v.fdt * 30.f), swirl, 0.002f + 0.003f * a.treble, float(t));
            const float d = v.fdt * 30.f;  // a slow colour drift in the trails
            tr.fade(std::pow(0.99f + 0.006f * std::sin(float(t) * 0.7f), d), std::pow(0.985f, d), std::pow(0.99f + 0.006f * std::cos(float(t) * 0.5f), d));
        }
        // --- background lights (soft, flashing on the beat; they leave trails too)
        for (const auto& L : lights_) {
            const float g = 0.1f + 0.9f * L[3];
            const float x = L[0] * w_ + v.shift(0.8f), y = L[1] * h_;
            tr.splat(x, y, (18.f + 30.f * L[3]) * u, pal(L[2]) * (0.2f * g));
            tr.splat(x, y, 5.f * u, pal(L[2]) * (0.5f * g));
        }
        {  // the flight through the space of lights (into the trails: they streak)
            const float Fz = h_ * 0.75f, ccy = h_ * 0.45f;
            auto depthOf = [](float z) { return std::clamp((z - 2.6f) / 3.f, -1.f, 1.f); };  // 3D: behind … in front
            for (const auto& q : sparks_) {
                const float k = Fz / q.z;
                const float x = w_ * 0.5f + q.x * k + v.shift(depthOf(q.z)), y = ccy + q.y * k;
                if (x < -50 || x > w_ + 50 || y < -50 || y > h_ + 50) continue;
                const float fadeIn = std::clamp((9.5f - q.z) / 2.5f, 0.f, 1.f);
                tr.splat(x, y, (2.f + 9.f / q.z) * u, pal(q.hue + float(t) * 0.03f) * (0.75f * fadeIn * (0.6f + 0.6f * a.level)));
            }
            for (const auto& r : rings_) {
                const float k = Fz / r[0];
                const float fadeIn = std::clamp((9.8f - r[0]) / 2.f, 0.f, 1.f) * std::clamp((r[0] - 0.6f) / 1.f, 0.f, 1.f);
                tr.circle(w_ * 0.5f + v.shift(depthOf(r[0])), ccy, 1.4f * k, (1.f + 3.f / r[0]) * u, pal(r[1]) * (0.45f * fadeIn));
            }
        }
        std::copy(tr.px.begin(), tr.px.end(), c.px.begin());

        // --- the ground beyond the figure: gentle hills (beyond the screen edges, for when the camera turns)
        const float pulse = 1.f + 0.05f * a.beat_env * (0.5f + a.energy);  // the figure breathes with the beat
        const float H = h_ * 0.52f * pulse * dolly_, base = h_ * 0.8f, cx = w_ * 0.5f, cy = h_ * 0.5f;
        // the plane of the line seen by a camera circling round it: x on the plane → depth by the yaw
        const float cyaw = std::cos(yaw_), syaw = std::sin(yaw_), D = 1.8f * float(w_);
        auto proj = [&](float sx, float sy, float& ox, float& oy) {
            const float x = sx - cx, z = x * syaw;
            const float k = D / std::max(0.3f * D, D + z);
            ox = cx + x * cyaw * k;
            oy = cy + (sy - cy) * k;
            return z / D;
        };
        auto hill = [&](float sx) { return 0.035f * h_ * (std::sin(sx / w_ * 7.f + scroll_ * 6.f) + 0.6f * std::sin(sx / w_ * 13.f - scroll_ * 4.f)); };
        const float x0 = cx - kHalf * H, x1 = cx + kHalf * H;
        if (bloom_.w != w_ / 4 || bloom_.h != h_ / 4) bloom_.resize(w_ / 4, h_ / 4);
        bloom_.clear(0xff000000u);
        // the line stays thin and bright; the light is a wide, soft glow around it (bloom), brighter on the beat
        const float haloR = 0.9f * u, glowR = (2.6f + 1.2f * a.beat_env) * u, coreR = (1.5f + 0.5f * a.beat_env) * u;
        const float bright = 0.7f + 0.4f * a.level + 0.5f * a.beat_env + 0.6f * flash_;
        auto seg = [&](float ax, float ay, float bx, float by, float hue, float d) {
            const Rgb col = pal(hue);
            float px0, py0, px1, py1;
            const float z = proj(ax, ay, px0, py0);
            if (proj(bx, by, px1, py1) < -0.6f || z < -0.6f) return;  // behind / right at the camera
            // the ground fades out far to the sides (its ends never show when the camera turns)
            const float far = std::max(0.f, std::abs(ax - cx) / float(w_) - 0.8f);
            const float fade = std::max(0.f, 1.f - far * 0.6f);
            if (fade <= 0.f) return;
            const float dd = d + 2.f * z;  // 3D: nearer / farther with the camera's turn
            bloom_.line((px0 + v.shift(dd)) * 0.25f, py0 * 0.25f, (px1 + v.shift(dd)) * 0.25f, py1 * 0.25f, haloR, col * (0.9f * bright * fade));
            tr.line(px0 + v.shift(dd), py0, px1 + v.shift(dd), py1, coreR * 1.2f, col * (0.28f * bright * fade));  // into the trails
            c.line(px0 + v.shift(dd), py0, px1 + v.shift(dd), py1, glowR, col * (0.36f * bright * fade));
            c.line(px0 + v.shift(dd), py0, px1 + v.shift(dd), py1, coreR, (col * 0.5f + Rgb{255, 255, 255} * 0.5f) * (bright * fade));
        };
        // (the hills fade into the figure's ground at x0 / x1)
        auto ramp = [&](float sx) { const float dd = std::min(std::abs(sx - x0), std::abs(sx - x1)); return std::min(1.f, dd / (0.15f * w_)); };
        const float hue0 = float(t) * 0.04f;
        for (float sx = -1.9f * float(w_); sx < x0; sx += 12.f * u) {
            const float nx = std::min(x0, sx + 12.f * u);
            seg(sx, base - hill(sx) * ramp(sx), nx, base - hill(nx) * ramp(nx), hue0 + sx / w_ * 0.3f, 0.2f);
        }
        for (float sx = x1; sx < 2.9f * float(w_); sx += 12.f * u) {
            const float nx = std::min(2.9f * float(w_), sx + 12.f * u);
            seg(sx, base - hill(sx) * ramp(sx), nx, base - hill(nx) * ramp(nx), hue0 + sx / w_ * 0.3f, 0.2f);
        }
        // --- drive / ride: things passing by along the whole ground (they rise out of the ground line)
        if (const int sc = kFigures[fig_].scene; sc == 4 || sc == 5) {
            const float spacing = sc == 4 ? 0.95f : 0.8f, span = 3.2f;
            for (int k = int(std::floor((pass_ - span) / spacing)); k <= int(std::ceil((pass_ + span) / spacing)); ++k) {
                const float X = float(k) * spacing - pass_ + 0.25f * (hash2(k, 11) - 0.5f);
                const float shrink = std::clamp((std::abs(X) - 0.5f) / 0.3f, 0.f, 1.f);  // not through the car / horse
                if (shrink <= 0.f) continue;
                const float hsh = hash2(k, sc);
                const int kind = sc == 4 ? (hsh < 0.35f ? 0 : hsh < 0.6f ? 2 : hsh < 0.8f ? 3 : 1)
                                         : (hsh < 0.3f ? 0 : hsh < 0.55f ? 1 : hsh < 0.8f ? 4 : 5);
                const float size = (0.7f + 0.6f * hash2(k, 5)) * shrink * shrink * (3 - 2 * shrink);
                Pen o;
                roadside(o, kind, 0.04f * std::sin(float(t) * 1.3f + float(k)));
                const float sx0 = cx + X * H;
                const float gy = std::abs(X) * H < kHalf * H ? 0.f : hill(sx0) * ramp(sx0);
                for (size_t i = 1; i < o.p.size(); ++i) {
                    const P2 q0 = o.p[i - 1], q1 = o.p[i];
                    seg(sx0 + q0.x * size * H, base - gy - q0.y * size * H, sx0 + q1.x * size * H, base - gy - q1.y * size * H,
                        hue0 + 0.3f * sx0 / float(w_) + 0.1f, 0.4f);
                }
            }
        }
        // --- the figure part of the line (in front, a little nearer in 3D)
        for (size_t i = 1; i < pts_.size(); ++i) {
            const P2 p0 = pts_[i - 1], p1 = pts_[i];
            const float hue = hue0 + 0.3f * (cx + p0.x * H) / w_;
            seg(cx + p0.x * H, base - p0.y * H, cx + p1.x * H, base - p1.y * H, hue, -0.2f - 0.3f * std::min(1.f, p0.y));
        }
        // --- bloom: the quarter-resolution line blurred and added as the neon halo
        neon::bloom_add(bloom_, c, blurTmp_, std::max(2, int(7.f * u + 0.5f)), 1.f + 1.1f * a.beat_env + 1.2f * flash_);
    }
};

}  // namespace

std::unique_ptr<Effect> make_oneline() { return std::make_unique<OneLine>(); }

}  // namespace visualtv::viz::fx
