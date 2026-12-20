// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Dance floor: silhouette dancers (3D skeletons, rim-lit by the stage lights) dance to the beat on a floor of
// light tiles. The dance follows the song's style (viz/style.hpp: genre tag or estimated from the audio):
//   club       – a crowd: bounce, step-touch, fist pump, disco point, running man, hip roll; all jump on the drop
//   breakdance – 1 … 5 b-boys: toprock, robot, arm thread, six-step, windmill, turtle, freeze, headspin; in sync
//                or in canon; hard camera cuts every 8 beats and "bullet time" on the drop (dancer frozen mid-air,
//                the camera circles him)
//   latin      – lambada couples, legs interlocked, his hands on her hips, she shakes her hips; she spins; dip
//   tango      – one or two couples: promenade, sharp head turns, gancho; dip on the drop
//   headbang   – a row of metalheads: nodding, circling from a half squat, whipping sideways, air guitar; hair flies
//   slow       – couples swaying and slowly turning, his hands on her waist, hers on his shoulders
//   jumpstyle  – hops on one leg with the other kicking: left-left-left, right-right, kick; now and then a turn
//   pop        – a solo dancer (with backing dancers): hip shakes, "pyramid" body wave, turns with the back to the
//                camera, hands sliding down the body, belly-dance shimmy
// Poses are procedural functions of the beat phase, so every move lands on the beat. Couples' hands are placed
// on the partner with two-bone IK; their legs are tuned so that the partners don't pass through each other.
#include "viz/fxutil.hpp"
#include "viz/style.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace visualtv::viz::fx {

namespace {

constexpr float kPi = 3.14159265f;
Rgb mixc(const Rgb& a, const Rgb& b, float k) { return a * (1 - k) + b * k; }
float ease(float u) { u = std::clamp(u, 0.f, 1.f); return u * u * (3 - 2 * u); }
float wrapAngle(float a) { return std::remainder(a, kTau); }

// ------------------------------------------------------------------------------------------- skeleton ---
// Body-local frame: x to the side (index 1 limbs, "R"), y up, z forward. Directions are unit vectors; the
// forward kinematics turns them into joints.
struct Pose {
    V3 spine{0, 1, 0}, head{0, 1, 0};
    V3 uarm[2]{{-0.2f, -1, 0}, {0.2f, -1, 0}}, farm[2]{{-0.1f, -1, 0.1f}, {0.1f, -1, 0.1f}};
    V3 thigh[2]{{-0.05f, -1, 0}, {0.05f, -1, 0}}, shin[2]{{-0.03f, -1, 0}, {0.03f, -1, 0}};
    V3 pelvis{0, 0, 0};                  // offset from the standing position (m), in the facing frame
    float yaw = 0, pitch = 0, roll = 0;  // whole-body rotation around the pelvis
    float twist = 0;                     // rotation around the body's own long axis (applied first: windmill)
    float hipTilt = 0;                   // hip line tilted sideways (one hip up): hip shake
};

// a limb pointing down, raised sideways by `side` (outwards, mirrored per side s = −1 / +1) and swung forward
// by `fwd` (radians)
V3 limb(float side, float fwd, int s) {
    const float th = side * float(s), ct = std::cos(th), st = std::sin(th);
    V3 d{st, -ct, 0};
    const float cf = std::cos(-fwd), sf = std::sin(-fwd);
    return V3{d.x, d.y * cf - d.z * sf, d.y * sf + d.z * cf}.norm();
}
// direction given for the "+x" side, mirrored for the other one
V3 side(V3 d, int s) { return V3{d.x * float(s), d.y, d.z}.norm(); }
V3 lerp(const V3& a, const V3& b, float k) { return (a * (1 - k) + b * k).norm(); }
Pose blend(const Pose& a, const Pose& b, float k) {
    Pose p;
    p.spine = lerp(a.spine, b.spine, k); p.head = lerp(a.head, b.head, k);
    for (int i = 0; i < 2; ++i) {
        p.uarm[i] = lerp(a.uarm[i], b.uarm[i], k); p.farm[i] = lerp(a.farm[i], b.farm[i], k);
        p.thigh[i] = lerp(a.thigh[i], b.thigh[i], k); p.shin[i] = lerp(a.shin[i], b.shin[i], k);
    }
    p.pelvis = a.pelvis * (1 - k) + b.pelvis * k;
    auto ang = [k](float x, float y) { return x + wrapAngle(y - x) * k; };  // the short way round
    p.yaw = ang(a.yaw, b.yaw); p.pitch = ang(a.pitch, b.pitch); p.roll = ang(a.roll, b.roll); p.twist = ang(a.twist, b.twist);
    p.hipTilt = a.hipTilt + (b.hipTilt - a.hipTilt) * k;
    return p;
}

enum J { Pelvis, Chest, Neck, Head, ShL, ElL, HaL, ShR, ElR, HaR, HipL, KnL, FtL, HipR, KnR, FtR, Seat, kJoints };

struct Body {
    std::array<V3, kJoints> j;
    V3 fwd, side;  // the pelvis' forward and sideways (+x) direction
};

// world joints of a dancer standing at `base`, facing `face` (radians around y, 0 = towards +z)
Body solve(const Pose& p, const V3& base, float face, float scale) {
    const float yaw = face + p.yaw;
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(p.pitch), sp = std::sin(p.pitch), cr = std::cos(p.roll),
                sr = std::sin(p.roll), ct = std::cos(p.twist), st = std::sin(p.twist);
    auto R = [&](V3 v) {  // twist (y), roll (z), pitch (x), yaw (y)
        v = {v.x * ct + v.z * st, v.y, -v.x * st + v.z * ct};
        v = {v.x * cr - v.y * sr, v.x * sr + v.y * cr, v.z};
        v = {v.x, v.y * cp - v.z * sp, v.y * sp + v.z * cp};
        return V3{v.x * cy + v.z * sy, v.y, -v.x * sy + v.z * cy};
    };
    Body b;
    const float s = scale;
    // pelvis offset is in the facing frame (not pitched/rolled), so a b-boy can drop down and stay put
    const V3 po{p.pelvis.x * std::cos(face) + p.pelvis.z * std::sin(face), p.pelvis.y, -p.pelvis.x * std::sin(face) + p.pelvis.z * std::cos(face)};
    b.j[Pelvis] = base + V3{0, 0.98f * s, 0} + po * s;
    b.j[Chest] = b.j[Pelvis] + R(p.spine) * (0.5f * s);
    b.j[Neck] = b.j[Chest] + R(p.spine) * (0.08f * s);
    b.j[Head] = b.j[Neck] + R(p.head) * (0.14f * s);
    const V3 sd = R(V3{1, 0, 0}), hipSide = R(V3{std::cos(p.hipTilt), std::sin(p.hipTilt), 0});
    b.side = sd;
    b.fwd = R(V3{0, 0, 1});
    for (int k = 0; k < 2; ++k) {
        const float sg = k == 0 ? -1.f : 1.f;
        const int sh = k == 0 ? ShL : ShR;
        b.j[sh] = b.j[Chest] + sd * (0.19f * s * sg) - R(p.spine) * (0.03f * s);
        b.j[sh + 1] = b.j[sh] + R(p.uarm[k]) * (0.29f * s);
        b.j[sh + 2] = b.j[sh + 1] + R(p.farm[k]) * (0.27f * s);
        const int hp = k == 0 ? HipL : HipR;
        b.j[hp] = b.j[Pelvis] + hipSide * (0.1f * s * sg);
        b.j[hp + 1] = b.j[hp] + R(p.thigh[k]) * (0.45f * s);
        b.j[hp + 2] = b.j[hp + 1] + R(p.shin[k]) * (0.45f * s);
    }
    // the seat: behind and a little below the pelvis, between the hips (so it follows the hip shake)
    b.j[Seat] = (b.j[HipL] + b.j[HipR]) * 0.5f - b.fwd * (0.09f * s) - R(V3{0, 1, 0}) * (0.06f * s);
    return b;
}

// Two-bone IK: put arm k's hand on `target` (as far as it reaches), elbow bending outwards and down.
void reach(Body& b, int k, const V3& target, float scale) {
    const int sh = k == 0 ? ShL : ShR;
    const V3 S = b.j[sh];
    const float a = 0.29f * scale, c = 0.27f * scale;
    V3 d = target - S;
    float L = std::clamp(d.len(), 0.05f, (a + c) * 0.995f);
    d = d.norm();
    const float x = (a * a - c * c + L * L) / (2 * L), h = std::sqrt(std::max(0.f, a * a - x * x));
    V3 pole = b.side * (k == 0 ? -1.f : 1.f) + V3{0, -1, 0};
    pole = (pole - d * pole.dot(d)).norm();
    b.j[sh + 1] = S + d * x + pole * h;
    b.j[sh + 2] = S + d * L;
}

// ------------------------------------------------------------------------------------------ the moves ---
// u: phase inside the beat (0 … 1), n: beat number, var: per-dancer variation, e: energy (0 … 1)
float bounce(float u) { return std::sin(u * kPi); }  // 0 → 1 → 0 within the beat

Pose clubMove(int move, float u, int n, float var, float e) {
    Pose p;
    const float b = bounce(u), alt = (n % 2) ? 1.f : -1.f, swing = std::sin((n + u) * kPi);
    p.pelvis.y = -0.07f * b * (0.6f + e);
    p.spine = V3{0.05f * swing, 1, 0.12f + 0.06f * b}.norm();
    p.head = V3{0.08f * swing, 1, 0.25f * b}.norm();
    for (int k = 0; k < 2; ++k) {
        const int s = k ? 1 : -1;
        p.thigh[k] = limb(0.08f, 0.15f * b, s);
        p.shin[k] = limb(0.03f, -0.35f * b, s);
    }
    switch (move % 6) {
        case 0:  // bounce with arm pumps (elbows bent, fists in front)
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                p.uarm[k] = limb(0.35f, 0.5f + 0.5f * b * (k == (n % 2) ? 1.f : 0.3f), s);
                p.farm[k] = limb(0.2f, 1.6f + 0.4f * b, s);
            }
            break;
        case 1:  // step-touch side to side, arms swing
            p.pelvis.x = 0.18f * swing;
            p.thigh[0] = limb(0.08f + 0.2f * std::max(0.f, -alt) * b, 0.1f, -1);
            p.thigh[1] = limb(0.08f + 0.2f * std::max(0.f, alt) * b, 0.1f, 1);
            for (int k = 0; k < 2; ++k) { p.uarm[k] = limb(0.5f + 0.3f * b, 0.3f * swing * (k ? 1 : -1), k ? 1 : -1); p.farm[k] = limb(0.9f, 0.9f, k ? 1 : -1); }
            break;
        case 2:  // fist pump: right arm up on the beat
            p.uarm[0] = limb(0.3f, 0.8f, -1); p.farm[0] = limb(0.1f, 1.8f, -1);
            p.uarm[1] = limb(0.35f, 2.6f - 0.6f * b, 1); p.farm[1] = limb(0.2f, 2.9f - 0.3f * b, 1);
            break;
        case 3:  // disco point: diagonal up / down across the body, every beat the other way
            p.pelvis.x = 0.06f * alt;
            p.uarm[1] = alt > 0 ? limb(2.4f, 0.3f, 1) : limb(0.4f, 0.6f, -1);
            p.farm[1] = alt > 0 ? limb(2.5f, 0.3f, 1) : limb(0.6f, 0.7f, -1);
            p.uarm[0] = limb(0.3f, 0.2f, -1); p.farm[0] = limb(0.5f, 1.5f, -1);
            p.yaw = 0.25f * alt;
            break;
        case 4: {  // running man: one knee comes up while the other foot slides back, arms pump
            const int up = n % 2;
            const float k = ease(u * 1.6f);
            p.pelvis.y = -0.06f + 0.05f * b;
            p.spine = V3{0, 1, 0.18f}.norm();
            p.thigh[up] = limb(0.06f, 1.2f * (1 - k), up ? 1 : -1);
            p.shin[up] = limb(0.03f, -0.2f * (1 - k), up ? 1 : -1);
            p.thigh[1 - up] = limb(0.06f, -0.45f * k + 0.1f, up ? -1 : 1);
            p.shin[1 - up] = limb(0.03f, -0.6f * k, up ? -1 : 1);
            for (int a = 0; a < 2; ++a) {
                const int s = a ? 1 : -1;
                const float f = (a == up) ? 1.f : -0.4f;
                p.uarm[a] = limb(0.2f, 0.4f + 0.5f * f * (1 - k), s);
                p.farm[a] = limb(0.1f, 1.5f + 0.4f * f * (1 - k), s);
            }
            break;
        }
        default: {  // hip roll with the hands at the chest, shoulders shimmying
            const float a = (n + u) * kPi;
            p.pelvis.x = 0.08f * std::sin(a);
            p.pelvis.z = 0.06f * std::cos(a);
            p.hipTilt = 0.15f * std::sin(a);
            p.spine = V3{-0.1f * std::sin(a), 1, 0.05f - 0.08f * std::cos(a)}.norm();
            p.yaw = 0.12f * std::sin(u * kTau * 2.f);  // shoulder shimmy, twice per beat
            for (int k = 0; k < 2; ++k) { const int s = k ? 1 : -1; p.uarm[k] = limb(0.45f, 0.35f, s); p.farm[k] = limb(-0.6f, 1.7f, s); }
            break;
        }
    }
    p.yaw += 0.15f * std::sin(var * 7.f + n * 0.5f);
    return p;
}

Pose jumpPose(float h) {  // in the air, knees tucked, arms out (drops, bullet time)
    Pose p;
    p.pelvis.y = 0.55f * h;
    p.spine = V3{0, 1, 0.15f}.norm();
    for (int k = 0; k < 2; ++k) {
        const int s = k ? 1 : -1;
        p.uarm[k] = limb(2.2f, 0.4f, s); p.farm[k] = limb(2.6f, 0.2f, s);
        p.thigh[k] = limb(0.25f, 1.3f * h, s); p.shin[k] = limb(0.1f, -0.4f * h, s);
    }
    return p;
}

// Breakdance. Standing moves: 0 toprock, 1 robot, 7 arm thread; floor moves: 2 six-step, 3 windmill, 4 freeze,
// 5 headspin, 6 turtle.
constexpr int kBreakMoves = 8;

Pose breakMove(int move, float u, int n, float var, float e) {
    Pose p;
    const float b = bounce(u), ph = (n % 8 + u) / 8.f;  // phase over 8 beats for floor moves
    const float groove = std::sin((n + u) * kPi * 0.5f + var * 5.f);  // a slow sway under everything
    switch (move % kBreakMoves) {
        case 0: {  // toprock: cross step in front, bouncing on the half beat, arms swinging loosely
            const float alt = (n % 2) ? 1.f : -1.f, hb = std::fabs(std::sin(u * kTau));
            p.pelvis.y = -0.06f - 0.06f * hb;
            p.pelvis.x = 0.07f * alt * b;
            p.spine = V3{0.1f * alt * b, 1, 0.22f + 0.08f * hb}.norm();
            p.head = V3{0.15f * alt * b, 1, 0.3f}.norm();
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                const bool cross = (k == 0) == (alt < 0);  // this leg crosses in front of the other
                p.thigh[k] = cross ? limb(-0.4f * b, 0.55f * b + 0.1f, s) : limb(0.18f, -0.05f, s);
                p.shin[k] = cross ? limb(-0.1f, -0.5f * b, s) : limb(0.05f, -0.3f * hb, s);
                // the arm opposite to the crossing leg swings forward, the other one opens out
                const bool fwdArm = (k == 1) == (alt < 0);
                p.uarm[k] = fwdArm ? limb(0.25f, 0.6f + 0.6f * b, s) : limb(0.6f + 0.3f * b, -0.1f, s);
                p.farm[k] = fwdArm ? limb(-0.3f, 1.5f + 0.5f * b, s) : limb(0.9f + 0.3f * b, 0.6f, s);
            }
            p.yaw = 0.4f * alt * b;
            break;
        }
        case 1: {  // robot: snapping from pose to pose on the 8ths, then holding still
            static const float arms[4][4] = {{1.57f, 0.f, 0.f, 1.57f}, {0.f, 1.57f, 1.57f, 0.f}, {1.57f, 1.57f, 0.3f, 0.3f}, {2.9f, 0.2f, 0.f, 1.57f}};
            const int step = (n * 2 + (u >= 0.5f ? 1 : 0)) % 8, from = (step + 7) % 8;
            const float k = ease(std::fmod(u * 2.f, 1.f) * 5.f);  // snaps in the first fifth, then holds
            auto pose = [&](int st, int a) { return arms[(st + (st > 3 ? 1 : 0)) % 4][a]; };
            for (int a = 0; a < 2; ++a) {
                const int s = a ? 1 : -1;
                const float up0 = pose(from, a * 2), up1 = pose(step, a * 2), el0 = pose(from, a * 2 + 1), el1 = pose(step, a * 2 + 1);
                const float up = up0 + (up1 - up0) * k, el = el0 + (el1 - el0) * k;
                p.uarm[a] = limb(up > 1.f ? up : 0.15f, up > 1.f ? 0.f : 0.2f + up, s);
                p.farm[a] = limb(up > 1.f ? up - el + 0.f : 0.1f, up > 1.f ? el : 0.2f + up + el, s);
            }
            const float hk = ease(std::fmod(u * 2.f, 1.f) * 5.f);
            p.head = V3{0.5f * float((step % 3) - 1) * hk, 1, 0}.norm();
            p.yaw = 0.35f * float(((step / 2) % 3) - 1);
            p.pelvis.y = -0.04f;
            for (int k2 = 0; k2 < 2; ++k2) { p.thigh[k2] = limb(0.12f, 0.05f, k2 ? 1 : -1); p.shin[k2] = limb(0.05f, 0.f, k2 ? 1 : -1); }
            break;
        }
        case 2: {  // six-step: low on the hands, the legs walk round the body
            const float a = ph * kTau * 2.f;
            p.pelvis.y = -0.6f;
            p.spine = V3{0.25f * std::sin(a), 0.6f, 0.6f}.norm();
            p.head = V3{0.2f * std::sin(a), 0.8f, 0.6f}.norm();
            const int sup = std::sin(a) > 0 ? 0 : 1;  // the hand on the floor changes with the legs
            p.uarm[sup] = limb(0.25f, 0.7f, sup ? 1 : -1); p.farm[sup] = limb(0.1f, 0.3f, sup ? 1 : -1);
            p.uarm[1 - sup] = limb(0.9f + 0.3f * groove, 0.4f, sup ? -1 : 1); p.farm[1 - sup] = limb(0.8f, 1.2f, sup ? -1 : 1);
            for (int k = 0; k < 2; ++k) {
                const float la = a + (k ? kPi : 0.f);
                p.thigh[k] = V3{std::cos(la) * 0.9f, -0.35f, std::sin(la) * 0.9f + 0.2f}.norm();
                p.shin[k] = V3{std::cos(la + 0.7f) * 0.8f, -0.5f, std::sin(la + 0.7f) * 0.8f}.norm();
            }
            p.yaw = -a * 0.5f;
            break;
        }
        case 3: {  // windmill: lying almost flat, rolling round the long axis over back and shoulders while the
                   // body circles; the chest rocks up and down and the legs scissor in a wide V
            const float a = ph * kTau * 3.f;
            p.pelvis.y = -0.55f + 0.08f * std::sin(a);
            p.pitch = 1.3f + 0.3f * std::sin(a + 0.8f);
            p.twist = a;
            p.yaw = a * 0.35f;
            p.roll = 0.25f * std::cos(a);
            const float sc = 0.35f * std::sin(a * 2.f);
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                p.thigh[k] = limb(2.2f + sc * float(s), 0.25f * float(s) * std::cos(a), s);
                p.shin[k] = limb(2.35f + sc * float(s), 0.25f * float(s) * std::cos(a), s);
                p.uarm[k] = limb(0.5f + 0.4f * std::max(0.f, std::sin(a + float(k) * kPi)), 1.3f, s);
                p.farm[k] = limb(0.2f, 1.7f, s);
            }
            break;
        }
        case 4: {  // freeze: chair freeze, held, with a little wobble
            p.pelvis.y = -0.35f;
            p.pitch = 2.3f;
            p.roll = 0.5f + 0.04f * std::sin((n + u) * 3.f);
            p.uarm[0] = limb(0.2f, 0.f, -1); p.farm[0] = limb(0.1f, 0.f, -1);
            p.uarm[1] = limb(1.2f, 0.4f, 1); p.farm[1] = limb(1.6f, 0.2f, 1);
            p.thigh[0] = limb(0.9f, 0.6f, -1); p.shin[0] = limb(0.2f, -1.4f, -1);
            p.thigh[1] = limb(0.4f + 0.1f * groove, -0.3f, 1); p.shin[1] = limb(0.5f, 0.2f, 1);
            break;
        }
        case 5: {  // headspin: upside down, spinning, legs opening and closing
            const float a = ph * kTau * 3.f;
            p.pelvis.y = -0.05f;
            p.pitch = kPi;
            p.yaw = a;
            const float open = 0.3f + 0.35f * (0.5f + 0.5f * std::sin(a * 0.5f));
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                p.thigh[k] = limb(open, 0.f, s); p.shin[k] = limb(open + 0.1f, 0.f, s);
                p.uarm[k] = limb(0.35f, 0.3f, s); p.farm[k] = limb(0.2f, 0.f, s);
            }
            break;
        }
        case 6: {  // turtle: body horizontal, face down, balanced on the hands with the elbows in the belly,
                   // knees tucked; turns round on the spot shifting from hand to hand
            const float a = ph * kTau * 1.5f;
            p.pelvis.y = -0.5f;
            p.pitch = 1.4f;
            p.yaw = a;
            p.roll = 0.22f * std::sin((n + u) * kPi);  // weight from hand to hand on every beat
            const V3 floorDir{0, -std::cos(1.4f), std::sin(1.4f)};  // body frame direction to the floor
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                p.uarm[k] = side(V3{-0.3f, -0.85f, 0.45f}, s);
                p.farm[k] = side(V3{0.05f, floorDir.y, floorDir.z}, s);
                p.thigh[k] = limb(0.45f, 1.4f, s);
                p.shin[k] = limb(0.3f, -0.8f, s);
            }
            p.head = V3{0, 0.4f, 0.9f}.norm();
            break;
        }
        default: {  // arm thread: hands clasped behind the back, raised in jerky steps, over the head, to the front
            const int step = (n % 4) * 2 + (u >= 0.5f ? 1 : 0);  // 8 steps over 4 beats
            const float k = ease(std::fmod(u * 2.f, 1.f) * 4.f);
            // keyframes for the "+x" arm: upper arm, forearm
            static const V3 key[9][2] = {
                {{0.25f, -0.9f, -0.35f}, {-0.9f, -0.2f, -0.45f}},   // hands behind the lower back
                {{0.35f, -0.8f, -0.5f}, {-0.85f, 0.1f, -0.5f}},
                {{0.5f, -0.5f, -0.7f}, {-0.8f, 0.4f, -0.4f}},       // behind the shoulder blades
                {{0.7f, 0.1f, -0.7f}, {-0.6f, 0.75f, -0.25f}},
                {{0.6f, 0.75f, -0.25f}, {-0.6f, 0.75f, 0.1f}},      // over the head
                {{0.45f, 0.8f, 0.4f}, {-0.6f, 0.4f, 0.65f}},
                {{0.35f, 0.2f, 0.9f}, {-0.75f, -0.1f, 0.6f}},       // in front of the face
                {{0.3f, -0.4f, 0.85f}, {-0.8f, -0.1f, 0.55f}},      // in front of the chest
                {{0.25f, -0.9f, -0.35f}, {-0.9f, -0.2f, -0.45f}}};
            for (int a = 0; a < 2; ++a) {
                const int s = a ? 1 : -1;
                p.uarm[a] = side(lerp(key[step][0], key[step + 1][0], k), s);
                p.farm[a] = side(lerp(key[step][1], key[step + 1][1], k), s);
            }
            p.pelvis.y = -0.08f * b;
            p.spine = V3{0, 1, 0.15f + 0.1f * b}.norm();
            p.head = V3{0, 1, 0.15f + 0.3f * b}.norm();
            for (int k2 = 0; k2 < 2; ++k2) { p.thigh[k2] = limb(0.15f, 0.2f * b, k2 ? 1 : -1); p.shin[k2] = limb(0.05f, -0.4f * b, k2 ? 1 : -1); }
            break;
        }
    }
    (void)e;
    return p;
}

// couples: role 0 leads (man), 1 follows (woman, in a skirt). They face each other. Arms are set by IK later.
Pose latinMove(int role, float u, int n, bool drop, float dropK) {
    Pose p;
    // hips switch side on every beat (sharp, snapping into the beat); she shakes much more than he does
    const float sw = std::sin((n + u) * kPi), hips = std::copysign(std::pow(std::fabs(sw), 0.6f), sw);
    if (role == 1) {
        // her bottom shakes to the beat: the hip line tilts (one hip up), the seat pops back and twists, the
        // shoulders stay calm. Little sideways shift: his leg is between hers. She faces him, so her −x is his
        // +x: the couple sways together and the legs stay interlocked.
        p.pelvis.x = -0.04f * hips;
        p.pelvis.z = 0.03f - 0.1f * bounce(u);
        p.hipTilt = -0.32f * hips;
        p.spine = V3{0.25f * hips, 1, 0.04f + 0.06f * bounce(u)}.norm();
        p.head = V3{0.35f, 1, -0.12f}.norm();  // head turned aside, a little back (clear of his chest)
        p.yaw = 0.16f * hips;
    } else {
        p.pelvis.x = 0.04f * hips;
        p.pelvis.z = 0.03f;
        p.hipTilt = 0.08f * hips;
        p.spine = V3{-0.08f * hips, 1, 0.1f}.norm();
    }
    p.pelvis.y = -0.05f * bounce(u);
    for (int k = 0; k < 2; ++k) {
        const int s = k ? 1 : -1;
        const float bend = ((k == 0) == (hips > 0)) ? 0.35f : 0.05f;
        // low wide stance, legs interlocked like a zipper: from one side to the other his left knee, her right,
        // his right, her left (the couple is shifted sideways in placeCouple()). Checked for clearance over the
        // whole beat cycle; the front thigh stays put, the knees do the bouncing
        p.thigh[k] = k == 1 ? limb(0.3f, 0.2f, s) : limb(0.5f, bend - 0.1f, s);
        p.shin[k] = limb(0.02f, -bend * 1.4f, s);
    }
    if (role == 1 && n % 8 >= 6) {  // she steps back out of the hold and spins under his raised hand
        const float k = ((n % 8 - 6) + u) / 2.f;
        p.yaw = ease(k) * kTau;
        p.pelvis.z -= 0.4f * std::sin(k * kPi);
        p.hipTilt *= 0.3f;
    }
    if (drop) {  // dip: she leans back over his arm, he bends over her
        if (role == 1) { p.pitch = -0.9f * dropK; p.pelvis.y -= 0.15f * dropK; p.pelvis.z -= 0.2f * dropK; p.head = V3{0, 0.5f, -0.8f}.norm(); }
        else { p.spine = lerp(p.spine, V3{0, 0.8f, 0.6f}, dropK); p.pelvis.y -= 0.1f * dropK; }
    }
    return p;
}

Pose tangoMove(int role, float u, int n, bool drop, float dropK) {
    Pose p;
    // slow – slow – quick – quick – slow: walk forward on beats, the follower walks backwards
    const int step = n % 8;
    const float dir = role ? -1.f : 1.f;
    const bool quick = step == 4 || step == 5;
    const float k = quick ? std::fmod(u * 2.f, 1.f) : u;
    p.spine = V3{0, 1, role ? -0.05f : 0.08f}.norm();
    p.head = V3{(step % 4 == 0 ? 0.6f : 0.f) * (role ? -1.f : 1.f), 1, 0}.norm();  // sharp head turns
    // the follower mirrors him: his left and her right are on the same side and step together
    const int lead = role ? 1 - step % 2 : step % 2;
    for (int kk = 0; kk < 2; ++kk) {
        const int s = kk ? 1 : -1;
        const float f = (kk == lead ? 0.42f : -0.25f) * dir * ease(k) * (drop ? 1.f - dropK : 1.f);  // no steps in the dip
        p.thigh[kk] = limb(0.06f, f, s);
        p.shin[kk] = limb(0.f, f * 0.6f, s);
    }
    if (step == 6 && role == 1) {  // gancho: the follower hooks her leg up behind her, then back
        p.thigh[1] = limb(0.15f, -0.3f * bounce(u), 1);
        p.shin[1] = limb(0.f, -1.9f * bounce(u), 1);
    }
    if (drop) {
        if (role == 1) {  // leaning back, one leg raised out to the side past him
            p.pitch = -1.0f * dropK; p.pelvis.y -= 0.2f * dropK; p.pelvis.z -= 0.15f * dropK;
            p.thigh[1] = limb(0.9f * dropK, 0.8f * dropK, 1); p.shin[1] = limb(0.9f * dropK, 0.8f * dropK, 1);
            p.thigh[0] = limb(0.1f, -1.0f * dropK, -1); p.shin[0] = limb(0.05f, -0.9f * dropK, -1);  // standing leg stays under her
        }
        else { p.spine = lerp(p.spine, V3{0, 0.8f, 0.6f}, dropK); }
    }
    return p;
}

Pose slowMove(int role, float u, int n) {
    Pose p;
    const float sway = std::sin((n + u) * kPi * 0.5f);  // one sway per 4 beats … calm
    // they face each other: her −x is his +x, so both sway the same way
    p.pelvis.x = 0.06f * sway * (role ? -1.f : 1.f);
    p.hipTilt = 0.05f * sway * (role ? -1.f : 1.f);
    p.spine = V3{-0.05f * sway * (role ? -1.f : 1.f), 1, 0.06f}.norm();
    p.head = V3{0.25f * (role ? -1.f : 1.f), 1, 0.05f}.norm();  // heads turned past each other
    for (int k = 0; k < 2; ++k) {
        const int s = k ? 1 : -1;
        const float step = 0.1f * std::sin((n + u) * kPi * 0.5f + float(k) * kPi);  // small weight shifts
        p.thigh[k] = limb(0.08f, step, s);
        p.shin[k] = limb(0.03f, 0.f, s);
    }
    return p;
}

// Headbanging: 0 nodding, 1 circling from a half squat, 2 whipping sideways; guitarists play air guitar.
Pose headbangMove(int move, bool guitar, float u, int n, float e) {
    Pose p;
    const float nod = bounce(u);
    switch (move % 3) {
        case 1: {  // circle: low half squat, hands on the thighs, the head goes round once every two beats
            const float a = (n + u) * kPi;
            p.pelvis.y = -0.3f - 0.03f * nod;
            p.spine = V3{0.08f * std::sin(a), 0.65f, 0.75f}.norm();
            p.head = V3{0.85f * std::sin(a), 0.15f + 0.7f * std::cos(a), 0.75f}.norm();
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                p.thigh[k] = limb(0.3f, 1.0f, s); p.shin[k] = limb(0.1f, -0.25f, s);
                p.uarm[k] = limb(0.2f, 0.9f, s); p.farm[k] = limb(0.05f, 0.5f, s);
            }
            if (guitar) { p.uarm[0] = limb(0.9f, 0.9f, -1); p.farm[0] = limb(1.3f, 1.2f, -1); }
            return p;
        }
        case 2: {  // whip: the head flings left and right on the beats, the upper body follows
            const float sw = std::sin((n + u) * kPi);
            p.pelvis.y = -0.1f;
            p.spine = V3{0.25f * sw, 1, 0.45f}.norm();
            p.head = V3{1.1f * sw, 0.6f, 0.5f}.norm();
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                p.thigh[k] = limb(0.25f, 0.25f, s); p.shin[k] = limb(0.1f, -0.4f, s);
                p.uarm[k] = limb(0.4f, 0.3f, s); p.farm[k] = limb(0.3f, 0.9f, s);
            }
            break;
        }
        default: {  // deep nod on every beat
            p.pelvis.y = -0.08f * nod;
            p.spine = V3{0, 1, 0.35f + 0.25f * nod * e}.norm();
            p.head = V3{0, 1 - 1.4f * nod, 0.3f + 1.0f * nod}.norm();
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                p.thigh[k] = limb(0.22f, 0.2f * nod, s); p.shin[k] = limb(0.1f, -0.35f * nod, s);
            }
            // horns up / fist pumping on the beat
            p.uarm[1] = limb(2.3f - 0.5f * nod, 0.6f, 1); p.farm[1] = limb(2.6f - 0.4f * nod, 0.5f, 1);
            p.uarm[0] = limb(0.4f, 0.3f, -1); p.farm[0] = limb(0.5f, 1.2f, -1);
            break;
        }
    }
    if (guitar) {  // air guitar: neck hand out to the side, strumming hand at the hip
        p.uarm[0] = limb(1.1f, 0.6f, -1); p.farm[0] = limb(1.5f, 0.9f, -1);
        p.uarm[1] = limb(0.25f, 0.7f, 1); p.farm[1] = limb(0.4f + 0.5f * std::fabs(std::sin((n + u) * kTau * 2.f)), 1.2f, 1);
    }
    return p;
}

// Jumpstyle over 8 beats: hop on the right foot kicking with the left (3 beats), on the left kicking with the
// right (2), a big kick (1), then a turn (180° / 360°) or two stomps. `turn`: 0 none, 1 half, 2 full;
// 3 a quarter turn on each of the first four hops; 4 kick and turn: kicks with alternating legs, a quarter turn
// every two beats (back to the front after the bar).
Pose jumpstyleMove(float u, int n, int turn) {
    Pose p;
    const int c = n % 8;
    const float hop = bounce(u);  // in the air between the beats, landing on the beat
    p.pelvis.y = -0.05f + 0.14f * hop;
    p.spine = V3{0, 1, 0.12f}.norm();
    const int kick = c < 3 ? 0 : c < 5 ? 1 : c == 5 ? 1 : -1;  // which leg kicks (-1: none)
    // kick leg: forward on the landing, swung back in the air (straight in front, bent behind)
    const float f = c == 5 ? 1.5f * bounce(std::min(1.f, u * 1.4f)) : 0.25f + 0.75f * std::cos(u * kTau);
    for (int k = 0; k < 2; ++k) {
        const int s = k ? 1 : -1;
        if (k == kick) {
            p.thigh[k] = limb(0.08f, f, s);
            p.shin[k] = limb(0.05f, f < 0 ? f - 1.2f : f * 0.9f, s);
        } else {  // the hopping leg
            p.thigh[k] = limb(0.06f, 0.15f + 0.1f * hop, s);
            p.shin[k] = limb(0.03f, -0.3f * hop, s);
        }
        // arms swing against the kicking leg, fists, elbows bent
        const float a = kick < 0 ? 0.f : (k == kick ? -0.6f : 0.9f) * (f > 0 ? 1.f : -0.5f);
        p.uarm[k] = limb(0.25f, 0.2f + a, s);
        p.farm[k] = limb(0.15f, 1.3f + a * 0.6f, s);
    }
    if (turn == 3 && c < 4) p.yaw = (float(c) + ease(u * 1.3f)) * kPi * 0.5f;
    if (turn == 4) {
        p.yaw = (float(c / 2) + (c % 2 ? ease(u * 1.3f) : 0.f)) * kPi * 0.5f;
        const int kl = (c / 2) % 2;  // the kicking leg: straight out in front on the even beat
        const float kf = c % 2 == 0 ? 1.3f * bounce(std::min(1.f, u * 1.4f)) : 0.2f;
        p.thigh[kl] = limb(0.08f, kf, kl ? 1 : -1); p.shin[kl] = limb(0.05f, kf * 0.9f, kl ? 1 : -1);
        p.thigh[1 - kl] = limb(0.06f, 0.15f + 0.1f * hop, kl ? -1 : 1); p.shin[1 - kl] = limb(0.03f, -0.3f * hop, kl ? -1 : 1);
        for (int a = 0; a < 2; ++a) { p.uarm[a] = limb(0.4f, 0.3f + (a == kl ? -0.5f : 0.7f) * kf * 0.6f, a ? 1 : -1); p.farm[a] = limb(0.3f, 1.3f, a ? 1 : -1); }
        p.spine = V3{0, 1, 0.12f}.norm();
        return p;
    }
    if (c >= 6 && turn <= 2) {
        const float k = ((c - 6) + u) / 2.f;
        if (turn > 0) p.yaw = ease(k) * kPi * float(turn);  // 1 / 2
        else {  // stomps
            p.thigh[c - 6] = limb(0.1f, 0.9f * hop, c == 6 ? -1 : 1);
            p.shin[c - 6] = limb(0.05f, -0.3f * hop, c == 6 ? -1 : 1);
        }
        for (int a = 0; a < 2; ++a) { p.uarm[a] = limb(0.5f + 0.4f * hop, 0.4f, a ? 1 : -1); p.farm[a] = limb(0.7f, 1.0f, a ? 1 : -1); }
    }
    if (c == 5) {  // big kick: arms thrown out
        for (int a = 0; a < 2; ++a) { p.uarm[a] = limb(1.3f, 0.2f, a ? 1 : -1); p.farm[a] = limb(1.5f, 0.3f, a ? 1 : -1); }
        p.spine = V3{0, 1, -0.1f}.norm();
    }
    return p;
}

// Pop: a solo dancer (a woman, sometimes with two backing dancers in sync), 8 beats per figure:
// 0 hip shake with one arm swinging overhead, 1 "pyramid" hands over the head and a body wave, 2 a full turn, then
// shaking the hips with the back to the camera looking over the shoulder, 3 hands sliding down the body with a
// step-touch, 4 belly-dance shimmy with waving arms.
Pose popMove(int move, float u, int n, float var) {
    Pose p;
    const float b = bounce(u), sw = std::sin((n + u) * kPi), hips = std::copysign(std::pow(std::fabs(sw), 0.6f), sw);
    const int c = n % 8;
    auto shake = [&](float amount) {  // the hips swing out on every beat, the seat pops, the shoulders stay calm
        p.pelvis.x = 0.12f * hips * amount;
        p.hipTilt = -0.35f * hips * amount;
        p.pelvis.z = -0.05f * b * amount;
        p.spine = V3{0.3f * hips * amount, 1, 0.05f}.norm();
        for (int k = 0; k < 2; ++k) {  // the leg on the high hip side bends
            const int s = k ? 1 : -1;
            const float bend = ((k == 1) == (hips > 0)) ? 0.35f * amount : 0.03f;
            p.thigh[k] = limb(0.07f, bend, s);
            p.shin[k] = limb(0.03f, -bend * 1.3f, s);
        }
    };
    switch (move % 5) {
        case 0: {  // hip shake, one arm swinging overhead, the other hand on the hip
            shake(1.f);
            const int up = (n / 2) % 2;
            p.uarm[up] = limb(2.5f + 0.3f * sw, 0.2f, up ? 1 : -1);
            p.farm[up] = limb(2.9f + 0.4f * sw, 0.1f, up ? 1 : -1);
            p.uarm[1 - up] = limb(0.5f, -0.2f, up ? -1 : 1);
            p.farm[1 - up] = limb(-0.9f, 0.4f, up ? -1 : 1);
            p.head = V3{-0.15f * hips, 1, 0.05f}.norm();
            break;
        }
        case 1: {  // pyramid: hands together over the head, a slow wave through the body (two beats per wave)
            const float w = ((n % 2) + u) * kPi;
            p.pelvis.z = 0.08f * std::sin(w);
            p.pelvis.x = 0.05f * std::cos(w);
            p.hipTilt = 0.22f * std::sin(w + 0.6f);
            p.spine = V3{0.08f * std::cos(w), 1, 0.18f * std::sin(w - 1.2f)}.norm();
            p.head = V3{0, 1, 0.3f * std::sin(w - 2.2f)}.norm();
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                p.uarm[k] = side(V3{0.45f, 0.88f, 0.05f}, s);
                p.farm[k] = side(V3{-0.62f, 0.78f, 0.05f}, s);
                const float knee = 0.25f + 0.2f * std::sin(w + 0.4f);
                p.thigh[k] = limb(0.06f, knee, s);
                p.shin[k] = limb(0.03f, -knee * 1.2f, s);
            }
            break;
        }
        case 2: {  // turn, shake with the back to the camera, turn back, shake
            const float k = ease(((c % 2) + u) / 2.f);
            if (c < 2) p.yaw = k * kTau;
            else if (c < 4) p.yaw = kPi;
            else if (c < 6) p.yaw = kPi + k * kPi;
            shake(c < 2 ? 0.2f : 1.f);
            if (c >= 2 && c < 4) p.head = V3{0.9f, 1, -0.2f}.norm();  // looking back over the shoulder
            for (int a = 0; a < 2; ++a) {
                const int s = a ? 1 : -1;
                if (c < 2) { p.uarm[a] = limb(1.3f, 0.2f, s); p.farm[a] = limb(1.6f, 0.4f, s); }  // arms out in the spin
                else { p.uarm[a] = limb(0.45f, -0.15f, s); p.farm[a] = limb(-0.8f, 0.5f, s); }   // hands on the hips
            }
            break;
        }
        case 3: {  // hands slide down the body from over the head to the hips, step-touch with a hip pop
            static const V3 key[5][2] = {{{0.3f, 0.95f, 0.1f}, {-0.3f, 0.9f, 0.2f}},     // over the head
                                         {{0.5f, 0.2f, 0.6f}, {-0.5f, 0.6f, 0.4f}},      // at the face
                                         {{0.5f, -0.5f, 0.6f}, {-0.6f, 0.4f, 0.4f}},     // the chest
                                         {{0.35f, -0.9f, 0.2f}, {-0.5f, -0.2f, 0.5f}},   // the waist
                                         {{0.25f, -0.95f, 0.1f}, {0.f, -0.9f, 0.4f}}};   // the hips
            const float q = std::clamp(((c % 4) + u) / 4.f * 4.f, 0.f, 3.999f);
            const int i = int(q);
            for (int a = 0; a < 2; ++a) {
                const int s = a ? 1 : -1;
                p.uarm[a] = side(lerp(key[i][0], key[i + 1][0], ease(q - i)), s);
                p.farm[a] = side(lerp(key[i][1], key[i + 1][1], ease(q - i)), s);
            }
            const float alt = (n % 2) ? 1.f : -1.f;
            p.pelvis.x = 0.14f * alt * ease(u * 2.f);
            p.hipTilt = -0.3f * alt * b;
            p.spine = V3{0.2f * alt * b, 1, 0.08f}.norm();
            p.thigh[alt > 0 ? 0 : 1] = limb(0.2f * b, 0.15f, alt > 0 ? -1 : 1);
            break;
        }
        default: {  // belly-dance shimmy: the hips flutter twice per beat, arms out to the sides in waves
            const float f = std::sin(u * kTau * 2.f);
            p.hipTilt = 0.22f * f;
            p.pelvis.x = 0.05f * f + 0.06f * sw;
            p.spine = V3{-0.1f * f, 1, 0.04f}.norm();
            for (int a = 0; a < 2; ++a) {
                const int s = a ? 1 : -1;
                const float wave = std::sin((n + u) * kPi + float(a) * kPi + var * 3.f);
                p.uarm[a] = limb(1.35f + 0.2f * wave, 0.15f, s);
                p.farm[a] = limb(1.35f - 0.5f * wave, 0.3f, s);
                p.thigh[a] = limb(0.07f, 0.12f, s); p.shin[a] = limb(0.03f, -0.15f, s);
            }
            break;
        }
    }
    return p;
}

// Rap: the mic hand (left) is put at the mouth by IK later. The rapper keeps going down into the knees on every beat,
// leaning in; the free arm: 0 chops far up and down on every beat, 1 points at the crowd while walking across the
// stage, 2 waves over the head, 3 swings across the body.
Pose rapMove(int move, float u, int n, float var, float e) {
    Pose p;
    const float b = bounce(u), dip = 0.6f + 0.6f * e;
    p.pelvis.y = -0.17f * b * dip;
    p.spine = V3{0.04f * std::sin((n + u) * kPi * 0.5f), 1, 0.22f + 0.18f * b}.norm();
    p.head = V3{0, 1, 0.25f + 0.3f * b}.norm();
    for (int k = 0; k < 2; ++k) {
        const int s = k ? 1 : -1;
        p.thigh[k] = limb(0.14f, 0.15f + 0.55f * b * dip, s);
        p.shin[k] = limb(0.06f, -0.2f - 0.85f * b * dip, s);
    }
    p.uarm[0] = limb(0.3f, 0.7f, -1);
    p.farm[0] = side(V3{0.4f, 0.7f, 0.6f}, -1);
    const float h = 0.5f - 0.5f * std::cos(u * kTau);  // 0 on the beat, 1 between the beats
    const float sw = std::sin((n + u) * kPi);
    switch (move % 5) {
        case 1:  // pointing at the crowd, walking across the stage
            p.pelvis.x = 0.45f * std::sin((n + u) * kPi * 0.25f + var * 6.f);
            p.yaw = -0.3f * std::cos((n + u) * kPi * 0.25f + var * 6.f);
            p.uarm[1] = limb(0.35f, 1.45f + 0.15f * h, 1);
            p.farm[1] = limb(0.3f, 1.5f + 0.5f * h, 1);
            break;
        case 2:  // waving over the head, side to side
            p.uarm[1] = limb(2.5f + 0.35f * sw, 0.35f, 1);
            p.farm[1] = limb(2.7f + 0.45f * sw, 0.3f, 1);
            break;
        case 3:  // the arm swings across the body, palm down, on the beat
            p.uarm[1] = limb(0.5f + 0.9f * h, 1.0f + 0.3f * sw, 1);
            p.farm[1] = side(V3{-0.6f + 1.2f * h, 0.1f, 0.8f}, 1);
            p.yaw = 0.15f * sw;
            break;
        default:  // 0 / 4: chop – far up between the beats, slammed down on the beat
            p.uarm[1] = limb(0.35f, 0.25f + 2.45f * h, 1);
            p.farm[1] = limb(0.3f, 0.45f + 2.5f * h, 1);
            break;
    }
    return p;
}

// Rock band. inst 0 singer at the mic stand (left hand on the mic by IK), 1 guitar, 2 bass, 3 drums (seated).
// e: energy – ballads sway, loud parts nod, rock poses on the drop.
Pose bandMove(int inst, float u, int n, float e, bool drop) {
    Pose p;
    const float b = bounce(u), loud = std::clamp((e - 0.3f) * 2.f, 0.f, 1.f), sway = std::sin((n + u) * kPi * 0.5f);
    if (inst == 3) {  // drums: seated, sticks alternate on the 8ths, kick on the beat, crash on bar starts
        p.pelvis.y = -0.43f;
        p.spine = V3{0, 1, 0.12f + 0.06f * b * loud}.norm();
        p.head = V3{0, 1, 0.15f + 0.35f * b * loud}.norm();
        for (int k = 0; k < 2; ++k) {
            const int s = k ? 1 : -1;
            p.thigh[k] = limb(0.28f, 1.45f, s);
            p.shin[k] = limb(0.06f, (k == 1 ? 0.25f * (1 - b) : 0.05f), s);
            const float hit = std::fabs(std::cos((u + (k ? 0.f : 0.5f)) * kPi));  // up between the strokes
            p.uarm[k] = limb(0.4f, 0.55f + 0.25f * hit, s);
            p.farm[k] = limb(0.45f, 1.0f + 0.8f * hit * (0.5f + 0.5f * loud), s);
        }
        if ((n % 4 == 0 && loud > 0.5f) || drop) {  // crash cymbal with the right
            p.uarm[1] = limb(1.2f, 0.9f + 0.3f * b, 1);
            p.farm[1] = limb(1.5f, 1.3f + 0.4f * b, 1);
        }
        return p;
    }
    p.pelvis.y = -0.05f * b * loud;
    p.pelvis.x = 0.04f * sway * (1 - loud);
    p.spine = V3{0.05f * sway, 1, 0.12f + 0.15f * b * loud}.norm();
    p.head = V3{0.1f * sway * (1 - loud), 1 - 0.7f * b * loud, 0.2f + 0.6f * b * loud}.norm();
    for (int k = 0; k < 2; ++k) {
        const int s = k ? 1 : -1;
        p.thigh[k] = limb(0.12f + 0.12f * float(inst != 0), 0.05f + 0.15f * b * loud, s);
        p.shin[k] = limb(0.05f, -0.2f * b * loud, s);
    }
    if (inst == 0) {  // singer: left hand on the mic, the right fist pumps (loud) or opens to the crowd (calm)
        p.uarm[0] = limb(0.3f, 1.0f, -1); p.farm[0] = side(V3{0.3f, 0.6f, 0.7f}, -1);
        if (drop || loud > 0.7f) { p.uarm[1] = limb(2.4f - 0.5f * b, 0.5f, 1); p.farm[1] = limb(2.7f - 0.4f * b, 0.4f, 1); }
        else { p.uarm[1] = limb(0.5f + 0.4f * (0.5f + 0.5f * sway), 0.8f, 1); p.farm[1] = limb(0.9f + 0.4f * sway, 1.1f, 1); }
        return p;
    }
    // guitar / bass: neck hand out to the left front, strumming hand at the right hip
    const float rate = inst == 1 ? 2.f : 1.f;
    p.uarm[0] = limb(0.75f, 0.85f, -1); p.farm[0] = limb(1.2f, 1.25f, -1);
    p.uarm[1] = limb(0.3f, 0.6f, 1);
    p.farm[1] = limb(0.45f + 0.45f * std::fabs(std::sin((n + u) * kPi * rate)) * (0.4f + 0.6f * loud), 1.15f, 1);
    if (drop) {  // rock pose: leaning back, the neck pointing up
        p.spine = V3{0, 1, -0.3f}.norm();
        p.head = V3{0, 1, -0.2f}.norm();
        p.uarm[0] = limb(1.5f, 0.9f, -1); p.farm[0] = limb(2.3f, 0.9f, -1);
        for (int k = 0; k < 2; ++k) { p.thigh[k] = limb(0.3f, 0.2f, k ? 1 : -1); p.shin[k] = limb(0.1f, -0.5f, k ? 1 : -1); }
    }
    return p;
}

// Ballet (one to three ballerinas in tutus), 8 beats per figure: 0 port de bras with plié and relevé, 1 arabesque,
// 2 pirouettes from retiré, 3 pas de bourrée travelling sideways with the arms in second. Grand jeté on the drop.
Pose balletMove(int move, float u, int n, float var) {
    Pose p;
    const int c = n % 8;
    const float q = (c + u) / 8.f;
    auto arms = [&](int pos) {  // 0 en bas, 1 first (rounded in front), 2 en haut, 3 second (open to the sides)
        static const V3 ua[4] = {{0.25f, -0.95f, 0.15f}, {0.35f, -0.35f, 0.85f}, {0.3f, 0.95f, 0.15f}, {0.97f, -0.15f, 0.15f}};
        static const V3 fa[4] = {{-0.3f, -0.9f, 0.3f}, {-0.75f, -0.1f, 0.65f}, {-0.6f, 0.75f, 0.2f}, {0.95f, -0.1f, 0.3f}};
        return std::make_pair(ua[pos], fa[pos]);
    };
    auto setArms = [&](int a, int b2, float k) {
        const auto A = arms(a), B = arms(b2);
        for (int i = 0; i < 2; ++i) {
            const int s = i ? 1 : -1;
            p.uarm[i] = side(lerp(A.first, B.first, ease(k)), s);
            p.farm[i] = side(lerp(A.second, B.second, ease(k)), s);
        }
    };
    p.spine = V3{0, 1, -0.03f}.norm();
    p.head = V3{0.1f * std::sin(var * 9.f), 1, 0.05f}.norm();
    for (int k = 0; k < 2; ++k) { p.thigh[k] = limb(0.1f, 0.f, k ? 1 : -1); p.shin[k] = limb(0.08f, 0.f, k ? 1 : -1); }
    switch (move % 4) {
        case 0: {  // port de bras: en bas → first → en haut → second → en bas; plié on 1/5, relevé on 3/7
            const float s4 = std::fmod(q * 4.f, 4.f);
            static const int seq[5] = {0, 1, 2, 3, 0};
            setArms(seq[int(s4)], seq[int(s4) + 1], s4 - int(s4));
            const float pl = std::sin((c % 4 + u) * kPi * 0.5f);
            p.pelvis.y = c % 4 < 2 ? -0.12f * pl : 0.06f * pl;
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                const float bend = c % 4 < 2 ? 0.55f * pl : 0.f;
                p.thigh[k] = limb(0.35f * bend + 0.1f, 0.35f * bend, s);
                p.shin[k] = limb(0.1f, -0.6f * bend, s);
            }
            p.head = V3{0.2f * std::sin(q * kTau), 1, 0.05f}.norm();
            break;
        }
        case 1: {  // arabesque in profile: right leg standing, left leg stretched high behind, body tipping forward
            const float k = c < 2 ? ease((c + u) / 2.f) : c < 6 ? 1.f : 1.f - ease((c - 6 + u) / 2.f);
            p.yaw = 1.2f * k;
            p.pitch = 0.35f * k;
            p.thigh[0] = lerp(limb(0.1f, 0.f, -1), limb(0.05f, -1.45f, -1), k);
            p.shin[0] = lerp(limb(0.08f, 0.f, -1), limb(0.05f, -1.55f, -1), k);
            p.pelvis.y = 0.04f * k;
            p.uarm[1] = lerp(arms(0).first, V3{0.15f, 0.45f, 0.88f}, k);
            p.farm[1] = lerp(arms(0).second, V3{0.1f, 0.55f, 0.83f}, k);
            p.uarm[0] = lerp(side(arms(0).first, -1), side(arms(3).first, -1), k);
            p.farm[0] = lerp(side(arms(0).second, -1), side(arms(3).second, -1), k);
            p.head = V3{0, 1, 0.25f * k}.norm();
            break;
        }
        case 2: {  // two pirouettes: retiré (working foot at the standing knee) on relevé, arms in first
            const int t0 = c < 4 ? 1 : 5;
            const float k = (c >= t0 && c < t0 + 2) ? ease((c - t0 + u) / 2.f) : (c >= t0 + 2 && c < t0 + 3 ? 1.f : 0.f);
            const bool up = c % 4 != 0;
            setArms(up ? 3 : 0, up ? 1 : 3, up ? std::min(1.f, u * 2.f + float(c % 4 > 1)) : u);
            p.yaw = k * kTau;
            p.pelvis.y = up ? 0.07f : -0.1f * bounce(u);
            if (up) { p.thigh[1] = limb(1.1f, 0.45f, 1); p.shin[1] = side(V3{-0.55f, -0.75f, 0.35f}, 1); }
            break;
        }
        default: {  // pas de bourrée: tiny steps on relevé travelling sideways, arms in second
            setArms(3, 3, 1.f);
            p.pelvis.x = 0.6f * std::sin(q * kTau + var * 4.f);
            p.pelvis.y = 0.06f;
            const int k = n % 2;
            p.thigh[k] = limb(0.15f, 0.25f * bounce(u), k ? 1 : -1);
            p.shin[k] = limb(0.08f, -0.4f * bounce(u), k ? 1 : -1);
            p.head = V3{0.25f * std::cos(q * kTau), 1, 0.05f}.norm();
            break;
        }
    }
    return p;
}

Pose grandJete(float h) {  // in the air with the legs split front / back, arms open
    Pose p;
    p.pelvis.y = 0.5f * h;
    p.spine = V3{0, 1, -0.1f}.norm();
    p.thigh[0] = limb(0.05f, 1.45f * h, -1); p.shin[0] = limb(0.05f, 1.5f * h, -1);
    p.thigh[1] = limb(0.05f, -1.25f * h, 1); p.shin[1] = limb(0.05f, -1.35f * h, 1);
    p.uarm[0] = limb(1.4f, 0.1f, -1); p.farm[0] = limb(1.5f, 0.2f, -1);
    p.uarm[1] = limb(0.4f, 2.3f, 1); p.farm[1] = limb(0.3f, 2.5f, 1);
    return p;
}

// Kawaii idols (cute part; the metal part is headbangMove): 0 heart over the head with step-touch, 1 cat paws at the
// face kicking the heels back, 2 idol jumps pointing up, 3 arms waving over the head, 4 the chorus hop (on one leg,
// the other knee up with the foot flicked out, legs changing every beat, the body turning sideways; one arm
// stretched forward whose forearm then folds up to the chest), 5 skipping on the spot (knee high in front, fists
// pumping – every other bar arms spread wide), 6 fists at the chin, bursting open into a hop with a heel kick.
// The chorus hop and skipping are what idol groups do most (e.g. the chorus of a kawaii-metal song), so they are
// picked most often.
Pose kawaiiMove(int move, float u, int n, float var) {
    Pose p;
    const float b = bounce(u), alt = (n % 2) ? 1.f : -1.f, sw = std::sin((n + u) * kPi);
    p.pelvis.y = -0.05f * b;
    p.spine = V3{0.06f * sw, 1, 0.06f}.norm();
    p.head = V3{0.3f * alt * ease(u * 3.f), 1, 0.08f}.norm();
    for (int k = 0; k < 2; ++k) { const int s = k ? 1 : -1; p.thigh[k] = limb(0.06f, 0.15f * b, s); p.shin[k] = limb(0.03f, -0.3f * b, s); }
    static const int kPick[8] = {4, 4, 5, 0, 1, 6, 2, 5};
    switch (kPick[move % 8]) {
        case 4: {  // chorus hop
            const int up = n % 2, s = up ? 1 : -1;  // lifted leg (changes every beat)
            p.pelvis.y = 0.07f * b;
            p.thigh[1 - up] = limb(0.04f, 0.05f, -s);
            p.shin[1 - up] = limb(0.02f, -0.1f * b, -s);
            p.thigh[up] = limb(0.35f, 0.75f, s);
            p.shin[up] = limb(0.95f, -0.9f, s);
            p.yaw = 0.45f * ((n / 2) % 2 ? 1.f : -1.f);  // turned sideways, the other way every two beats
            p.hipTilt = 0.12f * float(s) * b;
            const int a = (n / 2) % 2;  // the arm doing it; the other one: fist at the hip
            const float fold = ease(u * 1.8f - 0.4f);
            p.uarm[a] = limb(0.15f, 1.45f - 0.35f * fold, a ? 1 : -1);
            p.farm[a] = lerp(limb(0.1f, 1.55f, a ? 1 : -1), side(V3{-0.55f, 0.75f, -0.15f}, a ? 1 : -1), fold);
            p.uarm[1 - a] = limb(0.45f, -0.2f, a ? -1 : 1);
            p.farm[1 - a] = side(V3{-0.6f, 0.2f, 0.4f}, a ? -1 : 1);
            break;
        }
        case 5: {  // skipping on the spot
            const int up = n % 2, s = up ? 1 : -1;
            p.pelvis.y = 0.08f * b;
            p.thigh[1 - up] = limb(0.04f, 0.0f, -s);
            p.shin[1 - up] = limb(0.03f, -0.35f * b, -s);
            p.thigh[up] = limb(0.08f, 1.35f * b + 0.2f, s);
            p.shin[up] = limb(0.05f, 0.1f, s);
            p.spine = V3{0, 1, 0.12f}.norm();
            if ((n / 4) % 2) {  // arms spread wide
                for (int k = 0; k < 2; ++k) { const int t = k ? 1 : -1; p.uarm[k] = limb(1.35f + 0.15f * b, 0.15f, t); p.farm[k] = limb(1.6f + 0.3f * b, 0.2f, t); }
            } else {  // fists pumping, opposite to the legs
                for (int k = 0; k < 2; ++k) {
                    const int t = k ? 1 : -1;
                    const float sw2 = (k == up ? -1.f : 1.f) * b;
                    p.uarm[k] = limb(0.3f, 0.2f + 0.6f * sw2, t);
                    p.farm[k] = limb(0.15f, 1.7f + 0.4f * sw2, t);
                }
            }
            break;
        }
        case 6: {  // fists at the chin, bursting open on the last beat of the bar
            const bool open = n % 4 == 3;
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                if (open) { p.uarm[k] = limb(1.9f, 0.3f, s); p.farm[k] = limb(2.3f, 0.3f, s); }
                else { p.uarm[k] = limb(0.3f, 1.05f, s); p.farm[k] = side(V3{-0.45f, 0.8f, 0.35f}, s); }
            }
            if (open) {
                p.pelvis.y = 0.12f * b;
                p.shin[0] = limb(0.15f, -1.6f * b, -1);
            } else {
                p.head = V3{0.3f * alt, 1, 0.12f}.norm();
                p.pelvis.x = 0.06f * alt * b;
            }
            break;
        }
        case 0:  // heart over the head
            p.pelvis.x = 0.12f * alt * ease(u * 2.f);
            p.hipTilt = -0.15f * alt * b;
            for (int k = 0; k < 2; ++k) { const int s = k ? 1 : -1; p.uarm[k] = limb(2.35f, 0.3f, s); p.farm[k] = side(V3{-0.8f, 0.5f, 0.3f}, s); }
            break;
        case 1:  // cat paws: fists at the chin, one paw "scratches" down on each beat, the heel kicks back
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                const float dn = (k == n % 2) ? b : 0.f;
                p.uarm[k] = limb(0.35f, 1.0f - 0.3f * dn, s);
                p.farm[k] = side(V3{-0.35f, 0.85f - 1.2f * dn, 0.45f}, s);
            }
            p.shin[n % 2] = limb(0.03f, -1.5f * b, (n % 2) ? 1 : -1);
            break;
        case 2:  // idol jump: heels kicked back in the air, one hand pointing up (alternating)
            p.pelvis.y = 0.13f * b;
            for (int k = 0; k < 2; ++k) { const int s = k ? 1 : -1; p.thigh[k] = limb(0.08f, 0.1f, s); p.shin[k] = limb(0.05f, -1.4f * b, s); }
            p.uarm[n % 2] = limb(2.5f, 0.4f, (n % 2) ? 1 : -1); p.farm[n % 2] = limb(2.8f, 0.3f, (n % 2) ? 1 : -1);
            p.uarm[1 - n % 2] = limb(0.4f, 0.3f, (n % 2) ? -1 : 1); p.farm[1 - n % 2] = limb(-0.6f, 1.6f, (n % 2) ? -1 : 1);
            break;
        default:  // both arms waving over the head
            p.hipTilt = 0.12f * sw;
            for (int k = 0; k < 2; ++k) { const int s = k ? 1 : -1; p.uarm[k] = limb(2.5f + 0.4f * sw * float(s), 0.3f, s); p.farm[k] = limb(2.7f + 0.5f * sw * float(s), 0.25f, s); }
            break;
    }
    p.yaw += 0.1f * std::sin(var * 5.f);
    return p;
}

// 90s dance: aerobic-like moves in sync. 0 arm rolls in front of the chest with side steps, 1 fists punching up
// diagonally (alternating), 2 front kicks with the arms out, 3 both arms up swaying, 4 step-touch clapping over the
// head.
Pose euroMove(int move, float u, int n, float var) {
    Pose p;
    const float b = bounce(u), alt = (n % 2) ? 1.f : -1.f, sw = std::sin((n + u) * kPi);
    p.pelvis.y = -0.06f * b;
    p.spine = V3{0.05f * sw, 1, 0.1f}.norm();
    for (int k = 0; k < 2; ++k) { const int s = k ? 1 : -1; p.thigh[k] = limb(0.1f, 0.2f * b, s); p.shin[k] = limb(0.04f, -0.4f * b, s); }
    switch (move % 5) {
        case 0: {  // arm roll
            const float ph = (n + u) * kTau;
            p.pelvis.x = 0.15f * alt * ease(u * 2.f);
            for (int k = 0; k < 2; ++k) {
                const int s = k ? 1 : -1;
                p.uarm[k] = limb(0.3f, 0.9f, s);
                p.farm[k] = side(V3{-0.75f, 0.45f * std::sin(ph + float(k) * kPi), 0.5f + 0.4f * std::cos(ph + float(k) * kPi)}, s);
            }
            break;
        }
        case 1: {  // punch up
            const int up = n % 2;
            p.uarm[up] = limb(2.5f, 0.35f, up ? 1 : -1); p.farm[up] = limb(2.6f + 0.2f * (1 - b), 0.3f, up ? 1 : -1);
            p.uarm[1 - up] = limb(0.45f, 0.25f, up ? -1 : 1); p.farm[1 - up] = side(V3{0.1f, 0.9f, 0.4f}, up ? -1 : 1);
            p.yaw = 0.2f * alt;
            break;
        }
        case 2: {  // front kicks, arms out to the sides
            const int k = n % 2;
            p.thigh[k] = limb(0.06f, 1.1f * b, k ? 1 : -1); p.shin[k] = limb(0.04f, 1.0f * b, k ? 1 : -1);
            p.pelvis.y = 0.04f * b;
            for (int a = 0; a < 2; ++a) { const int s = a ? 1 : -1; p.uarm[a] = limb(1.45f, 0.1f + 0.3f * b, s); p.farm[a] = limb(1.5f, 0.2f + 0.3f * b, s); }
            break;
        }
        case 3:  // both arms up, swaying from side to side over two beats
            p.hipTilt = 0.18f * sw;
            p.pelvis.x = 0.08f * sw;
            for (int k = 0; k < 2; ++k) { const int s = k ? 1 : -1; p.uarm[k] = limb(2.6f + 0.25f * sw * float(s), 0.2f, s); p.farm[k] = limb(2.8f + 0.25f * sw * float(s), 0.2f, s); }
            break;
        default: {  // step-touch, clap over the head on the beat
            p.pelvis.x = 0.16f * alt * ease(u * 2.f);
            const float open = std::sin(u * kPi);
            for (int k = 0; k < 2; ++k) { const int s = k ? 1 : -1; p.uarm[k] = limb(2.3f + 0.4f * open, 0.3f, s); p.farm[k] = side(V3{-0.6f + 1.0f * open, 0.8f, 0.2f}, s); }
            break;
        }
    }
    p.yaw += 0.08f * std::sin(var * 7.f);
    return p;
}

// Where the two partners of a couple stand, from the couple's middle and the leader's facing.
// Bhangra: the shoulders bounce twice per beat. 0 "light bulb": both arms up, the hands twisting, hopping on one leg
// with the other knee up; 1 shoulder shrugs with the arms in a wide V, knees bouncing; 2 one arm high, the other
// pointing forward, side hops with heel kicks; 3 deep bounce in a half squat, arms up (feet on the floor).
Pose bhangraMove(int move, float u, int n, float var) {
    Pose p;
    const float b = bounce(u), b2 = bounce(std::fmod(u * 2.f, 1.f)), alt = (n % 2) ? 1.f : -1.f;
    const int up = n % 2, s = up ? 1 : -1;
    p.spine = V3{0, 1, 0.05f + 0.1f * b2}.norm();
    p.head = V3{0.15f * alt, 1, 0.12f}.norm();
    for (int k = 0; k < 2; ++k) { const int t = k ? 1 : -1; p.thigh[k] = limb(0.07f, 0.1f * b2, t); p.shin[k] = limb(0.03f, -0.2f * b2, t); }
    switch (move % 4) {
        case 0:  // light bulb
            p.pelvis.y = 0.06f * b - 0.03f * b2;
            p.thigh[up] = limb(0.15f, 0.3f + 1.1f * b, s); p.shin[up] = limb(0.1f, -0.2f, s);
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1;
                p.uarm[k] = limb(2.45f, 0.3f, t);
                p.farm[k] = side(V3{0.3f * std::sin((float(n) + u) * kTau * 2.f + float(k) * kPi), 1, 0.25f}, t);
            }
            break;
        case 1:  // shoulder shrugs
            p.pelvis.y = -0.07f * b2;
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1;
                p.thigh[k] = limb(0.12f, 0.35f * b2, t); p.shin[k] = limb(0.05f, -0.55f * b2, t);
                p.uarm[k] = limb(2.0f + 0.15f * b2, 0.25f, t); p.farm[k] = limb(2.35f + 0.1f * b2, 0.3f, t);
            }
            break;
        case 2:  // one arm high, the other forward, side hops
            p.pelvis.x = 0.15f * alt * ease(u * 2.f);
            p.pelvis.y = 0.05f * b;
            p.shin[up] = limb(0.1f, -1.3f * b, s);
            p.uarm[up] = limb(2.6f, 0.3f, s); p.farm[up] = limb(2.8f, 0.2f, s);
            p.uarm[1 - up] = limb(0.6f, 1.3f, -s); p.farm[1 - up] = limb(0.4f, 1.5f, -s);
            break;
        default:  // half squat
            p.pelvis.y = -0.2f - 0.05f * b2;
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1;
                p.thigh[k] = limb(0.35f, 0.85f + 0.1f * b2, t); p.shin[k] = limb(0.12f, -0.55f, t);
                p.uarm[k] = limb(2.3f, 0.35f, t);
                p.farm[k] = side(V3{0.25f * std::sin((float(n) + u) * kTau * 2.f + float(k) * kPi), 1, 0.3f}, t);
            }
            break;
    }
    p.yaw = 0.25f * std::sin(var * 6.f) + 0.12f * alt * b;
    return p;
}

// Hakken (gabber): two steps per beat, the upper body nearly still, fists pumping. 0 running man, 1 heel kicks
// forward, 2 kicks to the side; with var > 0.5 one fist pumps up high.
Pose hakkenMove(int move, float u, int n, float var) {
    Pose p;
    const float h = std::fmod(u * 2.f, 1.f), bh = bounce(h);
    const int a = (n * 2 + (u >= 0.5f ? 1 : 0)) % 2, s = a ? 1 : -1;  // the active leg, changing twice per beat
    p.pelvis.y = 0.03f * bh;
    p.spine = V3{0, 1, 0.12f}.norm();
    p.head = V3{0, 1, 0.12f + 0.12f * bh}.norm();
    p.thigh[1 - a] = limb(0.05f, -0.1f, -s); p.shin[1 - a] = limb(0.04f, -0.25f, -s);
    switch (move % 3) {
        case 0: p.thigh[a] = limb(0.05f, 0.95f * bh, s); p.shin[a] = limb(0.05f, 0.25f * bh - 0.25f, s); break;  // running man
        case 1: p.thigh[a] = limb(0.12f, 0.55f * bh, s); p.shin[a] = limb(0.12f, 0.75f * bh, s); break;          // heel kicks
        default: p.thigh[a] = limb(0.15f + 0.45f * bh, 0.25f, s); p.shin[a] = limb(0.15f + 0.65f * bh, 0.1f, s); break;  // side kicks
    }
    for (int k = 0; k < 2; ++k) {
        const int t = k ? 1 : -1;
        const float sw = (k == a ? 1.f : -1.f) * bh;
        p.uarm[k] = limb(0.3f, 0.35f + 0.3f * sw, t);
        p.farm[k] = limb(0.15f, 1.9f + 0.2f * sw, t);
    }
    if (var > 0.5f) { p.uarm[1] = limb(2.5f, 0.3f, 1); p.farm[1] = limb(2.8f - 0.5f * bounce(u), 0.3f, 1); }
    return p;
}

// Rock'n'roll / jive (couples in open position, see coupleHands): a 4-beat pattern of triple steps left and right,
// a rock step back and a flick kick; the follower mirrors. The free arm swings bent at the side.
Pose rockMove(int role, float u, int n) {
    Pose p;
    const float b2 = bounce(std::fmod(u * 2.f, 1.f)), b = bounce(u);
    const int k = n % 4, lead = role ? 1 : 0, s = lead ? 1 : -1;
    for (int j = 0; j < 2; ++j) { const int t = j ? 1 : -1; p.thigh[j] = limb(0.08f, 0.15f * b2, t); p.shin[j] = limb(0.04f, -0.3f * b2, t); }
    p.pelvis.y = -0.04f * b2;
    p.spine = V3{0, 1, 0.08f}.norm();
    switch (k) {
        case 0:
        case 1:  // triple step to one side, then the other
            p.pelvis.x = 0.12f * (k ? 1.f : -1.f) * (role ? -1.f : 1.f) * ease(u * 1.5f);
            p.thigh[(k + lead) % 2] = limb(0.12f, 0.35f * b2, (k + lead) % 2 ? 1 : -1);
            p.hipTilt = 0.1f * (k ? 1.f : -1.f) * b;
            break;
        case 2:  // rock step: back on one foot, leaning away from the partner
            p.thigh[lead] = limb(0.05f, -0.35f * b, s); p.shin[lead] = limb(0.05f, -0.5f * b, s);
            p.spine = V3{0, 1, 0.08f - 0.25f * b}.norm();
            p.pelvis.z = -0.1f * b;
            break;
        default:  // flick kick
            p.thigh[lead] = limb(0.05f, 0.65f * b, s); p.shin[lead] = limb(0.05f, 1.0f * b - 0.3f, s);
            p.pelvis.y = 0.03f * b;
            break;
    }
    const int fr = role ? 0 : 1;  // the free arm (his right, her left)
    p.uarm[fr] = limb(0.7f, 0.2f + 0.3f * b, fr ? 1 : -1);
    p.farm[fr] = limb(0.4f, 1.5f + 0.3f * b, fr ? 1 : -1);
    p.head = V3{0, 1, 0.1f}.norm();
    return p;
}

// Schunkeln: arm in arm, swaying from side to side over two beats (arms linked by IK afterwards); polonaise: marching
// with the knees up, hands on the shoulders in front (IK), the first one waving.
Pose schunkelMove(bool polonaise, bool first, float u, int n) {
    Pose p;
    const float b = bounce(u);
    if (polonaise) {
        const int up = n % 2, s = up ? 1 : -1;
        p.pelvis.y = 0.02f * b;
        p.thigh[up] = limb(0.06f, 0.85f * b, s); p.shin[up] = limb(0.05f, -0.15f * b, s);
        p.thigh[1 - up] = limb(0.05f, -0.05f, -s);
        p.spine = V3{0.06f * float(s) * b, 1, 0.08f}.norm();
        if (first)
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1, w = (k == up) ? 1 : 0;
                p.uarm[k] = limb(2.3f + 0.3f * float(w) * b, 0.3f, t); p.farm[k] = limb(2.6f + 0.4f * float(w) * b, 0.2f, t);
            }
        return p;
    }
    const float sw = std::sin((float(n) + u) * kPi);  // one sway per two beats
    p.roll = -0.14f * sw;
    p.pelvis.x = 0.07f * sw;
    p.pelvis.y = -0.03f * std::abs(std::cos((float(n) + u) * kPi));
    p.head = V3{0.25f * sw, 1, 0.05f}.norm();
    for (int k = 0; k < 2; ++k) {
        const int t = k ? 1 : -1;
        p.thigh[k] = limb(0.12f, 0.1f, t); p.shin[k] = limb(0.06f, -0.15f, t);
        p.uarm[k] = limb(0.75f, 0.15f, t); p.farm[k] = limb(1.0f, 0.4f, t);
    }
    return p;
}

// 70s disco: 0 the pointing finger (up diagonally, then down across to the other hip, the hip pushed out), 1 hustle
// step-touch rolling the hands, 2 pointing up and down with both hands in turn, 3 the bump with a clap, 4 bus stop:
// step back and touch, a full spin at the end of the bar.
Pose discoMove(int move, float u, int n, float var) {
    Pose p;
    const float b = bounce(u), alt = (n % 2) ? 1.f : -1.f;
    const int up = n % 2;
    for (int k = 0; k < 2; ++k) { const int t = k ? 1 : -1; p.thigh[k] = limb(0.12f, 0.15f * b, t); p.shin[k] = limb(0.05f, -0.3f * b, t); }
    p.pelvis.y = -0.04f * b;
    p.spine = V3{0, 1, 0.05f}.norm();
    switch (move % 5) {
        case 0: {  // the pointing finger
            const bool high = n % 2 == 0;
            p.uarm[1] = high ? limb(2.4f, 0.35f, 1) : limb(-0.3f, 0.45f, 1);
            p.farm[1] = high ? limb(2.6f, 0.4f, 1) : limb(-0.55f, 0.35f, 1);
            p.uarm[0] = limb(0.55f, -0.35f, -1); p.farm[0] = side(V3{-0.65f, 0.15f, 0.35f}, -1);  // hand on the hip
            p.pelvis.x = high ? -0.08f : 0.06f;
            p.hipTilt = high ? 0.18f : -0.12f;
            p.head = V3{high ? 0.35f : -0.2f, high ? 1.f : 0.8f, 0.1f}.norm();
            p.thigh[1] = limb(0.18f, high ? 0.25f : 0.05f, 1);
            break;
        }
        case 1: {  // hustle
            const float ph = (float(n) + u) * kTau;
            p.pelvis.x = 0.14f * alt * ease(u * 2.f);
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1;
                p.uarm[k] = limb(0.25f, 0.6f, t);
                p.farm[k] = side(V3{-0.7f, 0.3f * std::sin(ph + float(k) * kPi), 0.55f + 0.35f * std::cos(ph + float(k) * kPi)}, t);
            }
            break;
        }
        case 2:  // both hands pointing, one up, one down
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1;
                const bool hi = k == up;
                p.uarm[k] = hi ? limb(2.3f, 0.4f, t) : limb(0.5f, 0.3f, t);
                p.farm[k] = hi ? limb(2.5f, 0.45f, t) : limb(0.45f, 0.2f, t);
            }
            p.hipTilt = 0.15f * alt;
            p.pelvis.x = 0.05f * alt;
            break;
        case 3: {  // the bump with a clap at the chest
            p.pelvis.x = 0.12f * alt * b;
            p.hipTilt = 0.22f * alt * b;
            const float c = bounce(std::fmod(u * 2.f, 1.f));
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1;
                p.uarm[k] = limb(0.35f, 0.75f, t);
                p.farm[k] = side(V3{-0.75f + 0.5f * (1.f - c), 0.35f, 0.6f}, t);
            }
            break;
        }
        default: {  // bus stop
            const int k8 = n % 8;
            p.thigh[up] = limb(0.08f, k8 < 4 ? -0.35f * b : 0.3f * b, up ? 1 : -1);
            for (int k = 0; k < 2; ++k) { const int t = k ? 1 : -1; p.uarm[k] = limb(1.1f, 0.4f, t); p.farm[k] = limb(1.3f, 0.6f, t); }
            if (k8 >= 6) p.yaw = kTau * ease((float(k8 - 6) + u) * 0.5f);
            break;
        }
    }
    p.yaw += 0.15f * std::sin(var * 7.f);
    return p;
}

// Early 60s. 0 the twist: the body twisting left and right on every beat, arms bent at the side swinging against
// it, going down low into the knees over four bars and up again; 1 the twist on one leg (the other knee up); 2 the
// swim (crawl strokes over the head); 3 the monkey (fists pumping up and down by the head, bobbing); 4 the pony
// (hopping from foot to foot, hands holding the reins); 5 the hitchhike (thumb swept over the shoulder three
// times, then the other hand); 6 the watusi (arms swinging side to side in front, knees bending). The twist comes
// most often.
Pose twistMove(int move, float u, int n, float var) {
    Pose p;
    const float b = bounce(u), alt = (n % 2) ? 1.f : -1.f;
    const float tw = std::sin((float(n) + u) * kPi);  // one twist per beat, left and right
    for (int k = 0; k < 2; ++k) { const int t = k ? 1 : -1; p.thigh[k] = limb(0.12f, 0.2f, t); p.shin[k] = limb(0.08f, -0.3f, t); }
    static const int kPick[10] = {0, 0, 1, 0, 2, 3, 0, 4, 5, 6};
    switch (kPick[move % 10]) {
        case 0:
        case 1: {
            const bool oneLeg = kPick[move % 10] == 1;
            const float low = oneLeg ? 0.f : 0.5f - 0.5f * std::cos((float(n % 16) + u) / 16.f * kTau);  // down and up over 4 bars
            p.yaw = 0.55f * tw;
            p.pelvis.y = -0.22f * low;
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1;
                p.thigh[k] = limb(0.14f, 0.25f + 0.75f * low, t); p.shin[k] = limb(0.08f, -0.35f - 0.6f * low, t);
                // arms against the hips: bent at the elbows, swinging the other way
                p.uarm[k] = limb(0.55f, 0.35f - 0.45f * tw * float(t), t);
                p.farm[k] = limb(0.35f, 1.5f - 0.3f * tw * float(t), t);
            }
            p.spine = V3{0.08f * tw, 1, 0.12f + 0.2f * low}.norm();
            if (oneLeg) { p.thigh[1] = limb(0.15f, 1.1f, 1); p.shin[1] = limb(0.1f, 0.0f, 1); p.pelvis.y = 0.f; }
            break;
        }
        case 2: {  // swim: crawl strokes
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1;
                const float ph = (float(n) + u) * kPi + float(k) * kPi;
                p.uarm[k] = limb(0.4f, 1.6f + 1.2f * std::sin(ph), t);
                p.farm[k] = limb(0.3f, 1.9f + 1.2f * std::sin(ph + 0.6f), t);
            }
            p.hipTilt = 0.15f * tw;
            p.pelvis.x = 0.05f * tw;
            break;
        }
        case 3: {  // monkey
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1;
                const float upk = (k == n % 2) ? b : 0.f;
                p.uarm[k] = limb(0.5f, 1.1f + 1.2f * upk, t);
                p.farm[k] = limb(0.3f, 2.4f + 0.4f * upk, t);
            }
            p.spine = V3{0.1f * alt * b, 1, 0.15f}.norm();
            p.pelvis.y = -0.06f * b;
            p.head = V3{0.2f * alt, 1, 0.15f}.norm();
            break;
        }
        case 4: {  // pony: from foot to foot, holding the reins
            const int up = n % 2, s = up ? 1 : -1;
            p.pelvis.y = 0.04f * b;
            p.pelvis.x = 0.08f * alt;
            p.thigh[up] = limb(0.15f, 0.7f * b, s); p.shin[up] = limb(0.1f, -0.6f * b, s);
            for (int k = 0; k < 2; ++k) { const int t = k ? 1 : -1; p.uarm[k] = limb(0.3f, 0.5f + 0.15f * b, t); p.farm[k] = side(V3{-0.35f, 0.15f + 0.2f * b, 0.9f}, t); }
            break;
        }
        case 5: {  // hitchhike: thumb over the shoulder, three times one side, then the other
            const int h = (n / 4) % 2, s = h ? 1 : -1;
            const float sw = ease(u * 1.6f);
            p.uarm[h] = limb(0.9f + 0.6f * sw, 0.9f - 1.3f * sw, s);
            p.farm[h] = limb(1.1f + 0.7f * sw, 1.0f - 1.2f * sw, s);
            p.uarm[1 - h] = limb(0.4f, 0.1f, -s); p.farm[1 - h] = side(V3{-0.6f, 0.1f, 0.4f}, -s);  // hand on the hip
            p.yaw = -0.25f * float(s) * sw;
            p.pelvis.y = -0.04f * b;
            break;
        }
        default: {  // watusi
            for (int k = 0; k < 2; ++k) {
                const int t = k ? 1 : -1;
                p.uarm[k] = limb(0.35f + 0.5f * tw * float(t), 0.9f, t);
                p.farm[k] = limb(0.45f + 0.6f * tw * float(t), 1.0f, t);
                p.thigh[k] = limb(0.14f, 0.3f * b, t); p.shin[k] = limb(0.08f, -0.5f * b, t);
            }
            p.pelvis.y = -0.07f * b;
            p.pelvis.x = 0.08f * tw;
            break;
        }
    }
    p.yaw += 0.2f * std::sin(var * 6.f);
    return p;
}

void placeCouple(DanceStyle st, float x, float z, float face, V3& leader, V3& follower) {
    // lambada: body to body, shifted sideways so that the legs interlock like a zipper; tango / slow keep a
    // little distance
    const bool lambada = st == DanceStyle::Latin;
    const float gap = lambada ? 0.15f : st == DanceStyle::Tango ? 0.2f : st == DanceStyle::RockNRoll ? 0.42f : 0.17f;
    const float side = lambada ? -0.09f : 0.f;
    const float fx = std::sin(face), fz = std::cos(face), rx = std::cos(face), rz = -std::sin(face);
    leader = {x - fx * gap + rx * side, 0, z - fz * gap + rz * side};
    follower = {x + fx * gap - rx * side, 0, z + fz * gap - rz * side};
}

// Puts the couple's hands on each other (IK). m = leader, w = follower, spin / dip as in latinMove.
void coupleHands(DanceStyle st, Body& m, Body& w, float ms, float ws, bool spin, bool dip) {
    const V3 up{0, 1, 0};
    auto nearest = [](const Body& b, int k, const V3& a, const V3& c) {  // the target nearer to hand k's shoulder
        const V3 S = b.j[k == 0 ? ShL : ShR];
        return (a - S).len() < (c - S).len() ? a : c;
    };
    if (st == DanceStyle::Latin) {
        if (spin) {  // his left hand holds hers high above her head, his right one rests on his hip
            const V3 top = w.j[Head] + up * 0.3f;
            reach(m, 0, top, ms);
            reach(w, 1, top, ws);
            reach(m, 1, m.j[HipR] + m.side * 0.12f + up * 0.05f, ms);
            return;
        }
        if (dip) {  // his right arm under her back, her arms round his neck
            reach(m, 1, w.j[Chest] - w.fwd * 0.13f, ms);
            reach(m, 0, w.j[Pelvis] - w.side * 0.15f, ms);
        } else {
            for (int k = 0; k < 2; ++k)  // his hands on her hips
                reach(m, k, nearest(m, k, w.j[HipL] - w.side * 0.06f + up * 0.04f, w.j[HipR] + w.side * 0.06f + up * 0.04f), ms);
        }
        for (int k = 0; k < 2; ++k)  // her arms round his neck
            reach(w, k, nearest(w, k, m.j[Neck] - m.side * 0.07f - m.fwd * 0.07f, m.j[Neck] + m.side * 0.07f - m.fwd * 0.07f), ws);
        return;
    }
    if (st == DanceStyle::Tango) {  // closed embrace: his right hand on her back, joined hands out to his left
        reach(m, 1, w.j[Chest] - w.fwd * 0.12f - w.side * 0.06f, ms);
        const V3 joined = (m.j[ShL] + w.j[ShR]) * 0.5f - m.side * 0.42f + up * 0.08f;
        reach(m, 0, joined, ms);
        reach(w, 1, joined, ws);
        reach(w, 0, m.j[ShR] + up * 0.03f - m.fwd * 0.06f, ws);
        if (dip) reach(m, 1, w.j[Chest] - w.fwd * 0.12f, ms);
        return;
    }
    if (st == DanceStyle::RockNRoll) {  // jive: open position, his left hand holding her right
        if (dip) {  // the lift: his hands at her waist, hers on his shoulders
            for (int k = 0; k < 2; ++k) {
                reach(m, k, nearest(m, k, w.j[Pelvis] - w.side * 0.13f + up * 0.1f, w.j[Pelvis] + w.side * 0.13f + up * 0.1f), ms);
                reach(w, k, nearest(w, k, m.j[ShL] + up * 0.03f, m.j[ShR] + up * 0.03f), ws);
            }
            return;
        }
        const V3 mid = (m.j[ShL] + w.j[ShR]) * 0.5f;
        const V3 joined = spin ? w.j[Head] + up * 0.28f : V3{mid.x, m.j[Pelvis].y + 0.2f, mid.z};
        reach(m, 0, joined, ms);
        reach(w, 1, joined, ws);
        return;
    }
    // slow dance: his hands on her waist, hers on his shoulders
    for (int k = 0; k < 2; ++k) {
        reach(m, k, nearest(m, k, w.j[Pelvis] - w.side * 0.14f + up * 0.12f, w.j[Pelvis] + w.side * 0.14f + up * 0.12f), ms);
        reach(w, k, nearest(w, k, m.j[ShL] + up * 0.04f - m.fwd * 0.04f, m.j[ShR] + up * 0.04f - m.fwd * 0.04f), ws);
    }
}

// ------------------------------------------------------------------------------------------ the effect ---
constexpr int kHairNodes = 4;  // root on the head + three links
class DanceFloor : public Effect {
    struct Dancer {
        V3 base;          // where on the floor
        float face = 0;   // facing (radians)
        float scale = 1;  // height variation
        float var = 0;    // move variation
        int role = 0;     // couples: 0 leader, 1 follower (skirt)
        int partner = -1;
        bool hair = false;  // long hair (metalheads, women): two strands, simulated (verlet chains)
        int look = 0;       // 0 plain, 1 tutu (ballet), 2 twin tails (idols)
        int prop = 0;       // 0 none, 1 guitar, 2 bass, 3 drum kit, 4 mic stand, 5 hand mic
        std::array<std::array<V3, kHairNodes>, 2> hairP{}, hairQ{};  // node positions now / one step before
        bool hairInit = false;
    };
    struct Shot { float yaw, pitch, dist, ty, fov; V3 target; };
    int w_ = 0, h_ = 0;
    Canvas small_;
    std::vector<Dancer> dancers_;
    std::vector<Body> bodies_;
    std::vector<uint8_t> owner_;  // per pixel: which dancer (index + 1) covers it, so a rim never crosses its own body
    std::vector<std::array<V3, 2>> props_;  // per dancer: mic stand foot / mic (mic stand), mic tip (hand mic)
    DanceStyle style_ = DanceStyle::Club;
    int styleShown_ = -2;
    double firstT_ = -1;  // first frame: wait up to 6 s for the song's style before anybody dances
    bool waiting_ = true;
    BeatPlanner plan_;
    int beat_ = 0;
    double beatT_ = 0;      // time of the last beat (dance phase)
    float period_ = 0.5f;
    int move_ = 0, prevMove_ = 0, moveBeat_ = -100;
    bool polo_ = false;  // schunkeln: polonaise instead of the row  // breakdance: the move before and when it changed
    int crew_ = 1;          // breakdance: dancers on the floor now
    bool canon_ = false;
    int turn_ = 0;          // jumpstyle: 0 stomp, 1 half turn, 2 full turn at the end of this bar
    Shot shot_{0.f, 0.18f, 6.f, 1.0f, 1.1f, {0, 0.9f, 0}}, shotFrom_ = shot_;
    double shotT_ = 0;
    float bullet_ = 0;      // > 0: bullet time running (seconds left)
    float bulletYaw_ = 0;
    Pose frozen_;           // the pose held in bullet time
    float dropK_ = 0, flash_ = 0, energy_ = 0.5f, tiles_ = 0;
    std::vector<std::array<float, 4>> lights_;  // per spot: x, z, swing phase, hue

    int count() const { return int(dancers_.size()); }
    // styles that are one family: the detected one mostly, now and then another of the family
    static std::vector<DanceStyle> family(DanceStyle m) {
        switch (m) {
            case DanceStyle::Latin: return {DanceStyle::Latin, DanceStyle::Tango};
            case DanceStyle::Pop: return {DanceStyle::Pop, DanceStyle::Club, DanceStyle::Eurodance};
            case DanceStyle::Club: return {DanceStyle::Club, DanceStyle::Pop, DanceStyle::Eurodance};
            case DanceStyle::Eurodance: return {DanceStyle::Eurodance, DanceStyle::Club, DanceStyle::Pop};
            case DanceStyle::Rap: return {DanceStyle::Rap, DanceStyle::Breakdance};
            case DanceStyle::Band: return {DanceStyle::Band, DanceStyle::Headbang};
            case DanceStyle::Headbang: return {DanceStyle::Headbang, DanceStyle::Band};
            case DanceStyle::Slow: return {DanceStyle::Slow, DanceStyle::Band};  // a ballad: now and then the band plays it
            case DanceStyle::Kawaii: return {DanceStyle::Kawaii, DanceStyle::Band};  // now and then the metal band
            case DanceStyle::RockNRoll: return {DanceStyle::RockNRoll, DanceStyle::Band};  // the band plays it
            case DanceStyle::Disco: return {DanceStyle::Disco, DanceStyle::Club};
            case DanceStyle::Hakken: return {DanceStyle::Hakken, DanceStyle::Club};
            case DanceStyle::Schunkeln: return {DanceStyle::Schunkeln, DanceStyle::Pop};
            case DanceStyle::Twist: return {DanceStyle::Twist, DanceStyle::RockNRoll};
            default: return {m};
        }
    }
    // families whose members take turns about equally (lambada / tango, rap / breakdance, band / headbanging)
    static bool balanced(DanceStyle m) {
        return m == DanceStyle::Latin || m == DanceStyle::Rap || m == DanceStyle::Band || m == DanceStyle::Headbang;
    }
    static DanceStyle otherOf(DanceStyle m) {
        const auto f = family(m);
        return f.size() < 2 ? m : f[1 + size_t(frand(0, float(f.size() - 1) - 1e-3f))];
    }
    bool couples() const {
        return style_ == DanceStyle::Latin || style_ == DanceStyle::Tango || style_ == DanceStyle::Slow || style_ == DanceStyle::RockNRoll;
    }

    void lineup(DanceStyle st, float e) {
        dancers_.clear();
        dancers_.reserve(16);  // add() hands out pointers: no reallocation while lining up
        auto add = [&](float x, float z, float face, int role = 0, int partner = -1) {
            Dancer d;
            d.base = {x, 0, z}; d.face = face; d.role = role; d.partner = partner;
            d.scale = role == 1 ? frand(0.9f, 0.95f) : frand(0.96f, 1.06f);
            d.var = frand(0, 1);
            d.hair = role == 1 || (st == DanceStyle::Headbang && frand() < 0.8f);
            dancers_.push_back(d);
            return &dancers_.back();
        };
        switch (st) {
            case DanceStyle::Breakdance: {
                // a crew of 1 … 5: the soloist in front, the others in an arc behind
                const int n = crew_;
                for (int i = 0; i < n; ++i) {
                    const float a = n == 1 ? 0.f : (float(i) / (n - 1) - 0.5f) * 2.2f;
                    add(i == 0 ? 0.f : std::sin(a) * 2.2f, i == 0 ? 0.f : -1.2f - std::cos(a) * 0.4f, 0.f);
                }
                break;
            }
            case DanceStyle::Latin:
            case DanceStyle::Slow:
            case DanceStyle::RockNRoll:
            case DanceStyle::Tango: {
                const int pairs = st == DanceStyle::Tango ? (e > 0.7f ? 2 : 1) : std::clamp(int(1 + e * 2.5f), 1, 3);
                for (int i = 0; i < pairs; ++i) {
                    const float x = pairs == 1 ? 0.f : (float(i) / (pairs - 1) - 0.5f) * 3.4f, z = i == pairs / 2 ? 0.f : -1.0f;
                    const float face = frand(-0.5f, 0.5f) + 1.5708f;  // couples side-on to the camera
                    V3 l, f;
                    placeCouple(st, x, z, face, l, f);
                    add(l.x, l.z, face, 0, count() + 1);
                    add(f.x, f.z, face + kPi, 1, count() - 1);
                }
                break;
            }
            case DanceStyle::Headbang: {
                const int n = std::clamp(int(3 + e * 4), 3, 7);
                for (int i = 0; i < n; ++i) add((float(i) / (n - 1) - 0.5f) * 5.f, (i % 2) * -0.8f, frand(-0.2f, 0.2f));
                break;
            }
            case DanceStyle::Pop: {  // the solo dancer in front, with more energy two backing dancers behind her
                add(0.f, 0.3f, 0.f, 1);
                if (e > 0.55f) { add(-1.4f, -0.9f, 0.f, 1); add(1.4f, -0.9f, 0.f, 1); }
                break;
            }
            case DanceStyle::Band: {  // drummer at the back, guitar left, bass right, singer in front
                auto* dr = add(0.55f, -1.9f, -0.1f); dr->prop = 3; dr->hair = frand() < 0.5f;
                auto* g = add(-1.7f, -0.5f, 0.35f); g->prop = 1; g->hair = frand() < 0.7f;
                auto* bs = add(1.7f, -0.7f, -0.35f); bs->prop = 2; bs->hair = frand() < 0.5f;
                if (styleShown_ == int(DanceStyle::Kawaii)) {  // kawaii metal: the band alone, or an idol singing
                    if (frand() < 0.6f) { auto* sg = add(-0.3f, 0.3f, 0.05f, 1); sg->prop = 4; sg->look = 2; }
                    break;
                }
                auto* sg = add(-0.3f, 0.3f, 0.05f, frand() < 0.3f ? 1 : 0); sg->prop = 4;
                sg->hair = sg->role == 1 || frand() < 0.6f;
                break;
            }
            case DanceStyle::Rap: {  // one rapper, with more energy two (him and her)
                const bool two = e > 0.5f && frand() < 0.7f;
                auto* r = add(two ? -0.75f : 0.f, 0.2f, two ? 0.25f : 0.f, frand() < 0.25f ? 1 : 0); r->prop = 5;
                if (two) { auto* r2 = add(0.75f, 0.f, -0.25f, r->role == 1 ? 0 : 1); r2->prop = 5; }
                for (auto& d : dancers_) d.hair = d.role == 1;
                break;
            }
            case DanceStyle::Classical: {  // ballerinas: one, or three in a row
                const int n = e > 0.55f ? 3 : 1;
                for (int i = 0; i < n; ++i) {
                    auto* b = add(n == 1 ? 0.f : (float(i) - 1.f) * 1.6f, i == 1 ? 0.2f : -0.6f, 0.f, 1);
                    b->look = 1; b->hair = false; b->var = 0.3f;  // in sync
                }
                break;
            }
            case DanceStyle::Bhangra: {  // a group in a V, in sync
                const int n = e > 0.5f ? 5 : 3;
                for (int i = 0; i < n; ++i) {
                    const float k = float(i) - float(n - 1) * 0.5f;
                    auto* d = add(k * 1.15f, -std::abs(k) * 0.55f, 0.f, i % 2);
                    d->var = 0.3f;
                }
                break;
            }
            case DanceStyle::Hakken: {  // a crowd, everybody stomping on their own
                const int n = std::clamp(int(3 + e * 4), 3, 7);
                for (int i = 0; i < n; ++i)
                    add((float(i) / float(n - 1) - 0.5f) * 4.2f + frand(-0.2f, 0.2f), (i % 2) * -1.0f + frand(-0.2f, 0.2f), frand(-0.3f, 0.3f),
                        frand() < 0.3f ? 1 : 0);
                break;
            }
            case DanceStyle::Schunkeln: {
                if (polo_) {  // polonaise: a line (positions follow a path while posing)
                    for (int i = 0; i < 8; ++i) add(0.f, 0.f, 0.f, i % 2);
                } else {      // one row arm in arm, a second one behind with more energy
                    const int n = 6;
                    for (int i = 0; i < n; ++i) add((float(i) - 2.5f) * 0.62f, 0.2f, 0.f, i % 2);
                    if (e > 0.5f)
                        for (int i = 0; i < 5; ++i) add((float(i) - 2.f) * 0.62f, -1.1f, 0.f, (i + 1) % 2);
                }
                for (auto& d : dancers_) d.var = 0.f;
                break;
            }
            case DanceStyle::Twist: {  // a party crowd in two rows, men and women facing each other loosely
                const int n = std::clamp(int(4 + e * 3), 4, 7);
                for (int i = 0; i < n; ++i) {
                    const bool back = i >= (n + 1) / 2;
                    const int row = back ? n - (n + 1) / 2 : (n + 1) / 2, k = back ? i - (n + 1) / 2 : i;
                    const float x = row == 1 ? 0.f : (float(k) / float(row - 1) - 0.5f) * 3.4f + (back ? 0.5f : 0.f);
                    auto* d = add(x + frand(-0.15f, 0.15f), back ? -1.3f : 0.1f, (i % 2 ? 0.45f : -0.45f) + frand(-0.2f, 0.2f), i % 2);
                    d->var = frand() < 0.6f ? 0.5f : frand(0, 1);  // mostly in step
                }
                break;
            }
            case DanceStyle::Disco: {  // the soloist in front, with more energy a line of dancers behind
                add(0.f, 0.4f, 0.f, 0);
                if (e > 0.45f)
                    for (int i = 0; i < 4; ++i) add((float(i) - 1.5f) * 1.25f, -1.1f, 0.f, i % 2);
                for (auto& d : dancers_) d.var = 0.6f;  // in sync
                break;
            }
            case DanceStyle::Kawaii: {  // three idols with twin tails
                for (int i = 0; i < 3; ++i) { auto* k = add((float(i) - 1.f) * 1.4f, i == 1 ? 0.25f : -0.35f, 0.f, 1); k->look = 2; k->var = 0.5f; }
                break;
            }
            case DanceStyle::Eurodance: {  // singer and rapper in front, two backing dancers
                add(-0.6f, 0.3f, 0.1f, 1);
                auto* m = add(0.6f, 0.3f, -0.1f, 0); m->prop = 5;
                add(-1.9f, -1.0f, 0.f, 1); add(1.9f, -1.0f, 0.f, 1);
                for (auto& d : dancers_) d.var = 0.4f;  // in sync
                break;
            }
            case DanceStyle::Jumpstyle: {  // a line jumping in sync
                const int n = std::clamp(int(2 + e * 3), 2, 5);
                for (int i = 0; i < n; ++i) add(n == 1 ? 0.f : (float(i) / (n - 1) - 0.5f) * 3.6f, (i % 2) * -0.6f, 0.f);
                break;
            }
            default: {  // club crowd
                const int n = std::clamp(int(3 + e * 6), 3, 9), front = (n + 1) / 2;
                for (int i = 0; i < n; ++i) {
                    const bool back = i >= front;
                    const int row = back ? n - front : front, k = back ? i - front : i;
                    const float x = row == 1 ? 0.f : (float(k) / (row - 1) - 0.5f) * (back ? 3.6f : 3.0f) + (back ? 0.4f : 0.f);
                    add(x + frand(-0.2f, 0.2f), (back ? -1.6f : 0.f) + frand(-0.25f, 0.25f), frand(-0.4f, 0.4f));
                }
                break;
            }
        }
    }

    Shot pickShot(bool cut) {
        Shot s;
        const int k = int(frand(0, 5));
        const bool bb = style_ == DanceStyle::Breakdance;
        if (style_ == DanceStyle::Pop) {  // music-video framing on the solo dancer
            const float d = cut ? frand(2.6f, 4.2f) : 3.6f;
            return {frand(-0.5f, 0.5f), frand(0.02f, 0.25f), d, 0, 0.9f, {0, 1.0f, 0.2f}};
        }
        if (style_ == DanceStyle::Band) {  // the whole stage, now and then close on the singer or a guitarist
            const int w = cut ? int(frand(0, 4)) : 0;
            if (w == 1) return {frand(-0.4f, 0.4f), 0.08f, 2.8f, 0, 0.9f, {0, 1.35f, 0.3f}};
            if (w == 2) return {frand(0.3f, 0.7f), 0.1f, 3.0f, 0, 0.9f, {-1.6f, 1.1f, -0.5f}};
            return {frand(-0.35f, 0.35f), frand(0.1f, 0.25f), frand(5.5f, 6.5f), 0, 0.9f, {0, 1.0f, -0.7f}};
        }
        if (style_ == DanceStyle::Schunkeln && polo_) return {frand(-0.4f, 0.4f), frand(0.3f, 0.45f), 7.5f, 0, 0.9f, {0, 0.6f, -0.7f}};
        if (style_ == DanceStyle::Rap) return {frand(-0.5f, 0.5f), frand(-0.05f, 0.12f), cut ? frand(2.6f, 4.0f) : 3.6f, 0, 0.95f, {0, 1.15f, 0.1f}};
        if (style_ == DanceStyle::Classical || style_ == DanceStyle::Kawaii) {
            const float d = count() == 1 ? (cut ? frand(2.8f, 3.8f) : 3.3f) : (cut ? frand(3.6f, 5.0f) : 4.6f);
            return {frand(-0.4f, 0.4f), frand(0.08f, 0.22f), d, 0, 0.9f, {0, 1.0f, count() == 1 ? 0.f : -0.1f}};
        }
        s.target = {0, bb ? 0.7f : 0.95f, -0.4f};
        s.fov = 1.1f;
        switch (cut ? k : 0) {
            case 1: s = {frand(0.7f, 1.1f) * (frand() < 0.5f ? 1 : -1), 0.12f, 4.2f, 0, 0.85f, {0, 0.8f, -0.3f}}; break;   // side
            case 2: s = {frand(-0.4f, 0.4f), 0.6f, 5.0f, 0, 0.85f, {0, 0.5f, -0.5f}}; break;                          // from above
            case 3: s = {frand(-0.5f, 0.5f), 0.02f, bb ? 2.6f : 3.0f, 0, 1.0f, {0, bb ? 0.6f : 1.0f, 0}}; break;     // low, close
            case 4: s = {frand(-0.3f, 0.3f), 0.22f, 3.0f, 0, 0.9f, {0, 1.0f, 0}}; break;                               // medium
            default: s = {frand(-0.25f, 0.25f), 0.2f, 5.0f, 0, 0.85f, {0, 0.9f, -0.5f}}; break;                         // wide front
        }
        return s;
    }

    // all dancers' joints for this moment
    void pose(double t, float u) {
        const float ft = float(t);
        bodies_.assign(dancers_.size(), Body{});
        props_.assign(dancers_.size(), {V3{}, V3{}});
        for (size_t i = 0; i < dancers_.size(); ++i) {
            const Dancer& d = dancers_[i];
            Pose p;
            const int n = beat_;
            bool floorMove = false;  // lying / standing on hands: put the lowest point onto the floor
            switch (style_) {
                case DanceStyle::Breakdance: {
                    // the soloist (index 0) goes down to the floor; the crew does standing moves in sync, or all of
                    // them follow the soloist one after the other (canon)
                    static const int stand[3] = {0, 1, 7};
                    auto moveOf = [&](int mv) { return i == 0 || canon_ ? mv % kBreakMoves : stand[mv % 3]; };
                    const int ni = canon_ ? n - int(i) * 2 : n;
                    p = breakMove(moveOf(move_), u, ni, d.var, energy_);
                    const int mv = moveOf(move_);
                    floorMove = !(mv == 0 || mv == 1 || mv == 7) && !(i == 0 && bullet_ > 0);
                    if (beat_ == moveBeat_ && moveOf(prevMove_) != moveOf(move_))  // smooth change during the first beat
                        p = blend(breakMove(moveOf(prevMove_), u, ni, d.var, energy_), p, ease(u));
                    if (i == 0 && bullet_ > 0) p = frozen_;
                    else if (dropK_ > 0.6f && i != 0) p = blend(p, jumpPose(bounce(u)), 0.7f);
                    break;
                }
                case DanceStyle::Latin: p = latinMove(d.role, u, n, dropK_ > 0, ease(dropK_ * 1.5f)); break;
                case DanceStyle::Tango: p = tangoMove(d.role, u, n, dropK_ > 0, ease(dropK_ * 1.5f)); break;
                case DanceStyle::Headbang: p = headbangMove(move_ + (i % 4 == 3 ? 1 : 0), i % 3 == 0, u, n, std::max(0.4f, energy_)); break;
                case DanceStyle::Slow: p = slowMove(d.role, u, n); break;
                case DanceStyle::Pop: p = popMove(move_, u, n, d.var); break;
                case DanceStyle::Band: {
                    const int inst = d.prop == 3 ? 3 : d.prop == 1 ? 1 : d.prop == 2 ? 2 : 0;
                    p = bandMove(inst, u, n, energy_, dropK_ > 0.6f);
                    if (dropK_ > 0.6f && (inst == 1 || inst == 2) && n % 2 == 0) p = blend(p, jumpPose(bounce(u) * 0.6f), 0.4f);
                    break;
                }
                case DanceStyle::Rap: {
                    p = rapMove(move_ + int(i), u, n, d.var, energy_);
                    if (dropK_ > 0.5f) {  // hands up (the mic stays at the mouth)
                        p.uarm[1] = limb(2.6f, 0.3f, 1); p.farm[1] = limb(2.8f, 0.3f, 1);
                    }
                    break;
                }
                case DanceStyle::Classical: {
                    p = balletMove(move_, u, n, d.var);
                    if (dropK_ > 0.4f) p = blend(p, grandJete(bounce(std::min(1.f, u * 1.2f))), ease((dropK_ - 0.4f) * 2.5f));
                    break;
                }
                case DanceStyle::Kawaii: {
                    // the culture shock: cute idol moves, then headbanging with flying twin tails
                    // (mostly cute: a third of the phrases and the drops are metal – not every loud part, or a song
                    //  that is loud throughout would hardly show the idol dance)
                    const bool metal = (move_ % 3 == 2 && energy_ > 0.45f) || dropK_ > 0.3f;
                    p = metal ? headbangMove(move_ / 3, false, u, n, std::max(0.6f, energy_)) : kawaiiMove(move_, u, n, d.var);
                    if (dropK_ > 0.6f) p = blend(p, jumpPose(bounce(u)), ease((dropK_ - 0.6f) * 2.5f));
                    break;
                }
                case DanceStyle::Eurodance: {
                    p = euroMove(move_, u, n, d.var);
                    if (dropK_ > 0.5f) p = blend(p, jumpPose(bounce(u)), ease((dropK_ - 0.5f) * 2.f));
                    break;
                }
                case DanceStyle::Bhangra: {
                    p = bhangraMove(move_, u, n, d.var);
                    floorMove = move_ % 4 == 3;  // the half squat: feet on the floor
                    if (dropK_ > 0.5f) p = blend(p, jumpPose(bounce(u)), ease((dropK_ - 0.5f) * 2.f));
                    break;
                }
                case DanceStyle::Hakken: p = hakkenMove(move_ + int(i), u, n, d.var); break;
                case DanceStyle::RockNRoll: {
                    p = rockMove(d.role, u, n);
                    if (dropK_ > 0.15f) {  // the lift: she jumps, knees tucked, he dips into his knees
                        const float k = ease(std::min(1.f, dropK_ * 2.f));
                        if (d.role == 1) { Pose j = jumpPose(bounce(u)); j.pelvis.y += 0.15f * bounce(u); p = blend(p, j, k); }
                        else { p.pelvis.y -= 0.1f * k; for (int j = 0; j < 2; ++j) { p.thigh[j] = limb(0.15f, 0.5f * k, j ? 1 : -1); p.shin[j] = limb(0.05f, -0.5f * k, j ? 1 : -1); } }
                    }
                    break;
                }
                case DanceStyle::Schunkeln: p = schunkelMove(polo_, i == 0, u, n); break;
                case DanceStyle::Twist: {
                    const int mv = move_ + (d.var == 0.5f ? 0 : int(i));
                    p = twistMove(mv, u, n, d.var);
                    floorMove = mv % 10 != 7 && dropK_ <= 0.5f;  // down low: feet stay on the floor (the pony and the drop jump)
                    if (dropK_ > 0.5f) p = blend(p, jumpPose(bounce(u)), ease((dropK_ - 0.5f) * 2.f));
                    break;
                }
                case DanceStyle::Disco: {
                    p = discoMove(move_ + (i == 0 ? 0 : 1), u, n, d.var);
                    if (dropK_ > 0.5f && i == 0) {  // the soloist strikes the pose: finger up, hip out
                        Pose f = discoMove(0, 0.f, 0, d.var);
                        p = blend(p, f, ease((dropK_ - 0.5f) * 2.f));
                    }
                    break;
                }
                case DanceStyle::Jumpstyle: {
                    p = jumpstyleMove(u, n, turn_);
                    if (dropK_ > 0.5f) p = blend(p, jumpPose(bounce(u)), ease((dropK_ - 0.5f) * 2.f));
                    break;
                }
                default: {
                    p = clubMove(move_ + int(d.var * 3.f), u, n, d.var, energy_);
                    if (dropK_ > 0.5f) p = blend(p, jumpPose(bounce(u)), ease((dropK_ - 0.5f) * 2.f));
                    break;
                }
            }
            // knee bounces: the feet stay on the floor (the pelvis sinks into the knees, nobody floats)
            if (style_ == DanceStyle::Rap || style_ == DanceStyle::Band || (style_ == DanceStyle::Eurodance && dropK_ < 0.5f))
                floorMove = true;
            // couples turn slowly together around their middle (lambada: mostly in profile)
            float face = d.face;
            V3 base = d.base;
            if (d.partner >= 0 && style_ != DanceStyle::Tango) {
                const Dancer& o = dancers_[size_t(d.partner)];
                const V3 mid = (d.base + o.base) * 0.5f;
                const float turn = style_ == DanceStyle::Slow ? ft * 0.25f : 0.9f * std::sin(ft * 0.35f + (d.role == 0 ? d.var : o.var));
                const float ct = std::cos(turn), st = std::sin(turn);
                const V3 rel = d.base - mid;
                base = mid + V3{rel.x * ct + rel.z * st, 0, -rel.x * st + rel.z * ct};
                face = d.face + turn;
            }
            if (style_ == DanceStyle::RockNRoll && d.role == 1 && beat_ % 8 >= 6)  // she spins under his arm
                face += kTau * ease((float(beat_ % 8 - 6) + u) * 0.5f);
            if (style_ == DanceStyle::Schunkeln && polo_) {  // polonaise: one after the other along a figure eight
                const float sp = (float(beat_) + u) * 0.3f - float(i) * 0.62f, a2 = sp * 0.2f;
                base = V3{2.5f * std::sin(a2), 0, -0.7f + 1.3f * std::sin(2.f * a2)};
                face = std::atan2(2.5f * std::cos(a2), 2.6f * std::cos(2.f * a2));
            }
            if (style_ == DanceStyle::Tango && d.partner >= 0) {  // promenade: the couple travels along a line
                const float travel = std::sin(beat_ * 0.39f + u * 0.39f) * 1.4f;
                const float lf = d.role == 0 ? d.face : dancers_[size_t(d.partner)].face;  // both travel the same way
                base = base + V3{std::cos(lf) * travel, 0, -std::sin(lf) * travel};
            }
            bodies_[i] = solve(p, base, face, d.scale);
            // ground contact: nobody sinks into the floor; floor moves also don't hover above it
            float lo = 1e9f;
            for (int j = 0; j < kJoints; ++j) lo = std::min(lo, bodies_[i].j[size_t(j)].y - (j == Head ? 0.11f : 0.05f) * d.scale);
            if (lo < 0 || floorMove)
                for (auto& q : bodies_[i].j) q.y -= lo;
            // microphones: the left hand at the mouth (hand mic), or on the mic of a stand in front
            Body& b = bodies_[i];
            const V3 up{0, 1, 0};
            if (d.prop == 5) {
                const V3 mouth = b.j[Head] + b.fwd * (0.09f * d.scale) - up * (0.06f * d.scale);
                reach(b, 0, mouth + b.side * (-0.03f * d.scale), d.scale);
                props_[i] = {b.j[HaL], b.j[HaL] + (mouth - b.j[HaL]).norm() * (0.13f * d.scale)};
            } else if (d.prop == 1 || d.prop == 2) {  // guitar / bass: fretting hand on the neck, strumming hand at the body
                const bool rock = style_ == DanceStyle::Band && dropK_ > 0.6f;
                const V3 gb = b.j[Pelvis] + b.fwd * (0.17f * d.scale) + b.side * (0.07f * d.scale) + up * (0.02f * d.scale);
                const V3 dir = rock ? (b.side * -0.5f + up * 0.85f + b.fwd * 0.1f).norm() : (b.side * -0.85f + up * 0.42f + b.fwd * 0.15f).norm();
                reach(b, 0, gb + dir * ((d.prop == 2 ? 0.6f : 0.52f) - 0.08f * std::sin((n + u) * kPi * 0.25f)) * d.scale, d.scale);
                const float osc = std::sin((float(n) + u) * kPi * (d.prop == 1 ? 2.f : 1.f));
                reach(b, 1, gb + up * (0.08f * osc * d.scale) + b.fwd * (0.07f * d.scale) + b.side * (0.03f * d.scale), d.scale);
                props_[i] = {gb, dir};
            } else if (d.prop == 4) {
                const V3 ff{std::sin(face), 0, std::cos(face)};
                const V3 foot = V3{base.x, 0, base.z} + ff * (0.36f * d.scale);
                const V3 mic = foot + up * (1.5f * d.scale);
                reach(b, 0, mic - up * (0.07f * d.scale) - ff * (0.02f * d.scale), d.scale);
                props_[i] = {foot, mic};
            }
        }
        if (style_ == DanceStyle::Schunkeln) {  // arm in arm with the neighbours / hands on the shoulders in front
            const V3 up{0, 1, 0};
            for (size_t i = 0; i < dancers_.size(); ++i) {
                Body& b = bodies_[i];
                if (polo_) {
                    if (i == 0) continue;
                    const Body& f = bodies_[i - 1];
                    reach(b, 0, f.j[ShL] + up * 0.02f, dancers_[i].scale);
                    reach(b, 1, f.j[ShR] + up * 0.02f, dancers_[i].scale);
                    continue;
                }
                for (int k = 0; k < 2; ++k) {  // the neighbour on this side (same row, within reach): hook into the elbow
                    const float sgn = k ? 1.f : -1.f;
                    for (size_t j = 0; j < dancers_.size(); ++j) {
                        if (j == i) continue;
                        const V3 dlt = bodies_[j].j[Pelvis] - b.j[Pelvis];
                        if (std::abs(dlt.z) > 0.4f || dlt.len() > 0.9f || dlt.dot(b.side) * sgn <= 0) continue;
                        reach(b, k, bodies_[j].j[k ? ElL : ElR] - up * 0.05f + b.fwd * 0.05f, dancers_[i].scale);
                    }
                }
            }
        }
        if (couples())  // hands on the partner
            for (size_t i = 0; i < dancers_.size(); ++i)
                if (dancers_[i].role == 0 && dancers_[i].partner >= 0) {
                    const size_t j = size_t(dancers_[i].partner);
                    const bool spin = (style_ == DanceStyle::Latin || style_ == DanceStyle::RockNRoll) && beat_ % 8 >= 6;
                    coupleHands(style_, bodies_[i], bodies_[j], dancers_[i].scale, dancers_[j].scale, spin, dropK_ > 0.15f);
                }
    }

    // instruments and microphones, drawn like the bodies (rim pass, then dark)
    template <class Project, class Cap>
    void drawProp(const Dancer& d, const Body& b, const std::array<V3, 2>& pp, Project& project, Cap& cap, float grow, float dy,
                  const Rgb& col) const {
        (void)project;
        const V3 up{0, 1, 0};
        switch (d.prop) {
            case 1:
            case 2: {  // guitar / bass: body at the right hip, neck to the fretting (left) hand and beyond
                const bool bass = d.prop == 2;
                const V3 body = pp[0], dir = pp[1];
                const V3 tip = body + dir * ((bass ? 0.95f : 0.78f) * d.scale);
                cap(body - dir * (0.1f * d.scale), body - dir * (0.1f * d.scale), 0.17f * d.scale, 0.17f * d.scale, grow, dy, col);  // lower bout
                cap(body + dir * (0.06f * d.scale), body + dir * (0.06f * d.scale), 0.13f * d.scale, 0.13f * d.scale, grow, dy, col);  // upper bout
                cap(body, tip, 0.025f * d.scale, 0.02f * d.scale, grow, dy, col);                                                      // neck
                cap(tip, tip + dir * (0.09f * d.scale), 0.035f * d.scale, 0.03f * d.scale, grow, dy, col);                              // head
                break;
            }
            case 3: {  // drum kit in front of the seated drummer, sticks in the hands
                const float f = d.face;
                const V3 fw{std::sin(f), 0, std::cos(f)}, sd{std::cos(f), 0, -std::sin(f)};
                const V3 o = d.base;
                auto at = [&](float x, float y, float z) { return o + sd * x + up * y + fw * z; };
                cap(at(0, 0.32f, 0.62f), at(0, 0.32f, 0.62f), 0.3f, 0.3f, grow, dy, col);                         // bass drum
                cap(at(-0.32f, 0.62f, 0.42f), at(-0.02f, 0.62f, 0.42f), 0.06f, 0.06f, grow, dy, col);              // snare
                cap(at(-0.17f, 0.86f, 0.55f), at(-0.17f, 0.86f, 0.55f), 0.11f, 0.11f, grow, dy, col);              // toms
                cap(at(0.17f, 0.86f, 0.55f), at(0.17f, 0.86f, 0.55f), 0.12f, 0.12f, grow, dy, col);
                cap(at(0.42f, 0.5f, 0.3f), at(0.42f, 0.5f, 0.3f), 0.16f, 0.16f, grow, dy, col);                  // floor tom
                cap(at(-0.42f, 0.f, 0.32f), at(-0.42f, 1.0f, 0.32f), 0.012f, 0.012f, grow, dy, col);             // hi-hat
                cap(at(-0.55f, 1.0f, 0.32f), at(-0.29f, 1.0f, 0.32f), 0.015f, 0.015f, grow, dy, col);
                cap(at(-0.5f, 0.f, 0.6f), at(-0.5f, 1.3f, 0.6f), 0.012f, 0.012f, grow, dy, col);                 // crash
                cap(at(-0.68f, 1.33f, 0.6f), at(-0.32f, 1.27f, 0.6f), 0.014f, 0.014f, grow, dy, col);
                cap(at(0.55f, 0.f, 0.55f), at(0.55f, 1.2f, 0.55f), 0.012f, 0.012f, grow, dy, col);               // ride
                cap(at(0.36f, 1.17f, 0.55f), at(0.76f, 1.23f, 0.55f), 0.014f, 0.014f, grow, dy, col);
                cap(at(0, 0.f, -0.05f), at(0, 0.48f, -0.05f), 0.03f, 0.03f, grow, dy, col);                       // stool
                for (int k = 0; k < 2; ++k) {                                                                     // sticks
                    const int h = k ? HaR : HaL, e = k ? ElR : ElL;
                    const V3 dir = (b.j[size_t(h)] - b.j[size_t(e)]).norm();
                    cap(b.j[size_t(h)] - dir * 0.03f, b.j[size_t(h)] + dir * 0.36f, 0.012f, 0.009f, grow, dy, col);
                }
                break;
            }
            case 4:  // mic stand: foot, pole, mic
                cap(pp[0] + V3{-0.12f, 0, 0}, pp[0] + V3{0.12f, 0, 0}, 0.02f, 0.02f, grow, dy, col);
                cap(pp[0], pp[1] - up * 0.05f, 0.012f, 0.012f, grow, dy, col);
                cap(pp[1] - up * 0.06f, pp[1] + (b.j[Head] - pp[1]).norm() * 0.04f, 0.022f, 0.03f, grow, dy, col);
                break;
            case 5:  // hand mic
                cap(pp[0], pp[1], 0.022f, 0.032f, grow, dy, col);
                break;
            default: break;
        }
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        lights_.clear();
        for (int i = 0; i < 4; ++i) lights_.push_back({(i - 1.5f) * 2.4f, -3.5f, frand(0, kTau), i / 4.f});
        lineup(style_, energy_);
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            plan_.tempo(a, t);
            period_ = plan_.period > 0.2f ? plan_.period : a.song_bpm > 0 ? 60.f / a.song_bpm : 0.5f;  // the beats' real gap
            energy_ += (a.energy - energy_) * std::min(1.f, fdt * 0.5f);
            const bool drop = drop_now(a, t, dt);
            // style: from the song analysis (files); live sources / not analysed yet: club
            if (firstT_ < 0) firstT_ = t;
            waiting_ = a.dance_style == -1 && t - firstT_ < 6.0;  // files: wait for the analysis; live: start right away
            DanceStyle want = a.dance_style >= 0 ? DanceStyle(a.dance_style) : DanceStyle::Club;
            if (int(want) != styleShown_) {
                // latin songs (no explicit tango tag): lambada or tango, chosen at random and changed now and then;
                // pop and club are one family (hard to tell apart): mostly the detected one, now and then the other
                style_ = want;
                if (frand() < (balanced(want) ? 0.4f : 0.25f)) style_ = otherOf(want);
                styleShown_ = int(want);
                crew_ = 1 + int(frand(0, 3));
                lineup(style_, energy_);
                shotFrom_ = shot_ = pickShot(false);
            }
            if (a.beat) {
                ++beat_;
                beatT_ = t;
                tiles_ = 1.f;
                if (beat_ % 32 == 16 && style_ == DanceStyle::Schunkeln && frand() < 0.4f) {  // row ↔ polonaise
                    polo_ = !polo_;
                    lineup(style_, energy_);
                    shotFrom_ = shot_ = pickShot(false);
                }
                if (beat_ % 32 == 0 && styleShown_ >= 0 && family(DanceStyle(styleShown_)).size() > 1) {
                    const DanceStyle main = DanceStyle(styleShown_);
                    const bool latin = balanced(main);
                    DanceStyle next = style_;
                    if (style_ == main) { if (frand() < (latin ? 0.4f : 0.25f)) next = otherOf(main); }
                    else if (frand() < (latin ? 0.4f : 0.6f)) next = main;
                    if (next != style_) { style_ = next; lineup(style_, energy_); shotFrom_ = shot_ = pickShot(false); }
                }
                // every 8 beats a new move; breakdance: every 16 a new crew size and formation, cut every 8
                if (beat_ % 8 == 0) {
                    prevMove_ = move_;
                    move_ = int(frand(0, 64));
                    moveBeat_ = beat_;
                    {  // jumpstyle bar: stomps, half / full turn, quarter turns, kick and turn
                        const float r = frand();
                        turn_ = r < 0.3f ? 0 : r < 0.45f ? 1 : r < 0.55f ? 2 : r < 0.8f ? 3 : 4;
                    }
                    if (style_ == DanceStyle::Breakdance) {
                        if (beat_ % 16 == 0) {
                            crew_ = std::clamp(1 + int(frand(0, 5)), 1, 5);
                            canon_ = frand() < 0.4f;
                            lineup(style_, energy_);
                        }
                        shotFrom_ = shot_ = pickShot(true);  // hard cut
                        shotT_ = t;
                    } else if (beat_ % 16 == 0) {
                        shotFrom_ = shot_;
                        shot_ = pickShot(true);  // soft camera move
                        shotT_ = t;
                    }
                }
            }
            tiles_ *= std::pow(0.03f, fdt);
            flash_ *= std::pow(0.05f, fdt);
            dropK_ = std::max(0.f, dropK_ - fdt * 0.35f);
            if (drop) {
                flash_ = 1.f;
                dropK_ = 1.f;
                if (style_ == DanceStyle::Breakdance) {  // bullet time on the soloist
                    bullet_ = 3.2f;
                    bulletYaw_ = 0;
                    frozen_ = jumpPose(1.f);
                    shot_ = shotFrom_ = {0.f, 0.08f, 3.0f, 0, 1.0f, dancers_.empty() ? V3{0, 1.25f, 0} : dancers_[0].base + V3{0, 1.25f, 0}};
                }
            }
            if (bullet_ > 0) {
                bullet_ = std::max(0.f, bullet_ - fdt);
                bulletYaw_ += fdt * 1.9f;  // ~ a full turn around the frozen dancer
            }
        }
        const float u = std::clamp(float((t - beatT_) / std::max(0.2f, period_)), 0.f, 1.f);
        // the bodies are the same for both eyes: posed once per frame (primary eye), hair swings with a lag
        if (v.primary || bodies_.size() != dancers_.size()) {
            pose(t, u);
            for (size_t i = 0; i < dancers_.size(); ++i) {
                Dancer& d = dancers_[i];
                if (!d.hair) continue;
                const Body& b = bodies_[i];
                const V3 hd = (b.j[Head] - b.j[Neck]).norm();
                const float seg = 0.125f * d.scale, headR = 0.115f * d.scale;
                for (int k = 0; k < 2; ++k) {
                    auto& P = d.hairP[size_t(k)];
                    auto& Q = d.hairQ[size_t(k)];
                    // root: back of the head, a little to each side
                    const V3 root = d.look == 2 ? b.j[Head] + hd * (0.07f * d.scale) - b.fwd * 0.02f + b.side * (k ? 0.1f : -0.1f) * d.scale
                                                : b.j[Head] + hd * 0.05f - b.fwd * 0.06f + b.side * (k ? 0.05f : -0.05f);
                    if (!d.hairInit || (root - P[0]).len() > 0.5f) {  // first frame / jumped (new line-up): hang down
                        for (int n = 0; n < kHairNodes; ++n) P[size_t(n)] = Q[size_t(n)] = root + V3{0, -seg * float(n), 0} - b.fwd * (0.02f * float(n));
                        continue;
                    }
                    if (fdt <= 0) continue;
                    // verlet with gravity, sub-stepped; the root follows the head, so fast nods and circles fling
                    // the hair outwards and it whips after
                    const int steps = 4;
                    const float h = std::min(fdt, 0.05f) / float(steps);
                    const V3 root0 = P[0];
                    for (int st = 1; st <= steps; ++st) {
                        P[0] = root0 + (root - root0) * (float(st) / float(steps));
                        for (int n = 1; n < kHairNodes; ++n) {
                            const V3 cur = P[size_t(n)];
                            P[size_t(n)] = cur + (cur - Q[size_t(n)]) * 0.985f + V3{0, -9.8f * h * h, 0};
                            Q[size_t(n)] = cur;
                        }
                        for (int it = 0; it < 3; ++it)
                            for (int n = 1; n < kHairNodes; ++n) {
                                V3 dlt = P[size_t(n)] - P[size_t(n - 1)];
                                P[size_t(n)] = P[size_t(n - 1)] + dlt.norm() * seg;
                                V3 fromHead = P[size_t(n)] - b.j[Head];  // not through the head
                                if (fromHead.len() < headR) P[size_t(n)] = b.j[Head] + fromHead.norm() * headR;
                            }
                    }
                }
                d.hairInit = true;
            }
        }
        const std::vector<Body>& bodies = bodies_;

        // --- camera (two converged eyes in 3D)
        const float ms = ease(float((t - shotT_) / 2.5));
        Shot s = shot_;
        if (style_ != DanceStyle::Breakdance) {
            s.yaw = shotFrom_.yaw + (shot_.yaw - shotFrom_.yaw) * ms;
            s.pitch = shotFrom_.pitch + (shot_.pitch - shotFrom_.pitch) * ms;
            s.dist = shotFrom_.dist + (shot_.dist - shotFrom_.dist) * ms;
            s.target = shotFrom_.target * (1 - ms) + shot_.target * ms;
        }
        s.yaw += 0.12f * std::sin(ft * 0.13f) + (bullet_ > 0 ? bulletYaw_ : 0.f);
        const V3 tgt = s.target;
        V3 cam = tgt + V3{std::sin(s.yaw) * std::cos(s.pitch), std::sin(s.pitch), std::cos(s.yaw) * std::cos(s.pitch)} * s.dist;
        V3 fw = (tgt - cam).norm(), rt = fw.cross(V3{0, 1, 0}).norm(), up = rt.cross(fw);
        cam = cam + rt * (v.eye * 0.032f * s.dist);  // stereo: converge on the target
        fw = (tgt - cam).norm(); rt = fw.cross(V3{0, 1, 0}).norm(); up = rt.cross(fw);
        const float F = h_ * 0.5f / std::tan(s.fov * 0.5f);
        auto project = [&](const V3& p, float& sx, float& sy) {
            const V3 d = p - cam;
            const float z = d.dot(fw);
            if (z < 0.1f) return -1.f;
            sx = w_ * 0.5f + d.dot(rt) / z * F;
            sy = h_ * 0.5f - d.dot(up) / z * F;
            return z;
        };

        // --- floor, haze and spot lights (half resolution)
        const int W = small_.w, H = small_.h;
        const float Fs = F * 0.5f;
        std::vector<std::array<V3, 2>> spots;  // pos, dir
        std::vector<Rgb> spotCol;
        for (const auto& L : lights_) {
            const float sw = std::sin(ft * (0.5f + 0.6f * energy_) + L[2]) * 0.6f;
            spots.push_back({V3{L[0], 5.5f, L[1]}, V3{std::sin(sw) * 0.5f, -1.f, 0.35f + 0.25f * std::cos(sw)}.norm()});
            spotCol.push_back(mixc(pal(L[3] + ft * 0.03f), Rgb{255, 255, 255}, 0.2f + 0.5f * flash_) * (0.35f + 0.5f * a.level + 0.6f * flash_));
        }
        const Rgb tileA = pal(0.1f + ft * 0.02f), tileB = pal(0.55f + ft * 0.02f);
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                for (int x = 0; x < W; ++x) {
                    const V3 d = (fw * Fs + rt * (x - W * 0.5f) - up * (y - H * 0.5f)).norm();
                    Rgb col = Rgb{6, 5, 12} + pal(0.6f) * (0.05f * std::max(0.f, d.y + 0.2f));
                    float tmax = 40.f;
                    if (d.y < -1e-3f) {  // the floor
                        const float tt = -cam.y / d.y;
                        tmax = tt;
                        const float fx = cam.x + d.x * tt, fz = cam.z + d.z * tt;
                        const float r2 = fx * fx + (fz + 0.5f) * (fz + 0.5f);
                        if (r2 < 64.f) {
                            const int cx = int(std::floor(fx * 1.25f)), cz = int(std::floor(fz * 1.25f));
                            const float gx = fx * 1.25f - cx, gz = fz * 1.25f - cz;
                            const float edge = std::min(std::min(gx, 1 - gx), std::min(gz, 1 - gz));
                            const float hsh = hash2(cx + beat_ * 7, cz - beat_ * 3);
                            const float lit = (hsh < 0.3f ? 0.12f + 0.45f * tiles_ : 0.06f) * smoothstep(0.f, 0.06f, edge);
                            Rgb tc = ((cx + cz) & 1 ? tileA : tileB) * (lit * (0.7f + 0.6f * a.level));
                            for (size_t k = 0; k < spots.size(); ++k) {  // light pools of the spots
                                const float tq = -spots[k][0].y / spots[k][1].y;
                                const float qx = spots[k][0].x + spots[k][1].x * tq - fx, qz = spots[k][0].z + spots[k][1].z * tq - fz;
                                const float q2 = qx * qx + qz * qz;
                                if (q2 < 5.f) tc = tc + spotCol[k] * (0.55f * std::exp(-q2 * 1.4f) * (0.4f + 0.6f * smoothstep(0.f, 0.06f, edge)));
                            }
                            tc = tc * (1.f - smoothstep(30.f, 64.f, r2));
                            // shadows of the dancers (soft, under their pelvis)
                            float shade = 1.f;
                            for (const auto& b : bodies) {
                                if (waiting_) break;
                                const float dx = fx - b.j[Pelvis].x, dz = fz - b.j[Pelvis].z, d2 = dx * dx + dz * dz;
                                if (d2 < 0.6f) shade *= 1.f - 0.6f * std::exp(-d2 * 9.f);
                            }
                            col = col + tc * shade + Rgb{12, 10, 18} * (0.5f * shade);
                        }
                    }
                    // spot cones in the haze
                    for (size_t k = 0; k < spots.size(); ++k) {
                        float along, rad;
                        V3 at;
                        const float g = beam_glow(cam, d, tmax, spots[k][0], spots[k][1], 7.f, 0.08f, 0.22f, along, rad, at);
                        if (g > 0) col = col + spotCol[k] * (g * 0.32f);
                    }
                    out[x] = pack(col);
                }
            }
        });
        upscale2(small_, c);

        // --- dancers: rim-lit silhouettes. Not body by body but part by part, all dancers' limbs, heads, torsos
        // sorted far to near together: in a couple seen from the side, the arm around the partner's back is hidden
        // behind the partner (whole bodies in pelvis order let the nearer one show both arms). Each part draws its
        // rim, then the dark fill; the owner buffer keeps a rim off its own body, so every dancer stays one
        // silhouette with an outline only against the background and the other dancers.
        const Rgb rimCol = mixc(spotCol[0] * 1.6f + spotCol[2] * 0.8f, Rgb{255, 255, 255}, 0.25f + 0.5f * flash_);
        const float u_ = h_ / 1080.f;
        static const int bones[][2] = {{Pelvis, Chest}, {Chest, Neck}, {ShL, ElL}, {ElL, HaL}, {ShR, ElR}, {ElR, HaR},
                                       {HipL, KnL}, {KnL, FtL}, {HipR, KnR}, {KnR, FtR}, {ShL, ShR}, {HipL, HipR}};
        static const float radii[] = {0.15f, 0.06f, 0.055f, 0.045f, 0.055f, 0.045f, 0.085f, 0.065f, 0.085f, 0.065f, 0.07f, 0.1f};
        if (owner_.size() != size_t(c.w) * size_t(c.h)) owner_.assign(size_t(c.w) * size_t(c.h), 0);
        else std::fill(owner_.begin(), owner_.end(), uint8_t(0));
        uint8_t curId = 0;
        bool curRim = false;
        // opaque convex/simple polygon like Canvas::fill_poly; the rim skips pixels its own dancer already covers
        auto fill = [&](const float* xy, int n, const Rgb& col) {
            if (n < 3) return;
            float ymin = xy[1], ymax = xy[1];
            for (int i = 1; i < n; ++i) { ymin = std::min(ymin, xy[i * 2 + 1]); ymax = std::max(ymax, xy[i * 2 + 1]); }
            const int y0 = std::max(0, int(std::ceil(ymin - 0.5f))), y1 = std::min(c.h - 1, int(std::floor(ymax - 0.5f)));
            const Pixel pc = pack(col);
            float xs[64];
            for (int y = y0; y <= y1; ++y) {
                const float sy = float(y) + 0.5f;
                int k = 0;
                for (int i = 0; i < n && k < 64; ++i) {
                    const float ax = xy[i * 2], ay = xy[i * 2 + 1], bx = xy[((i + 1) % n) * 2], by = xy[((i + 1) % n) * 2 + 1];
                    if ((ay <= sy && by > sy) || (by <= sy && ay > sy)) xs[k++] = ax + (sy - ay) / (by - ay) * (bx - ax);
                }
                std::sort(xs, xs + k);
                Pixel* row = &c.px[size_t(y) * size_t(c.w)];
                uint8_t* own = &owner_[size_t(y) * size_t(c.w)];
                for (int j = 0; j + 1 < k; j += 2) {
                    const int xa = std::max(0, int(std::ceil(xs[j] - 0.5f))), xb = std::min(c.w - 1, int(std::floor(xs[j + 1] - 0.5f)));
                    for (int x = xa; x <= xb; ++x) {
                        if (curRim) {
                            if (own[x] != curId) row[x] = pc;
                        } else {
                            row[x] = pc;
                            own[x] = curId;
                        }
                    }
                }
            }
        };
        struct Proj {
            float px[kJoints], py[kJoints], pz[kJoints];
            float hx[2][kHairNodes], hy[2][kHairNodes];
            bool hairOk = false;
        };
        std::vector<Proj> pr(bodies.size());
        struct Part {
            float z;
            uint8_t i;   // dancer
            uint8_t k;   // 0–11 bone, 12 seat, 13 head + hair, 14 skirt / tutu, 15 prop
        };
        std::vector<Part> parts;
        for (size_t i = 0; i < bodies.size() && i < 250 && !waiting_; ++i) {
            const Body& b = bodies[i];
            const Dancer& d = dancers_[i];
            Proj& q = pr[i];
            bool ok = true;
            float zmin = 1e9f;
            for (int j = 0; j < kJoints; ++j) {
                q.pz[j] = project(b.j[size_t(j)], q.px[j], q.py[j]);
                ok &= q.pz[j] > 0;
                zmin = std::min(zmin, q.pz[j]);
            }
            if (!ok) continue;
            q.hairOk = d.hair && d.hairInit;
            for (int k = 0; k < 2 && q.hairOk; ++k)
                for (int n = 0; n < kHairNodes; ++n) q.hairOk &= project(d.hairP[size_t(k)][size_t(n)], q.hx[k][n], q.hy[k][n]) > 0;
            const auto id = uint8_t(i);
            for (int k = 0; k < 12; ++k) parts.push_back({0.5f * (q.pz[bones[k][0]] + q.pz[bones[k][1]]), id, uint8_t(k)});
            parts.push_back({q.pz[Seat], id, 12});
            parts.push_back({q.pz[Head], id, 13});
            if (d.look == 1 || d.role == 1) parts.push_back({q.pz[Pelvis] - 0.02f, id, 14});
            if (d.prop) parts.push_back({zmin - 0.01f, id, 15});  // instruments / mics: in front of their player
        }
        std::stable_sort(parts.begin(), parts.end(), [](const Part& a, const Part& b2) { return a.z > b2.z; });
        const Rgb body = Rgb{6, 5, 10};
        for (const Part& pt : parts) {
            const size_t i = pt.i;
            const Body& b = bodies[i];
            const Dancer& d = dancers_[i];
            const Proj& q = pr[i];
            const float* px = q.px;
            const float* py = q.py;
            const float* pz = q.pz;
            curId = uint8_t(i + 1);
            auto capsule = [&](float x0, float y0, float r0, float x1, float y1, float r1, const Rgb& col, float dy) {
                float pts[24];
                const float dx = x1 - x0, dy2 = y1 - y0, l = std::sqrt(dx * dx + dy2 * dy2) + 1e-4f, nx = -dy2 / l, ny = dx / l;
                const float ang = std::atan2(ny, nx);
                for (int k = 0; k < 6; ++k) {  // half circle around the end, half around the start
                    const float a1 = ang - kPi * k / 5.f;
                    pts[k * 2] = x1 + std::cos(a1) * r1; pts[k * 2 + 1] = y1 + std::sin(a1) * r1 + dy;
                    const float a0 = ang + kPi - kPi * k / 5.f;
                    pts[12 + k * 2] = x0 + std::cos(a0) * r0; pts[12 + k * 2 + 1] = y0 + std::sin(a0) * r0 + dy;
                }
                fill(pts, 12, col);
            };
            // a capsule between two world points (radii in metres)
            auto capsuleW = [&](const V3& a0, const V3& a1, float r0, float r1, float grow, float dy, const Rgb& col) {
                float x0, y0, x1, y1;
                const float z0 = project(a0, x0, y0), z1 = project(a1, x1, y1);
                if (z0 <= 0 || z1 <= 0) return;
                capsule(x0, y0, r0 * F / z0 + grow, x1, y1, r1 * F / z1 + grow, col, dy);
            };
            for (int pass = 0; pass < 2; ++pass) {  // rim (slightly bigger, lit colour) then the dark body, nudged down
                const float grow = pass == 0 ? 1.6f * u_ + 0.8f : 0.f, dy = pass == 0 ? 0.f : 1.4f * u_;
                const Rgb col = pass == 0 ? rimCol * 0.85f : body;
                curRim = pass == 0;
                if (pt.k < 12) {
                    const int j0 = bones[pt.k][0], j1 = bones[pt.k][1];
                    const float r0 = radii[pt.k] * F / pz[j0] * d.scale + grow, r1 = radii[pt.k] * F / pz[j1] * d.scale + grow;
                    capsule(px[j0], py[j0], r0, px[j1], py[j1], r1, col, dy);
                } else if (pt.k == 12) {  // seat (rounder for the women; men: smaller and closer to the pelvis)
                    const float sr = (d.role == 1 ? 0.125f : 0.08f) * F / pz[Seat] * d.scale + grow, sk = d.role == 1 ? 1.f : 0.5f;
                    capsule(px[Pelvis], py[Pelvis], sr * 0.9f, px[Pelvis] + (px[Seat] - px[Pelvis]) * sk, py[Pelvis] + (py[Seat] - py[Pelvis]) * sk, sr, col, dy);
                } else if (pt.k == 13) {  // head and hair
                    const float hr = 0.115f * F / pz[Head] * d.scale + grow;
                    capsule(px[Head], py[Head], hr, px[Head], py[Head] + 0.01f, hr, col, dy);
                    if (q.hairOk)
                        for (int k = 0; k < 2; ++k)
                            for (int n = 1; n < kHairNodes; ++n) {
                                const float tw = d.look == 2 ? 0.5f : 1.f;  // twin tails are thinner
                                const float r0 = hr * tw * (0.8f - 0.15f * float(n - 1)), r1 = hr * tw * (0.65f - 0.15f * float(n - 1));
                                capsule(q.hx[k][n - 1], q.hy[k][n - 1], r0, q.hx[k][n], q.hy[k][n], r1, col, dy);
                            }
                } else if (pt.k == 14 && d.look == 1) {  // tutu: a stiff disc of tulle around the hips (two layers), tilting with the pelvis
                    float pts[48], hull[52];
                    int m = 0;
                    bool vis = true;
                    const V3 axis = (b.j[Chest] - b.j[Pelvis]).norm(), c0 = b.j[Pelvis] - axis * (0.04f * d.scale);
                    for (int layer = 0; layer < 2; ++layer)
                        for (int k = 0; k < 12; ++k) {
                            const float a = kTau * float(k) / 12.f;
                            const float rr = (layer ? 0.3f : 0.4f) * d.scale * (1.f + 0.07f * std::sin(a * 5.f + ft * 3.f));
                            float sx = 0, sy = 0;
                            vis &= project(c0 - axis * (layer ? 0.09f : 0.f) * d.scale + (b.side * std::cos(a) + b.fwd * std::sin(a)) * rr, sx, sy) > 0;
                            pts[m * 2] = sx; pts[m * 2 + 1] = sy; ++m;
                        }
                    if (vis) {  // convex hull of both rings (monotone chain), grown for the rim pass
                        int idx[24];
                        for (int k = 0; k < 24; ++k) idx[k] = k;
                        std::sort(idx, idx + 24, [&](int p0, int p1) { return pts[p0 * 2] < pts[p1 * 2] || (pts[p0 * 2] == pts[p1 * 2] && pts[p0 * 2 + 1] < pts[p1 * 2 + 1]); });
                        int hs[50], hn = 0;
                        auto cross = [&](int o, int a2, int b2) {
                            return (pts[a2 * 2] - pts[o * 2]) * (pts[b2 * 2 + 1] - pts[o * 2 + 1]) - (pts[a2 * 2 + 1] - pts[o * 2 + 1]) * (pts[b2 * 2] - pts[o * 2]);
                        };
                        for (int k = 0; k < 24; ++k) { while (hn >= 2 && cross(hs[hn - 2], hs[hn - 1], idx[k]) <= 0) --hn; hs[hn++] = idx[k]; }
                        for (int k = 22, lo2 = hn + 1; k >= 0; --k) { while (hn >= lo2 && cross(hs[hn - 2], hs[hn - 1], idx[k]) <= 0) --hn; hs[hn++] = idx[k]; }
                        --hn;
                        float cx = 0, cy = 0;
                        for (int k = 0; k < hn; ++k) { cx += pts[hs[k] * 2]; cy += pts[hs[k] * 2 + 1]; }
                        cx /= float(std::max(1, hn)); cy /= float(std::max(1, hn));
                        for (int k = 0; k < hn; ++k) {
                            const float ox = pts[hs[k] * 2] - cx, oy = pts[hs[k] * 2 + 1] - cy, ol = std::sqrt(ox * ox + oy * oy) + 1e-4f;
                            hull[k * 2] = pts[hs[k] * 2] + ox / ol * grow; hull[k * 2 + 1] = pts[hs[k] * 2 + 1] + oy / ol * grow + dy;
                        }
                        if (hn >= 3) fill(hull, hn, col);
                    }
                } else if (pt.k == 14) {  // skirt: from the waist, flaring towards the knees, swinging with the hips
                    const float wr = 0.13f * F / pz[Pelvis] + grow, hr2 = 0.34f * F / pz[Pelvis] + grow;
                    const float kx = (px[KnL] + px[KnR]) * 0.5f, ky = (py[KnL] + py[KnR]) * 0.5f;
                    const float sx = px[Pelvis] + (kx - px[Pelvis]) * 0.85f, sy = py[Pelvis] + (ky - py[Pelvis]) * 0.85f;
                    const float q4[8] = {px[Pelvis] - wr, py[Pelvis] + dy, px[Pelvis] + wr, py[Pelvis] + dy, sx + hr2, sy + dy, sx - hr2, sy + dy};
                    fill(q4, 4, col);
                } else if (pt.k == 15) {
                    drawProp(d, b, props_[i], project, capsuleW, grow, dy, col);
                }
            }
        }
        // bullet time: speed streaks
        if (bullet_ > 0) {
            const float k = std::min(1.f, bullet_ * 2.f) * std::min(1.f, (3.2f - bullet_) * 4.f);
            for (int i = 0; i < 40; ++i) {
                const float yy = h_ * hash2(i, 7), len = w_ * (0.1f + 0.3f * hash2(i, 9)), xx = std::fmod(hash2(i, 3) * w_ + ft * w_ * 1.5f, float(w_ + len)) - len;
                c.line(xx, yy, xx + len, yy, 0.8f * u_, Rgb{120, 255, 160} * (0.15f * k));
            }
        }
    }
};

}  // namespace

std::unique_ptr<Effect> make_dancefloor() { return std::make_unique<DanceFloor>(); }

}  // namespace visualtv::viz::fx
