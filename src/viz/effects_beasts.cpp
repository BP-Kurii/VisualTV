// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Fire beasts: animals drawn as neon outlines (several lines: contour plus inner drawing – eyes, rosettes, feathers)
// that burn – flames lick up from their lines, stronger with the bass; on a drop the whole animal goes up in flames
// and the eyes glow. Each animal has its own background and its own moves, all on the beat:
//   leopard – sprints (a rotary gallop, one stride per beat) or stalks, low, head forward; a savanna at night with a
//             big moon, acacias and grass passing by
//   falcon  – a kestrel hovering (neon.hpp), wing beat on the beat, banking and turning its head; a night sky with
//             drifting clouds
// The animal changes every 16 bars. Rising embers, a heat haze over everything.
#include "viz/fxutil.hpp"
#include "viz/neon.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace visualtv::viz::fx {

namespace {

using neon::P2;
constexpr float kPi = 3.14159265f;
using Stroke = std::vector<P2>;

// --- drawing helpers (scene units: x right, y up, the ground at y = 0)

Stroke smooth(const std::vector<P2>& c, int per = 5) {
    Stroke s{c.front()};
    neon::catmull_rom(s, c, per);
    return s;
}
P2 nrm(P2 v) { const float l = std::hypot(v.x, v.y) + 1e-6f; return {-v.y / l, v.x / l}; }

// A tapered limb as an outline: the joints, a width at each joint; both edges plus a rounded end (a paw / tip).
Stroke limbOutline(const std::vector<P2>& j, const std::vector<float>& w, float endR) {
    std::vector<P2> left, right;
    for (size_t i = 0; i < j.size(); ++i) {
        const P2 d = i + 1 < j.size() ? j[i + 1] - j[i] : j[i] - j[i - 1];
        const P2 n = nrm(d);
        left.push_back(j[i] + n * (w[i] * 0.5f));
        right.push_back(j[i] - n * (w[i] * 0.5f));
    }
    Stroke s = smooth(left, 4);
    // the rounded end
    const P2 e = j.back(), d = j.back() - j[j.size() - 2];
    const float a0 = std::atan2(d.y, d.x) + kPi * 0.5f;
    for (int i = 0; i <= 8; ++i) {
        const float a = a0 - kPi * float(i) / 8.f;
        s.push_back({e.x + endR * std::cos(a), e.y + endR * std::sin(a)});
    }
    std::reverse(right.begin(), right.end());
    Stroke r = smooth(right, 4);
    s.insert(s.end(), r.begin(), r.end());
    return s;
}

Stroke ring(P2 c, float rx, float ry, float a0 = 0.f, float a1 = 2.f * kPi, int n = 18) {
    Stroke s;
    for (int i = 0; i <= n; ++i) {
        const float a = a0 + (a1 - a0) * float(i) / float(n);
        s.push_back({c.x + rx * std::cos(a), c.y + ry * std::sin(a)});
    }
    return s;
}

struct Beast {
    std::vector<Stroke> lines;  // the animal (bright)
    std::vector<Stroke> fine;   // inner drawing (a little dimmer)
    std::vector<P2> eyes;       // they glow on a drop
    std::vector<P2> fuel;       // where the flames come out (points along the contour)
};

void addFuel(Beast& b, const Stroke& s, int every = 2) {
    for (size_t i = 0; i < s.size(); i += size_t(every)) b.fuel.push_back(s[i]);
}

// --- the leopard (side view, facing right). gait 0…1: the stride; run 1 = sprint, 0 = stalk (low, slow).
// A skeleton – hip, shoulder, the spine bending with the stride, legs with three segments – gives the outline: the
// back, the belly, the head with ears, eye, nose and whiskers, the long tail, four legs (the far ones thinner), and
// rosettes spread over the body that move with it.
Beast leopard(float gait, float run, float x0, float sway) {
    Beast b;
    const float T = kTau * gait;
    const float flex = std::sin(T);                    // + gathered (legs under the body), − stretched
    const float bodyY = (0.62f + 0.05f * std::sin(T * 2.f + 0.6f)) * run + 0.52f * (1.f - run);
    const float len = 0.74f + 0.12f * (-flex) * run;    // hip – shoulder
    const P2 hip{x0 - len * 0.5f, bodyY + 0.03f * flex * run};
    const P2 sh{x0 + len * 0.5f, bodyY - 0.02f * flex * run + 0.02f * (1.f - run)};
    const float arch = 0.07f * std::max(0.f, flex) * run;  // the back arches when the legs gather
    // legs (angles from straight down, + = forward)
    auto leg = [&](P2 top, float a1, float l1, float a2, float l2, float a3, float l3) {
        std::vector<P2> j{top};
        P2 p = top;
        for (auto [a, l] : {std::pair{a1, l1}, std::pair{a2, l2}, std::pair{a3, l3}}) {
            p = p + P2{std::sin(a) * l, -std::cos(a) * l};
            j.push_back(p);
        }
        for (auto& q : j) q.y = std::max(q.y, 0.025f);
        return j;
    };
    auto hindLeg = [&](float ph, float far) {
        const float s = std::sin(kTau * ph) * (0.25f + 0.45f * run), c = std::cos(kTau * ph);
        const float a1 = 0.15f + s;                              // thigh
        const float a2 = a1 - 1.0f - 0.35f * std::max(0.f, c) * run;  // shin back
        const float a3 = a2 + 1.15f + 0.3f * std::max(0.f, -c) * run;  // the long foot forward
        const auto j = leg(hip + P2{0.04f, -0.06f}, a1, 0.3f, a2, 0.28f, a3, 0.2f);
        return limbOutline(j, {0.2f * far, 0.11f * far, 0.07f * far, 0.06f * far}, 0.04f * far);
    };
    auto frontLeg = [&](float ph, float far) {
        const float s = std::sin(kTau * ph) * (0.25f + 0.5f * run), c = std::cos(kTau * ph);
        const float a1 = -0.25f + s;                             // upper arm
        const float a2 = a1 + 0.35f + 0.6f * std::max(0.f, c) * run;   // forearm
        const float a3 = a2 + 0.4f + 0.9f * std::max(0.f, c) * run;    // paw flips forward when it swings
        const auto j = leg(sh + P2{-0.02f, -0.1f}, a1, 0.28f, a2, 0.3f, a3, 0.1f);
        return limbOutline(j, {0.17f * far, 0.1f * far, 0.07f * far, 0.065f * far}, 0.045f * far);
    };
    // the rotary gallop: hind pair, then front pair, half a stride apart; stalking: a walk, legs alternating
    const float g = gait;
    if (run > 0.5f) {
        b.lines.push_back(hindLeg(g + 0.08f, 0.8f));   // far legs first
        b.lines.push_back(frontLeg(g + 0.58f, 0.8f));
    } else {
        b.lines.push_back(hindLeg(g + 0.5f, 0.8f));
        b.lines.push_back(frontLeg(g, 0.8f));
    }
    // the body: back from the tail root over to the withers, the neck up to the head; belly back to the hind leg
    const P2 mid = (hip + sh) * 0.5f;
    const float depthC = 0.42f, depthH = 0.34f;
    const P2 neckTop = sh + P2{0.14f, 0.24f - 0.1f * (1.f - run)};
    const P2 headC = sh + P2{0.36f, 0.22f - 0.16f * (1.f - run) + 0.02f * std::sin(T * 2.f) * run};
    Stroke back = smooth({hip + P2{-0.06f, depthH * 0.45f}, hip + P2{0.05f, depthH * 0.55f + arch * 0.5f}, mid + P2{0.f, 0.17f + arch},
                          sh + P2{-0.05f, depthC * 0.55f + arch * 0.3f}, sh + P2{0.04f, depthC * 0.6f}, neckTop, headC + P2{-0.06f, 0.08f}});
    b.lines.push_back(back);
    Stroke belly = smooth({headC + P2{-0.02f, -0.09f}, sh + P2{0.14f, -0.02f}, sh + P2{0.08f, -depthC * 0.45f}, sh + P2{-0.06f, -depthC * 0.5f},
                           mid + P2{0.f, -0.11f + 0.03f * flex * run}, hip + P2{0.12f, -depthH * 0.35f}, hip + P2{0.05f, -depthH * 0.45f}});
    b.lines.push_back(belly);
    // the rump round to the tail root
    b.lines.push_back(smooth({hip + P2{0.05f, -depthH * 0.45f}, hip + P2{-0.08f, -depthH * 0.2f}, hip + P2{-0.1f, depthH * 0.15f}, hip + P2{-0.06f, depthH * 0.45f}}));
    // the tail: long, an S that swings; thick at the root, a round tip
    {
        std::vector<P2> tj;
        const P2 root = hip + P2{-0.08f, depthH * 0.3f};
        for (int i = 0; i <= 6; ++i) {
            const float t = float(i) / 6.f;
            const float yy = (0.05f - 0.25f * t + 0.22f * t * t) * (0.6f + 0.4f * run) + 0.06f * std::sin(t * 4.f + sway) * t;
            tj.push_back(root + P2{-0.85f * t, yy - 0.12f * (1.f - run) * t});
        }
        std::vector<float> tw;
        for (int i = 0; i <= 6; ++i) tw.push_back(0.075f - 0.04f * float(i) / 6.f);
        b.lines.push_back(limbOutline(tj, tw, 0.022f));
        for (int i = 2; i <= 6; ++i) {  // rings near the tip
            const P2 q = tj[size_t(i)], n = nrm(tj[size_t(std::min(i + 1, 6))] - tj[size_t(i - 1)]);
            b.fine.push_back({q + n * (tw[size_t(i)] * 0.45f), q - n * (tw[size_t(i)] * 0.45f)});
        }
    }
    // the head: skull, forehead, muzzle to the nose, chin, jaw back to the throat; ears; eye, nose, mouth, whiskers
    {
        const float hs = 0.2f;
        auto H = [&](float x, float y) { return headC + P2{x * hs, y * hs}; };
        b.lines.push_back(smooth({H(-0.45f, 0.55f), H(-0.1f, 0.78f), H(0.35f, 0.7f), H(0.75f, 0.45f), H(1.05f, 0.2f), H(1.12f, 0.02f), H(1.05f, -0.18f),
                                  H(0.7f, -0.35f), H(0.3f, -0.55f), H(-0.15f, -0.6f), H(-0.5f, -0.45f)}));
        b.lines.push_back(smooth({H(-0.35f, 0.62f), H(-0.42f, 0.98f), H(-0.2f, 1.02f), H(-0.08f, 0.76f)}, 4));   // ear
        b.lines.push_back(smooth({H(-0.05f, 0.72f), H(0.0f, 0.98f), H(0.18f, 0.98f), H(0.22f, 0.72f)}, 4));      // far ear
        const P2 eye = H(0.42f, 0.32f);
        b.eyes.push_back(eye);
        b.lines.push_back(smooth({H(0.28f, 0.33f), H(0.42f, 0.4f), H(0.56f, 0.32f), H(0.42f, 0.26f), H(0.28f, 0.33f)}, 4));  // almond eye
        b.fine.push_back(ring(eye, 0.012f, 0.02f));                                                               // pupil
        b.fine.push_back(smooth({H(0.5f, 0.28f), H(0.62f, 0.05f), H(0.85f, -0.05f)}, 4));                          // tear line
        b.lines.push_back(smooth({H(1.0f, 0.12f), H(1.12f, 0.06f), H(1.04f, -0.04f), H(0.96f, 0.04f), H(1.0f, 0.12f)}, 3));  // nose
        b.fine.push_back(smooth({H(1.02f, -0.06f), H(0.95f, -0.2f), H(0.7f, -0.25f)}, 4));                        // mouth
        for (int k = 0; k < 3; ++k)                                                                                // whiskers
            b.fine.push_back({H(0.85f, -0.08f - 0.06f * float(k)), H(1.45f, 0.02f - 0.12f * float(k))});
        // spots on the head
        for (const P2& q : {P2{0.1f, 0.5f}, P2{0.25f, 0.6f}, P2{-0.1f, 0.35f}, P2{0.05f, 0.15f}, P2{0.6f, 0.55f}})
            b.fine.push_back(ring(H(q.x, q.y), 0.008f, 0.008f, 0, 2 * kPi, 8));
    }
    // near legs on top
    if (run > 0.5f) {
        b.lines.push_back(hindLeg(g, 1.f));
        b.lines.push_back(frontLeg(g + 0.5f, 1.f));
    } else {
        b.lines.push_back(hindLeg(g, 1.f));
        b.lines.push_back(frontLeg(g + 0.5f, 1.f));
    }
    // rosettes: broken rings over the body, placed in the body's frame (along hip → shoulder, across its depth)
    for (int i = 0; i < 22; ++i) {
        const float u = 0.04f + 0.92f * hash2(i, 3), v = -0.6f + 1.2f * hash2(i, 7);
        const P2 base = hip + (sh - hip) * u;
        const float depth = depthH + (depthC - depthH) * u;
        const P2 c = base + P2{0.f, v * depth * 0.45f + arch * (1.f - std::abs(2.f * u - 1.f)) * 0.6f};
        const float r = 0.026f + 0.01f * hash2(i, 9);
        const float a0 = kTau * hash2(i, 11);
        for (int k = 0; k < 3; ++k) b.fine.push_back(ring(c, r, r * 0.85f, a0 + float(k) * 2.1f, a0 + float(k) * 2.1f + 1.4f, 5));
    }
    for (const auto& s : b.lines) addFuel(b, s, 1);
    return b;
}

// --- the falcon: the hovering kestrel as several lines – wings, head, body and tail – with feathers drawn in
Beast falcon(float down, float look, float rot, P2 c0, float S) {
    Beast b;
    const neon::Kestrel k = neon::kestrel_hover(down, look);
    auto T = [&](P2 q) { return P2{c0.x + S * (q.x * std::cos(rot) - q.y * std::sin(rot)), c0.y + S * (q.x * std::sin(rot) + q.y * std::cos(rot))}; };
    auto tr = [&](const std::vector<P2>& v) { std::vector<P2> o; for (const P2& q : v) o.push_back(T(q)); return o; };
    auto cat = [&](std::initializer_list<const std::vector<P2>*> parts, bool sm) {
        std::vector<P2> all;
        for (auto* p : parts) for (const P2& q : *p) all.push_back(T(q));
        return sm ? smooth(all, 3) : Stroke(all);
    };
    // the wings: leading edge, fingered tip, trailing edge back to the body
    std::vector<P2> lRev(k.leftLead.rbegin(), k.leftLead.rend());  // (shoulder → tip)
    std::vector<P2> ltRev(k.leftTip.rbegin(), k.leftTip.rend()), lTrRev(k.leftTrail.rbegin(), k.leftTrail.rend());
    b.lines.push_back(cat({&k.leftLead}, true));
    b.lines.push_back(cat({&ltRev, &lTrRev}, false));
    b.lines.push_back(cat({&k.rightLead}, true));
    b.lines.push_back(cat({&k.rightTip, &k.rightTrail}, false));
    // feathers: lines from the wing's middle towards the trailing edge
    for (int side = 0; side < 2; ++side) {
        const auto& lead = side ? k.rightLead : k.leftLead;
        const auto& trail = side ? k.rightTrail : k.leftTrail;
        // (left: lead runs tip → shoulder, trail body → tip; right the other way round)
        for (int i = 1; i < 5; ++i) {
            const float f = float(i) / 5.f;
            const size_t li = size_t(std::lround(side ? f * 6.f : (1.f - f) * 6.f)), ti = size_t(std::lround(side ? (1.f - f) * 5.f : f * 5.f));
            const P2 a = lead[li], z = trail[ti];
            b.fine.push_back({T(a + (z - a) * 0.3f), T(a + (z - a) * 0.9f)});
        }
    }
    // head, eyes, beak
    b.lines.push_back(smooth(tr(k.head), 4));
    b.lines.push_back(smooth({T(k.neckL), T({-0.11f, 0.12f}), T({0.f, 0.07f}), T({0.11f, 0.12f}), T(k.neckR)}, 4));  // throat
    for (const P2& e : {k.eyeL, k.eyeR}) {
        b.eyes.push_back(T(e));
        b.lines.push_back(ring(T(e), k.eyeRadius * S, k.eyeRadius * S));
        b.fine.push_back(ring(T(e), k.eyeRadius * S * 0.4f, k.eyeRadius * S * 0.4f, 0, 2 * kPi, 8));
    }
    b.lines.push_back(tr(k.beak));
    // body: flanks, legs, the fanned tail
    b.lines.push_back(smooth(tr(k.flankR), 3));
    b.lines.push_back(smooth(tr(k.flankL), 3));
    b.lines.push_back(tr(k.legR));
    b.lines.push_back(tr(k.legL));
    b.lines.push_back(tr(k.tail));
    for (int i = 0; i < 6; ++i)  // streaks on the chest
        b.fine.push_back({T({-0.07f + 0.028f * float(i), 0.04f - 0.03f * float(i % 2)}), T({-0.07f + 0.028f * float(i), -0.02f - 0.03f * float(i % 2)})});
    for (int bar = 0; bar < 2; ++bar) {  // the bars across the tail
        const float r = bar ? 0.33f : 0.25f;
        Stroke s;
        for (int i = 0; i <= 10; ++i) {
            const float a = -0.55f + 1.1f * float(i) / 10.f;
            s.push_back(T({r * std::sin(-a), -0.2f - r * std::cos(a)}));
        }
        b.fine.push_back(s);
    }
    for (const auto& s : b.lines) addFuel(b, s, 1);
    return b;
}

class FireBeasts : public Effect {
    int w_ = 0, h_ = 0, gw_ = 0, gh_ = 0;
    float u_ = 1;
    int beast_ = 0, mode_ = 0;           // 0 falcon, 1 leopard; leopard: 0 sprint, 1 stalk
    double beats_ = 0, lastBeat_ = -1, beastBeat_ = 0;
    float period_ = 0.5f, dropK_ = 0, flash_ = 0, hue_ = 0, time_ = 0, scroll_ = 0;
    float runK_ = 1.f;                   // leopard: sprint 1 … stalk 0 (eased)
    std::vector<float> heat_, heat2_;    // the flames (quarter resolution)
    NoiseTex noise_;
    Canvas bloom_;
    std::vector<float> blurTmp_;
    std::vector<std::array<float, 5>> embers_;  // x, y, vy, life, hue
    std::vector<std::array<float, 3>> stars_;
    Beast cur_;

    float& Hc(int x, int y) { return heat_[size_t(y) * size_t(gw_) + size_t(x)]; }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        gw_ = std::max(64, w / 4);
        gh_ = std::max(36, h / 4);
        heat_.assign(size_t(gw_) * size_t(gh_), 0.f);
        heat2_ = heat_;
        noise_ = NoiseTex::make(256, 4, 41);
        stars_.clear();
        for (int i = 0; i < 160; ++i) stars_.push_back({frand(0, 1), frand(0, 0.62f), frand(0, 1)});
        embers_.clear();
        beast_ = int(frand(0, 1.99f));
        if (const char* f = std::getenv("VISUALTV_BEAST"); f && *f) beast_ = std::clamp(std::atoi(f), 0, 1);  // calibration aid
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float u = u_;
        const float H = h_ * 0.5f, base = h_ * 0.8f, cx = w_ * 0.5f;
        auto S = [&](P2 q, float d) { return P2{cx + q.x * H + v.shift(d), base - q.y * H}; };
        if (v.primary) {
            const float fdt = float(dt);
            time_ += fdt;
            hue_ += fdt * 0.01f;
            if (a.beat) {
                if (lastBeat_ >= 0) period_ = std::clamp(float(t - lastBeat_), 0.25f, 1.2f) * 0.3f + period_ * 0.7f;
                lastBeat_ = t;
                beats_ = std::floor(beats_) + 1.0;
            } else {
                beats_ += dt / std::max(0.25f, period_);
                beats_ = std::min(beats_, std::floor(beats_) + 0.999);
            }
            const float lb = float(beats_ - beastBeat_);
            if (lb >= 64.f) {  // a new animal every 16 bars
                beast_ = 1 - beast_;
                beastBeat_ = beats_;
            }
            if (beast_ == 1) {  // the leopard sprints when it's loud, stalks when it's calm (with a bar of hysteresis)
                const int want = a.energy > 0.55f ? 0 : 1;
                if (want != mode_ && int(beats_) % 4 == 0) mode_ = want;
                runK_ += ((mode_ == 0 ? 1.f : 0.f) - runK_) * std::min(1.f, fdt * 1.5f);
                scroll_ += fdt / std::max(0.25f, period_) * (0.18f + 0.62f * runK_);  // the land passes by
            }
            if (drop_now(a, t, dt)) { dropK_ = 1.f; flash_ = 1.f; }
            dropK_ = std::max(0.f, dropK_ - fdt * 0.25f);
            flash_ *= std::pow(0.05f, fdt);
            // the animal now
            const float ph = float(beats_);
            if (beast_ == 1) {
                const float gait = runK_ > 0.5f ? ph - std::floor(ph) : 0.5f * ph - std::floor(0.5f * ph);  // a walk: a stride per 2 beats
                cur_ = leopard(gait, runK_, 0.05f, ph * 1.3f);
            } else {
                const int seg = int(lb / 8.f);
                static const float kTilt[] = {0.f, 0.12f, -0.08f, 0.18f};
                static const float kLook[] = {0.f, 1.f, -0.6f, 0.7f};
                const float tr = std::clamp((lb - float(seg) * 8.f - 6.f) / 2.f, 0.f, 1.f), kk = tr * tr * (3 - 2 * tr);
                const float rot = kTilt[seg % 4] + (kTilt[(seg + 1) % 4] - kTilt[seg % 4]) * kk;
                const float look = kLook[seg % 4] + (kLook[(seg + 1) % 4] - kLook[seg % 4]) * kk;
                const float rate = a.energy > 0.6f ? 2.f : 1.f;
                const float fr = ph * rate - std::floor(ph * rate);
                const float down = fr < 0.45f ? std::sin(fr / 0.45f * kPi * 0.5f) : std::cos((fr - 0.45f) / 0.55f * kPi * 0.5f);
                cur_ = falcon(down, look, rot, {0.f, 0.66f - 0.03f * down}, 1.0f);
            }
            // --- the flames: rise with a flickering wobble, cool; fed along the contour (more with the bass, all on a drop)
            {
                heat2_ = heat_;
                const float steps = std::max(0.f, fdt * 30.f);
                const float rise = 2.f * steps, wob = (1.f + 1.2f * a.treble) * steps;
                const float cool = std::pow(0.95f - 0.03f * (1.f - a.level), steps);
                parallel_rows(gh_, [&](int y0, int y1) {
                    for (int y = y0; y < y1; ++y)
                        for (int x = 0; x < gw_; ++x) {
                            // a broad sway (flame tongues lean together) plus a little turbulence
                            const float n = (noise_.at(float(x) * 0.12f, float(y) * 0.1f + time_ * 9.f) - 0.5f) +
                                            0.35f * (noise_.at(float(x) * 0.5f + 40.f, float(y) * 0.5f + time_ * 25.f) - 0.5f);
                            const float sx = std::clamp(float(x) + n * 2.f * wob, 0.f, float(gw_ - 1)), sy = std::min(float(y) + rise, float(gh_ - 1));
                            const int ix = int(sx), iy = int(sy);
                            const float fx = sx - float(ix), fy = sy - float(iy);
                            const int ix1 = std::min(ix + 1, gw_ - 1), iy1 = std::min(iy + 1, gh_ - 1);
                            const float* r0 = &heat2_[size_t(iy) * size_t(gw_)];
                            const float* r1 = &heat2_[size_t(iy1) * size_t(gw_)];
                            const float hv = (r0[ix] * (1 - fx) + r0[ix1] * fx) * (1 - fy) + (r1[ix] * (1 - fx) + r1[ix1] * fx) * fy;
                            heat_[size_t(y) * size_t(gw_) + size_t(x)] = hv * cool;
                        }
                });
                // smooth it a little (1-2-1 across), so the flames are tongues, not specks
                heat2_ = heat_;
                parallel_rows(gh_, [&](int y0, int y1) {
                    for (int y = y0; y < y1; ++y) {
                        const float* r = &heat2_[size_t(y) * size_t(gw_)];
                        const float* up = &heat2_[size_t(std::max(0, y - 1)) * size_t(gw_)];
                        const float* dn = &heat2_[size_t(std::min(gh_ - 1, y + 1)) * size_t(gw_)];
                        for (int x = 1; x < gw_ - 1; ++x)
                            heat_[size_t(y) * size_t(gw_) + size_t(x)] = (r[x - 1] + 2.f * r[x] + r[x + 1]) * 0.17f + (up[x] + dn[x]) * 0.16f;
                    }
                });
                const float feed = (0.2f + 0.33f * a.bass + 0.22f * a.beat_env + 0.75f * dropK_) * steps;
                for (const P2& q : cur_.fuel) {
                    const P2 s = S(q, 0.f);
                    const int gx = int(s.x / float(w_) * float(gw_)), gy = int(s.y / float(h_) * float(gh_));
                    if (gx < 2 || gy < 2 || gx >= gw_ - 2 || gy >= gh_ - 2) continue;
                    // flicker: the fuel comes and goes in patches along the outline
                    const float f = feed * (0.3f + 1.2f * smoothstep(0.3f, 0.7f, noise_.at(float(gx) * 0.25f, float(gy) * 0.25f + time_ * 6.f)));
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            float& hv = Hc(gx + dx, gy + dy);
                            hv = std::min(1.5f, hv + f * (dx == 0 && dy == 0 ? 1.f : 0.45f));
                        }
                }
            }
            // embers rising from the flames
            for (auto& e : embers_) { e[1] -= e[2] * fdt * float(h_); e[0] += std::sin(e[1] * 0.02f + e[3] * 7.f) * fdt * 20.f * u; e[3] += fdt; }
            embers_.erase(std::remove_if(embers_.begin(), embers_.end(), [](const auto& e) { return e[3] > 2.5f || e[1] < 0; }), embers_.end());
            const int spawn = int((3.f + 20.f * a.bass + 40.f * dropK_) * fdt * 10.f);
            for (int i = 0; i < spawn && !cur_.fuel.empty(); ++i) {
                const P2 s = S(cur_.fuel[size_t(frand(0, float(cur_.fuel.size()) - 0.01f))], 0.f);
                embers_.push_back({s.x, s.y, frand(0.08f, 0.25f), 0.f, frand(0, 1)});
            }
        }

        // --- background: night, stars, the moon; the savanna (leopard) or drifting clouds (falcon)
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                const float vy = float(y) / float(h_);
                const Rgb bg = Rgb{3, 2, 8} * (1.f - vy) + Rgb{12, 5, 6} * vy;
                std::fill(&c.px[size_t(y) * size_t(w_)], &c.px[size_t(y) * size_t(w_)] + w_, pack(bg));
            }
        });
        for (const auto& s : stars_) {
            const float tw = 0.5f + 0.5f * std::sin(time_ * (1.f + 2.f * s[2]) + s[2] * 20.f);
            c.splat(s[0] * w_ + v.shift(1.f), s[1] * h_, 1.3f * u, Rgb{200, 200, 255} * (0.15f + 0.25f * tw));
        }
        {  // the moon
            const float mx = w_ * 0.78f + v.shift(1.f), my = h_ * 0.2f, mr = h_ * 0.085f;
            c.splat(mx, my, mr * 2.2f, pal(hue_ + 0.5f) * 0.06f);
            c.circle(mx, my, mr, 2.f * u, Rgb{230, 220, 200} * 0.55f);
            for (int i = 0; i < 3; ++i) c.circle(mx - mr * 0.3f + mr * 0.25f * float(i), my - mr * 0.15f + mr * 0.2f * float(i % 2), mr * (0.12f + 0.05f * float(i)), 1.f * u, Rgb{200, 190, 170} * 0.25f);
        }
        auto dim = [&](const Stroke& s, float d, const Rgb& col, float r) {
            for (size_t i = 1; i < s.size(); ++i) {
                const P2 p0 = S(s[i - 1], d), p1 = S(s[i], d);
                c.line(p0.x, p0.y, p1.x, p1.y, r, col);
            }
        };
        if (beast_ == 1) {  // savanna: the horizon, acacias and grass passing by (parallax), the ground line
            const Rgb hz = pal(hue_ + 0.1f) * 0.22f;
            Stroke ground;
            for (float x = -2.f; x <= 2.f; x += 0.05f) ground.push_back({x, 0.f});
            dim(ground, 0.f, pal(hue_ + 0.05f) * 0.5f, 1.4f * u);
            Stroke hills;
            for (float x = -2.f; x <= 2.f; x += 0.05f) hills.push_back({x, 0.3f + 0.05f * std::sin(x * 3.f + scroll_ * 0.1f) + 0.03f * std::sin(x * 7.f - scroll_ * 0.1f)});
            dim(hills, 0.8f, hz, 1.2f * u);
            for (int k = 0; k < 6; ++k) {  // acacias: a trunk, a flat crown (far away: slow)
                float x = std::fmod(float(k) * 0.9f - scroll_ * 0.25f, 5.4f);
                if (x < -2.7f) x += 5.4f;
                x -= 0.0f;
                const float s2 = 0.6f + 0.4f * hash2(k, 4), by = 0.3f;
                dim({{x, by}, {x - 0.02f * s2, by + 0.18f * s2}, {x - 0.12f * s2, by + 0.3f * s2}}, 0.7f, hz * 1.2f, 1.f * u);
                dim({{x - 0.02f * s2, by + 0.18f * s2}, {x + 0.1f * s2, by + 0.29f * s2}}, 0.7f, hz * 1.2f, 1.f * u);
                dim(smooth({{x - 0.32f * s2, by + 0.3f * s2}, {x - 0.15f * s2, by + 0.36f * s2}, {x + 0.12f * s2, by + 0.37f * s2}, {x + 0.32f * s2, by + 0.3f * s2},
                            {x - 0.32f * s2, by + 0.3f * s2}}, 4), 0.7f, hz * 1.2f, 1.f * u);
            }
            for (int k = 0; k < 26; ++k) {  // grass tufts in front (fast)
                float x = std::fmod(float(k) * 0.17f - scroll_, 4.4f);
                if (x < -2.2f) x += 4.4f;
                const float hgt = 0.04f + 0.04f * hash2(k, 2);
                for (int bl = -1; bl <= 1; ++bl) dim({{x, 0.f}, {x + 0.02f * float(bl) - 0.015f, hgt * (1.f - 0.2f * std::abs(float(bl)))}}, 0.1f, pal(hue_ + 0.15f) * 0.35f, 1.f * u);
            }
        } else {  // falcon: clouds drifting by, lit by the moon
            for (int k = 0; k < 5; ++k) {
                float x = std::fmod(float(k) * 1.1f - time_ * 0.03f * (1.f + 0.3f * float(k % 3)), 5.5f);
                if (x < -2.75f) x += 5.5f;
                const float y = 0.25f + 0.7f * hash2(k, 8), s2 = 0.5f + 0.5f * hash2(k, 5);
                dim(smooth({{x - 0.5f * s2, y}, {x - 0.3f * s2, y + 0.08f * s2}, {x - 0.05f * s2, y + 0.12f * s2}, {x + 0.2f * s2, y + 0.09f * s2},
                            {x + 0.45f * s2, y + 0.02f * s2}, {x + 0.1f * s2, y - 0.01f}}, 4), 0.9f, pal(hue_ + 0.6f) * 0.2f, 1.f * u);
            }
        }

        // --- the flames (behind the animal's lines), with a heat haze
        const float flameShift = v.shift(-0.1f);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                const float gy = (float(y) + 0.5f) / float(h_) * float(gh_) - 0.5f;
                const float shim = 0.4f * std::sin(gy * 0.9f + time_ * 13.f);
                const int iy = std::clamp(int(gy), 0, gh_ - 2);
                const float fy = std::clamp(gy - float(iy), 0.f, 1.f);
                Pixel* out = &c.px[size_t(y) * size_t(w_)];
                for (int x = 0; x < w_; ++x) {
                    const float gx = (float(x) - flameShift + 0.5f) / float(w_) * float(gw_) - 0.5f + shim;
                    const int ix = std::clamp(int(gx), 0, gw_ - 2);
                    const float fx = std::clamp(gx - float(ix), 0.f, 1.f);
                    const float* r0 = &heat_[size_t(iy) * size_t(gw_)];
                    const float* r1 = r0 + gw_;
                    const float hh = (r0[ix] * (1 - fx) + r0[ix + 1] * fx) * (1 - fy) + (r1[ix] * (1 - fx) + r1[ix + 1] * fx) * fy;
                    if (hh < 0.02f) continue;
                    // fire colours (dark red → orange → yellow → white), a touch of the colour scheme
                    const float hc = std::min(hh, 1.2f);
                    auto mix = [](const Rgb& p, const Rgb& q, float k) { return p * (1.f - k) + q * k; };
                    Rgb f = hc < 0.35f ? Rgb{140, 18, 4} * (hc / 0.35f)
                          : hc < 0.7f ? mix(Rgb{140, 18, 4}, Rgb{255, 110, 10}, (hc - 0.35f) / 0.35f)
                          : hc < 1.f  ? mix(Rgb{255, 110, 10}, Rgb{255, 215, 70}, (hc - 0.7f) / 0.3f)
                                      : mix(Rgb{255, 215, 70}, Rgb{255, 250, 225}, (hc - 1.f) / 0.2f);
                    f = f * 0.8f + pal(hue_ + 0.1f) * (0.2f * std::min(1.f, hc));
                    const Rgb q = unpack(out[x]);
                    out[x] = pack(q.r + f.r, q.g + f.g, q.b + f.b);
                }
            }
        });
        for (const auto& e : embers_) {
            const float k = 1.f - e[3] / 2.5f;
            c.splat(e[0] + v.shift(-0.3f), e[1], (1.5f + 2.f * k) * u, (pal(hue_ + 0.2f + 0.1f * e[4]) * 1.2f + Rgb{255, 200, 120} * 0.4f) * k);
        }

        // --- the animal: neon lines (thin, bright) + halo
        if (bloom_.w != w_ / 4 || bloom_.h != h_ / 4) bloom_.resize(w_ / 4, h_ / 4);
        bloom_.clear(0xff000000u);
        const float bright = 0.85f + 0.35f * a.level + 0.4f * a.beat_env + 0.5f * flash_;
        auto neonStroke = [&](const Stroke& s, float d, float core, float hue, float k) {
            const Rgb col = pal(hue);
            for (size_t i = 1; i < s.size(); ++i) {
                const P2 p0 = S(s[i - 1], d), p1 = S(s[i], d);
                c.line(p0.x, p0.y, p1.x, p1.y, (2.4f + 1.f * a.beat_env) * u, col * (0.35f * bright * k));
                c.line(p0.x, p0.y, p1.x, p1.y, core * u, (col * 0.45f + Rgb{255, 255, 255} * 0.55f) * (bright * k));
                bloom_.line(p0.x * 0.25f, p0.y * 0.25f, p1.x * 0.25f, p1.y * 0.25f, 0.9f * u, col * (0.9f * bright * k));
            }
        };
        const float hueA = hue_ + 0.55f;
        for (const auto& s : cur_.lines) neonStroke(s, -0.25f, 1.5f, hueA, 1.f);
        for (const auto& s : cur_.fine) neonStroke(s, -0.25f, 1.1f, hueA + 0.08f, 0.7f);
        for (const P2& e : cur_.eyes) {  // the eyes glow (blaze on a drop)
            const P2 p = S(e, -0.25f);
            c.splat(p.x, p.y, (5.f + 14.f * dropK_ + 4.f * a.beat_env) * u, Rgb{255, 120, 40} * (0.6f + 1.2f * dropK_));
            c.splat(p.x, p.y, 2.5f * u, Rgb{255, 240, 200} * (0.8f + dropK_));
        }
        neon::bloom_add(bloom_, c, blurTmp_, std::max(2, int(6.f * u + 0.5f)), 1.1f + 1.f * a.beat_env + 1.2f * flash_);
    }
};

}  // namespace

std::unique_ptr<Effect> make_firebeasts() { return std::make_unique<FireBeasts>(); }

}  // namespace visualtv::viz::fx
