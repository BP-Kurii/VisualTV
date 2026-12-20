// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Additional visualizations: 3D stage, curvy tube, thunderstorm, spectrum bars, particle galaxy.
#include "viz/fxutil.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace visualtv::viz::fx {

namespace {

// ------------------------------------------------------------- Stage (3D) ---
// Rotating ring of 3D equalizer bars on a reflective floor, sweeping spotlights
// from both sides through animated fog; the lights flare up on every beat.
class Stage : public Effect {
    struct Face {
        float depth;
        float pts[8];
        Rgb col;
        float alpha;
    };
    static constexpr int N = 20;
    int w_ = 0, h_ = 0;
    float u_ = 1;
    NoiseTex fog_;
    float rot_ = 0, hgt_[N] = {};
    const float camY_ = 3.6f, camZ_ = 10.5f, pitch_ = 0.30f;
    static constexpr float kConv = 11.f;  // distance of the zero-parallax plane (ring centre)
    float ex_ = 0;                        // eye offset (world units) of the current view
    // moving heads on a truss behind the ring; they move to a new pose exactly on the beats
    static constexpr int kHeads = 6;
    struct Head { V3 pos, dir; float inten, len; Rgb col; };
    Head heads_[kHeads];
    BeatPlanner tempo_;
    BeatMotion move_;
    int beats_ = 0, look_ = 0;
    V3 aim(int pose, int i) const {  // where head i points in a pose
        switch (look_) {
        case 0: {  // all onto one spot of the ring
            float an = pose * 2.1f;
            return {std::cos(an) * 3.3f, 0, std::sin(an) * 3.3f};
        }
        case 1: {  // spread over the ring, turning
            float an = pose * 0.9f + i * kTau / kHeads;
            return {std::cos(an) * 3.6f, 0, std::sin(an) * 3.6f};
        }
        case 2:  // crossing: pairs swap sides
            return {((i + pose) % 2 ? 4.5f : -4.5f), 0, 2.f - (i % 3) * 2.f};
        default:  // into the audience (towards the camera) and back down
            return pose % 2 ? V3{(i - 2.5f) * 1.6f, 2.5f, camZ_} : V3{(i - 2.5f) * 1.2f, 0, 1.f};
        }
    }

    bool project(const V3& p, float& sx, float& sy, float& depth) const {
        float dy = p.y - camY_, dz = p.z - camZ_;
        float ca = std::cos(pitch_), sa = std::sin(pitch_);
        float zc = -dy * sa - dz * ca;
        float yc = dy * ca - dz * sa;
        if (zc < 0.2f) return false;
        float F = h_ * 1.2f;
        sx = w_ * 0.5f + (p.x - ex_) / zc * F + ex_ * F / kConv;
        sy = h_ * 0.56f - yc / zc * F;
        depth = zc;
        return true;
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        fog_ = NoiseTex::make(256, 5, 21);
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        rot_ += fdt * (0.25f + a.mid * 0.9f);
        ex_ = v.eye * v.sep * kConv / (2.f * h_ * 1.2f);  // disparity at infinity = v.sep
        const float bgShift = v.shift(0.8f);              // fog and light beams behind the stage

        // ---- moving heads: the new pose is reached exactly on the beat ---------
        if (v.primary && dt > 0) {
            tempo_.tempo(a, t);
            if (a.beat && ++beats_ % 16 == 0) look_ = (look_ + 1 + int(frand(0, 2.99f))) % 4;
            for (int i = 0; i < a.drops_n; ++i)
                if (a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - dt < a.drop_impact[i]) look_ = 3;
            move_.snap = look_ == 3 ? 0.6f : 0.2f;
            move_.update(a, t, tempo_.period, tempo_.bpm() > 125 ? 2 : 1);
        }
        const float pr = move_.progress(t);
        for (int i = 0; i < kHeads; ++i) {
            Head& hd = heads_[i];
            hd.pos = {-6.25f + 2.5f * i, 4.3f, -4.5f + 1.2f * std::fabs(i - 2.5f)};
            V3 t0 = aim(move_.pose - 1, i), t1 = aim(move_.pose, i);
            V3 tg = t0 + (t1 - t0) * pr;
            tg.x += 0.4f * std::sin(ft * 0.7f + i);
            hd.dir = (tg - hd.pos).norm();
            hd.len = hd.dir.y < -0.01f ? hd.pos.y / -hd.dir.y : 30.f;
            hd.inten = 0.25f + 0.35f * a.level + a.beat_env * (0.4f + 0.7f * a.beat_strength);
            hd.col = pal(i * 0.17f + ft * 0.03f);
        }
        // ---- per pixel: haze, light cones in the haze, light pools on the floor ----
        const float F = h_ * 1.2f;
        const float ca = std::cos(pitch_), sa = std::sin(pitch_);
        const V3 fwd{0, -sa, -ca}, up{0, ca, -sa}, eye{ex_, camY_, camZ_};
        const float conv = ex_ * F / kConv;
        const float fs = 256.f / (h_ * 0.8f);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                float vy = float(y) / h_;
                Pixel* out = &c.px[size_t(y) * w_];
                for (int x = 0; x < w_; ++x) {
                    V3 d = (V3{(x - w_ * 0.5f - conv) / F, 0, 0} + up * ((h_ * 0.56f - y) / F) + fwd).norm();
                    bool floor = d.y < -1e-4f;
                    float th = floor ? camY_ / -d.y : 40.f;
                    float bx = x - bgShift;
                    float fv = fog_.at(bx * fs + ft * 9.f, y * fs * 1.5f + ft * 4.f);
                    Rgb col = Rgb{5, 5, 12} + Rgb{16, 13, 30} * (fv * (1.1f - vy * 0.6f));
                    V3 P = eye + d * th;
                    for (const auto& hd : heads_) {
                        float along, rad;
                        V3 at;
                        float g = beam_glow(eye, d, th, hd.pos, hd.dir, hd.len, 0.1f, 0.13f, along, rad, at);
                        if (g > 0) {
                            float fz = fog_.at((at.x + at.z * 0.5f) * 7.f + ft * 3.f, (at.y + at.z * 0.3f) * 7.f - ft * 2.f);
                            col = col + hd.col * (g * hd.inten * (0.25f + 1.1f * fz * fz) * (0.25f / rad + 0.5f) * 0.5f);
                        }
                        if (floor) {  // pool of light where the cone meets the floor
                            V3 l = P - hd.pos;
                            float dl = l.len(), cs = l.dot(hd.dir) / dl;
                            if (cs > 0.985f) col = col + hd.col * (smoothstep(0.985f, 0.995f, cs) * hd.inten * 1.4f);
                        }
                    }
                    if (floor) col = col * 0.7f;
                    out[x] = pack(col);
                }
            }
        });
        for (const auto& hd : heads_) {  // lenses; they flare when they point at the camera
            float sx, sy, dd;
            if (!project(hd.pos, sx, sy, dd)) continue;
            float face = std::pow(std::max(0.f, hd.dir.dot((eye - hd.pos).norm())), 20.f);
            c.splat(sx, sy, (10.f + 60.f * face) * u_, hd.col * (0.5f * hd.inten + 1.2f * face * hd.inten));
        }

        // ---- floor rings + spokes ---------------------------------------------
        Rgb grid = pal(ft * 0.03f) * (0.10f + 0.45f * a.bass + 0.3f * a.beat_env);
        for (int r = 1; r <= 6; ++r) {
            float prevx = 0, prevy = 0, d;
            bool havePrev = false;
            for (int i = 0; i <= 72; ++i) {
                float ang = kTau * i / 72 + rot_ * 0.3f;
                float sx, sy;
                if (project({std::cos(ang) * r * 1.1f, 0, std::sin(ang) * r * 1.1f}, sx, sy, d)) {
                    if (havePrev) c.line(prevx, prevy, sx, sy, 1.1f * u_, grid * (1.f - r * 0.12f));
                    prevx = sx; prevy = sy; havePrev = true;
                } else havePrev = false;
            }
        }

        // ---- bars --------------------------------------------------------------
        for (int i = 0; i < N; ++i) {
            float target = 0.15f + 3.6f * std::pow(band_lin(a, (i + 0.5f) / N), 1.2f);
            hgt_[i] += (target - hgt_[i]) * std::min(1.f, fdt * (target > hgt_[i] ? 18.f : 6.f));
        }
        const V3 light{-0.45f, 0.8f, 0.4f};
        const float R = 3.3f, s = 0.33f;
        std::vector<Face> real, mirror;
        for (int i = 0; i < N; ++i) {
            float ang = rot_ + kTau * i / N;
            V3 rv{std::cos(ang), 0, std::sin(ang)}, tv{-std::sin(ang), 0, std::cos(ang)};
            V3 cen{rv.x * R, 0, rv.z * R};
            float H = hgt_[i];
            V3 cor[8];
            for (int k = 0; k < 8; ++k) {
                float sr = (k & 1) ? s : -s, st = (k & 2) ? s : -s, y = (k & 4) ? H : 0;
                cor[k] = {cen.x + rv.x * sr + tv.x * st, y, cen.z + rv.z * sr + tv.z * st};
            }
            // faces: indices into cor, outward normal
            struct F { int i[4]; V3 n; };
            const F faces[5] = {
                {{4, 5, 7, 6}, {0, 1, 0}},
                {{1, 3, 7, 5}, rv},
                {{0, 4, 6, 2}, {-rv.x, 0, -rv.z}},
                {{2, 6, 7, 3}, tv},
                {{0, 1, 5, 4}, {-tv.x, 0, -tv.z}},
            };
            Rgb base = pal(float(i) / N + ft * 0.03f);
            for (int mirrorPass = 0; mirrorPass < 2; ++mirrorPass) {
                for (const auto& f : faces) {
                    V3 n = f.n;
                    if (mirrorPass) n.y = -n.y;
                    V3 fc{0, 0, 0};
                    for (int k : f.i) { fc.x += cor[k].x / 4; fc.y += (mirrorPass ? -cor[k].y : cor[k].y) / 4; fc.z += cor[k].z / 4; }
                    V3 toCam{-fc.x, camY_ - fc.y, camZ_ - fc.z};
                    if (n.x * toCam.x + n.y * toCam.y + n.z * toCam.z <= 0) continue;
                    Face out{};
                    bool ok = true;
                    float depth = 0;
                    for (int k = 0; k < 4; ++k) {
                        V3 p = cor[f.i[k]];
                        if (mirrorPass) p.y = -p.y;
                        float d = 0;
                        ok &= project(p, out.pts[k * 2], out.pts[k * 2 + 1], d);
                        depth += d / 4;
                    }
                    if (!ok) continue;
                    float lit = 0.35f + 0.65f * std::max(0.f, n.x * light.x + n.y * light.y + n.z * light.z);
                    bool top = f.n.y > 0.5f;
                    out.col = base * (top ? 1.15f + a.beat_env * 0.7f : lit * (0.85f + 0.3f * a.beat_env));
                    out.depth = depth;
                    out.alpha = mirrorPass ? 0.22f : 1.f;
                    (mirrorPass ? mirror : real).push_back(out);
                }
            }
        }
        auto byDepth = [](const Face& x, const Face& y) { return x.depth > y.depth; };
        std::sort(mirror.begin(), mirror.end(), byDepth);
        std::sort(real.begin(), real.end(), byDepth);
        for (auto& f : mirror) c.fill_poly(f.pts, 4, f.col, f.alpha);
        for (auto& f : real) c.fill_poly(f.pts, 4, f.col, f.alpha);
        // glow on the bar tops
        for (int i = 0; i < N; ++i) {
            float ang = rot_ + kTau * i / N, sx, sy, d;
            if (project({std::cos(ang) * R, hgt_[i] + 0.05f, std::sin(ang) * R}, sx, sy, d))
                c.splat(sx, sy, 26 * u_ * 10.f / d, pal(float(i) / N + ft * 0.03f) * (0.25f + 0.5f * hgt_[i] / 3.6f));
        }
    }
};

// ------------------------------------------------------------------ Tube ---
// Classic media-player tube ride: ray-cast into a bending pipe; walls, colours and
// wall waves follow the beat.
class Tube : public Effect {
    int w_ = 0, h_ = 0;
    Canvas small_;  // ray casting runs at half resolution, then gets upscaled
    float travel_ = 0, hue_ = 0, pass_ = 0;
    // light rings that rush towards the camera and pass it exactly on a beat (a held bass: a band of light)
    struct Ring { double T, key; float s, tone, len; };
    BeatPlanner planner_;
    std::vector<Ring> rings_;
    static constexpr float kRingSpeed = 18.f;  // tube units per second
    static constexpr int kLut = 1024;
    static constexpr float kMaxZ = 48.f;
    float offx_[kLut + 1], offy_[kLut + 1];

    static void path(float s, float& x, float& y) {
        x = 0.9f * std::sin(s * 0.18f) + 0.35f * std::sin(s * 0.47f + 1.f);
        y = 0.7f * std::cos(s * 0.15f) + 0.30f * std::sin(s * 0.37f);
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h;
        small_.resize((w + 1) / 2, (h + 1) / 2);
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt);
        const int W = small_.w, H = small_.h;
        if (v.primary && dt > 0) {
            planner_.plan(a, t, 1.4, [&](double T, float s, float len, float tone, double key) { rings_.push_back({T, key, s, tone, len}); });
            for (auto& r : rings_) {
                int i = BeatPlanner::find(a, r.key);
                if (i >= 0) r.len = std::max(r.len, a.upcoming_len[i]);
                if (r.T <= t && r.T > t - dt) pass_ = std::max(pass_, 0.3f + 0.5f * r.s);
            }
            rings_.erase(std::remove_if(rings_.begin(), rings_.end(), [&](const Ring& r) { return t > r.T + r.len + 0.1; }), rings_.end());
            pass_ *= std::pow(0.03f, fdt);
        }
        const float tempo = std::clamp(planner_.bpm() / 120.f, 0.7f, 1.5f);
        float speed = (2.2f + a.bass * 7.f + a.beat_env * 5.f) * tempo;
        travel_ += speed * fdt;
        hue_ += fdt * (0.04f + a.treble * 0.2f) + (v.primary && a.beat ? 0.06f * a.beat_strength : 0.f);
        // ring positions (distance ahead) and colours for this frame
        struct RZ { float z0, z1, k; Rgb col; };
        std::vector<RZ> rz;
        for (const auto& r : rings_) {
            float z0 = 0.35f + kRingSpeed * float(r.T - t), z1 = z0 + kRingSpeed * std::min(r.len, 0.8f);
            if (z1 < 0 || z0 > kMaxZ) continue;
            rz.push_back({z0, z1, 0.5f + 0.7f * r.s, pal(hue_ + 0.5f + r.tone * 0.4f)});
        }

        // path offsets relative to the camera, which looks along the path tangent
        float px0, py0, px1, py1;
        path(travel_, px0, py0);
        path(travel_ + 0.05f, px1, py1);
        float tx = (px1 - px0) / 0.05f, ty = (py1 - py0) / 0.05f;
        for (int i = 0; i <= kLut; ++i) {
            float z = kMaxZ * i / kLut, x, y;
            path(travel_ + z, x, y);
            offx_[i] = x - px0 - tx * z;
            offy_[i] = y - py0 - ty * z;
        }
        auto off = [&](float z, float& ox, float& oy) {
            float f = std::fmin(std::fmax(z, 0.f), kMaxZ) / kMaxZ * kLut;
            int i = std::min(int(f), kLut - 1);
            float k = f - i;
            ox = offx_[i] * (1 - k) + offx_[i + 1] * k;
            oy = offy_[i] * (1 - k) + offy_[i + 1] * k;
        };
        const float amp = 0.08f + 0.22f * a.bass;
        const float F = H * 0.75f, cx = W * 0.5f, cy = H * 0.5f;
        // stereo: eye offset so that the disparity at infinity is v.sep (full-res pixels = 2 small pixels)
        const float kConv = 3.f;
        const float ex = v.eye * (v.sep * 0.5f) * kConv / (2.f * F), conv = ex * F / kConv;
        float spec[64];
        for (int i = 0; i < 64; ++i) spec[i] = 0.55f + 1.1f * band_at(a, i / 64.f);
        const float flash = 0.8f * (1.f + 0.35f * a.beat_env + pass_);
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                float dy = (y + 0.5f - cy) / F;
                for (int x = 0; x < W; ++x) {
                    float dx = (x + 0.5f - cx - conv) / F;
                    // march along the ray until it leaves the (bending) tube, then refine
                    auto outside = [&](float z) {
                        float ox, oy;
                        off(z, ox, oy);
                        float px = ex + dx * z - ox, py = dy * z - oy;
                        float R = 1.f + amp * 0.5f * std::sin(z * 0.9f + travel_ * 1.3f);
                        return px * px + py * py > R * R;
                    };
                    float lo = 0.f, hi = -1.f, z = 0.05f;
                    while (z < kMaxZ) {
                        if (outside(z)) { hi = z; break; }
                        lo = z;
                        z = z * 1.15f + 0.04f;
                    }
                    float tz = kMaxZ;
                    if (hi > 0) {
                        for (int it = 0; it < 6; ++it) {
                            float mid = 0.5f * (lo + hi);
                            (outside(mid) ? hi : lo) = mid;
                        }
                        tz = 0.5f * (lo + hi);
                    }
                    float ox, oy;
                    off(tz, ox, oy);
                    float ang = std::atan2(dy * tz - oy, ex + dx * tz - ox);
                    float u = ang / kTau + 0.5f, v = tz + travel_;
                    float stripes = 0.5f + 0.5f * std::sin(u * kTau * 6.f + v * 0.7f + std::sin(v * 0.25f) * 2.f +
                                                            amp * 4.f * std::sin(u * kTau * 5.f + travel_ * 0.8f));
                    float rings = 0.5f + 0.5f * std::cos(v * 1.4f);
                    rings *= rings; rings *= rings; rings *= rings;  // ^8
                    float pulse = 0;
                    Rgb ringCol{};
                    for (const auto& r : rz) {  // a thin ring, or a band of light for a held bass
                        bool inside = tz >= r.z0 && tz <= r.z1;
                        float d = tz < r.z0 ? r.z0 - tz : tz > r.z1 ? tz - r.z1 : 0.f;
                        float k = std::exp(-d * d * 3.f) * r.k * (inside && tz > r.z0 + 0.4f ? 0.35f : 1.f);
                        if (k > pulse) { pulse = k; ringCol = r.col * k; }
                    }
                    float fog = std::exp(-tz * 0.09f);
                    float tile = std::sin(u * kTau * 16.f) * std::sin(v * 2.4f);
                    float tiles = 0.55f + 0.45f * smoothstep(-0.15f, 0.15f, tile);
                    float br = (0.16f + 0.45f * stripes + 0.8f * rings) * tiles * spec[int(u * 63.99f)] * fog * flash;
                    Rgb col = pal(u + v * 0.035f + hue_) * br + ringCol * (fog * 0.55f) + Rgb{255, 255, 255} * (0.12f * pulse * pulse * fog);
                    out[x] = pack(col);
                }
            }
        });
        small_.splat(cx, cy, H * 0.08f, pal(hue_ + 0.5f) * (0.2f + 0.6f * a.bass));
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &c.px[size_t(y) * w_];
                float sy = (y + 0.5f) * 0.5f - 0.5f;
                for (int x = 0; x < w_; ++x) out[x] = small_.sample((x + 0.5f) * 0.5f - 0.5f, sy);
            }
        });
    }
};

// ----------------------------------------------------------------- Storm ---
class Storm : public Effect {
    struct Bolt {
        std::vector<float> main;
        std::vector<std::vector<float>> branches;
        float life, max, strength;
        float z = 0.35f;       // stereo depth
        float restrike = 0;    // a held bass: the channel flashes again and again
    };
    // a lightning prepared for a coming beat: the cloud glows up, a leader creeps down, the stroke hits on the beat
    struct Planned { double T, key; float s, tone; Bolt bolt; };
    BeatPlanner planner_;
    std::vector<Planned> planned_;
    struct Glow { float x, y, r, life, max, I; };
    struct Drop { float x, y, speed, z; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    NoiseTex clouds_;
    std::vector<float> hills_;
    std::vector<Bolt> bolts_;
    std::vector<Glow> glows_;
    std::vector<Drop> rain_;
    float cloudT_ = 0, flash_ = 0;

    void zigzag(std::vector<float>& pts, float x0, float y0, float x1, float y1, float jitter, int depth) {
        if (depth == 0) {
            pts.push_back(x1);
            pts.push_back(y1);
            return;
        }
        float mx = (x0 + x1) * 0.5f + frand(-jitter, jitter), my = (y0 + y1) * 0.5f + frand(-jitter, jitter) * 0.3f;
        zigzag(pts, x0, y0, mx, my, jitter * 0.55f, depth - 1);
        zigzag(pts, mx, my, x1, y1, jitter * 0.55f, depth - 1);
    }
    float ground(float x) const { return hills_[size_t(std::clamp(int(x), 0, w_ - 1))]; }

    Bolt makeBolt(float strength, float tone) {
        Bolt b;
        float x0 = frand(0.12f, 0.88f) * w_, y0 = frand(0.06f, 0.18f) * h_;
        float x1 = x0 + frand(-0.22f, 0.22f) * w_;
        // deep, strong beats strike the ground; bright or weak ones flash from cloud to cloud
        bool cloud = strength <= 0.3f || (tone > 0.65f && frand() < 0.6f);
        if (cloud) x1 = x0 + frand(0.25f, 0.45f) * w_ * (frand() < 0.5f ? -1.f : 1.f);
        float y1 = cloud ? y0 + frand(0.05f, 0.2f) * h_ : ground(x1);
        b.main = {x0, y0};
        zigzag(b.main, x0, y0, x1, y1, h_ * 0.12f, 7);
        int nb = 2 + int(strength * 4);
        for (int i = 0; i < nb; ++i) {
            size_t k = size_t(frand(0.15f, 0.7f) * (b.main.size() / 2)) * 2;
            float bx = b.main[k], by = b.main[k + 1];
            float len = frand(0.1f, 0.25f) * h_;
            float ang = frand(0.3f, 1.2f) * (frand() < 0.5f ? 1 : -1) + 1.5708f;
            std::vector<float> br = {bx, by};
            zigzag(br, bx, by, bx + std::cos(ang) * len, by + std::sin(ang) * len, len * 0.25f, 5);
            b.branches.push_back(std::move(br));
        }
        b.life = b.max = 0.45f + 0.2f * strength;
        b.strength = strength;
        b.z = frand(-0.1f, 0.8f);
        return b;
    }
    void strike(Bolt b, float held) {
        if (held > 0.4f) { b.life = b.max = b.max + std::min(held, 2.f); b.restrike = 1; }
        float x0 = b.main[0], y0 = b.main[1], strength = b.strength;
        bolts_.push_back(std::move(b));
        flash_ = std::max(flash_, 0.45f + 0.55f * strength);
        glows_.push_back({x0, y0 + h_ * 0.05f, h_ * (0.45f + 0.3f * strength), 0.6f + held, 0.6f + held, 0.8f + strength});
    }
    void drawPolyline(Canvas& c, const std::vector<float>& pts, float radius, const Rgb& col, float dx = 0) {
        for (size_t i = 2; i + 1 < pts.size(); i += 2) c.line(pts[i - 2] + dx, pts[i - 1], pts[i] + dx, pts[i + 1], radius, col);
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        clouds_ = NoiseTex::make(256, 6, 33);
        NoiseTex hn = NoiseTex::make(256, 4, 44);
        hills_.resize(size_t(w));
        for (int x = 0; x < w; ++x) hills_[size_t(x)] = h * (0.82f + 0.10f * hn.at(x * 256.f / w * 0.7f, 10.f));
        rain_.clear();
        bolts_.clear();
        glows_.clear();
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        cloudT_ += fdt * (5.f + a.bass * 30.f);
        flash_ *= std::pow(0.004f, fdt);
        if (v.primary && dt > 0) {
            planner_.plan(a, t, 0.8, [&](double T, float s, float, float tone, double key) {
                planned_.push_back({T, key, s, tone, makeBolt(s, tone)});
            });
            bool drop = false;
            for (int i = 0; i < a.drops_n; ++i) drop |= a.drop_impact[i] >= 0 && t >= a.drop_impact[i] && t - dt < a.drop_impact[i];
            if (drop) for (int k = 0; k < 4; ++k) strike(makeBolt(1.f, 0.f), 0);  // the drop: several strokes at once
            for (auto& p : planned_) {
                if (t < p.T) continue;
                float held = 0;
                int i = BeatPlanner::find(a, p.key);
                if (i >= 0) held = a.upcoming_len[i];
                strike(std::move(p.bolt), held);
                p.T = -1;
            }
            planned_.erase(std::remove_if(planned_.begin(), planned_.end(), [](const Planned& p) { return p.T < 0; }), planned_.end());
        }
        // distant sheet lightning between the beats
        if (v.primary && frand() < fdt * (0.5f + a.mid * 3.f))
            glows_.push_back({frand(0, float(w_)), frand(0.05f, 0.35f) * h_, h_ * frand(0.2f, 0.35f), 0.25f, 0.25f, 0.35f + a.mid * 0.4f});
        for (auto& g : glows_) g.life -= fdt;
        glows_.erase(std::remove_if(glows_.begin(), glows_.end(), [](const Glow& g) { return g.life <= 0; }), glows_.end());

        // flickering light sources for the clouds
        struct L { float x, y, inv, I; };
        std::vector<L> lights;
        for (auto& g : glows_) {
            float k = g.life / g.max;
            float flick = (std::fmod(g.life * 23.f, 1.f) < 0.6f ? 1.f : 0.35f);
            lights.push_back({g.x, g.y, 1.f / (g.r * g.r), g.I * k * flick});
        }
        for (const auto& p : planned_) {  // the cloud lights up from within before the stroke
            float tau = float(p.T - t);
            if (tau > 0.7f || p.bolt.main.size() < 2) continue;
            float k = (0.7f - tau) / 0.7f;
            float flick = 0.6f + 0.4f * std::sin(ft * 40.f + p.bolt.main[0]);
            float r = h_ * 0.3f;
            lights.push_back({p.bolt.main[0], p.bolt.main[1] + h_ * 0.04f, 1.f / (r * r), k * k * 0.3f * (0.4f + p.s) * flick});
        }
        Rgb tint = pal(ft * 0.01f) * 0.25f + Rgb{150, 165, 220} * 0.75f;
        const float cs = 256.f / (h_ * 1.1f);
        const float cloudShift = v.shift(0.8f);
        const int hillShift = int(std::lround(v.shift(-0.2f)));
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                float vy = float(y) / h_;
                Pixel* out = &c.px[size_t(y) * w_];
                for (int xi = 0; xi < w_; ++xi) {
                    float hill = hills_[size_t(std::clamp(xi - hillShift, 0, w_ - 1))];
                    if (y > hill) {  // ground
                        float edge = std::max(0.f, 1.f - (y - hill) / (8.f * u_));
                        Rgb g = Rgb{5, 6, 9} + tint * (0.10f * flash_ + 0.25f * flash_ * edge);
                        out[xi] = pack(g);
                        continue;
                    }
                    float x = xi - cloudShift;
                    float n1 = clouds_.at(x * cs + cloudT_, y * cs * 1.9f);
                    float n2 = clouds_.at(x * cs * 2.2f - cloudT_ * 1.7f, y * cs * 3.f + 70.f);
                    float dens = smoothstep(0.22f, 0.72f, n1 * 0.65f + n2 * 0.35f) * std::max(0.f, 1.15f - vy * 1.1f);
                    Rgb sky = Rgb{7, 9, 18} * (1 - vy) + Rgb{16, 18, 32} * vy;
                    Rgb cloud = Rgb{30, 33, 48} + Rgb{24, 26, 36} * n2;
                    cloud = cloud * (1.f + a.bass * 0.35f);
                    float light = flash_ * 0.3f;
                    for (const auto& l : lights) {
                        float dx = x - l.x, dy = y - l.y;
                        light += l.I * std::exp(-(dx * dx + dy * dy) * l.inv);
                    }
                    Rgb col = sky * (1 - dens) + cloud * dens + tint * (light * (0.25f + dens * 1.3f));
                    out[xi] = pack(col);
                }
            }
        });

        // bolts
        for (auto& b : bolts_) {
            b.life -= fdt;
            float k = std::max(0.f, b.life / b.max);
            bool on = b.life > b.max - 0.08f || std::fmod(b.life * 17.f, 1.f) < 0.65f;
            if (b.restrike > 0) {  // held bass: flashes again every ~0.12 s, rolling through the clouds
                k = std::max(k, 0.5f);
                on = std::fmod(b.life * 8.f, 1.f) < 0.45f;
                if (on && v.primary) flash_ = std::max(flash_, 0.15f * b.strength);
            }
            if (!on) continue;
            float s = 0.6f + 0.6f * b.strength, bx = v.shift(b.z);
            drawPolyline(c, b.main, 14 * u_ * s, Rgb{110, 130, 255} * (0.22f * k), bx);
            drawPolyline(c, b.main, 2.4f * u_ * s, Rgb{235, 240, 255} * (1.3f * k + 0.3f), bx);
            for (auto& br : b.branches) {
                drawPolyline(c, br, 8 * u_ * s, Rgb{110, 130, 255} * (0.15f * k), bx);
                drawPolyline(c, br, 1.4f * u_ * s, Rgb{220, 230, 255} * (0.9f * k), bx);
            }
            if (b.strength > 0.35f) c.splat(b.main[b.main.size() - 2] + bx, b.main.back(), 40 * u_ * s, Rgb{180, 190, 255} * (0.5f * k));
        }
        bolts_.erase(std::remove_if(bolts_.begin(), bolts_.end(), [](const Bolt& b) { return b.life <= 0; }), bolts_.end());
        // leaders: a faint channel creeps down during the last moment before the beat
        for (const auto& p : planned_) {
            float tau = float(p.T - t);
            if (tau > 0.22f || tau < 0) continue;
            const auto& m = p.bolt.main;
            size_t n = size_t(float(m.size() / 2) * (1.f - tau / 0.22f)) * 2;
            std::vector<float> part(m.begin(), m.begin() + long(std::min(n + 2, m.size())));
            drawPolyline(c, part, 1.2f * u_, Rgb{170, 185, 255} * 0.55f, v.shift(p.bolt.z));
        }

        // rain: density follows loudness, wind follows the bass
        size_t want = size_t(400 + a.level * 1600);
        while (v.primary && rain_.size() < want)
            rain_.push_back({frand(-0.2f, 1.f) * w_, frand(-0.2f, 1.f) * h_, frand(1.6f, 2.4f) * h_, frand(-0.8f, 0.5f)});
        if (v.primary && rain_.size() > want + 200) rain_.resize(want);
        float wind = 0.12f + 0.25f * a.bass;
        Rgb rc = Rgb{140, 150, 190} * (0.22f + 0.7f * flash_);
        for (auto& d : rain_) {
            d.x += d.speed * wind * fdt;
            d.y += d.speed * fdt;
            if (v.primary && (d.y > h_ || d.x > w_)) d = {frand(-0.2f, 1.f) * w_, -frand(0, 0.1f) * h_, frand(1.6f, 2.4f) * h_, frand(-0.8f, 0.5f)};
            float len = 22 * u_, dx = d.x + v.shift(d.z);
            c.line(dx, d.y, dx - wind * len, d.y - len, 0.8f * u_, rc);
        }
    }
};

// ------------------------------------------------------------------ Bars ---
class Bars : public Effect {
    static constexpr int N = 48;
    struct Spark { float x, y, vx, vy, life; Rgb col; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    float val_[N] = {}, peak_[N] = {}, peakV_[N] = {};
    std::vector<Spark> sparks_;
    NoiseTex haze_;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        haze_ = NoiseTex::make(256, 4, 55);
        sparks_.clear();
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        const float floorY = h_ * 0.70f, cx = w_ * 0.5f;
        // background: gradient, soft light rays from above, drifting haze, beat glow
        Rgb tint = pal(ft * 0.02f);
        const float hs = 256.f / h_;
        const float bgShift = v.shift(0.8f);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                float vy = float(y) / h_;
                Pixel* out = &c.px[size_t(y) * w_];
                for (int xi = 0; xi < w_; ++xi) {
                    float x = xi - bgShift;
                    float ray = std::atan2(x - cx, y + h_ * 0.35f);
                    float r1 = 0.5f + 0.5f * std::sin(ray * 16.f + ft * 0.35f);
                    float r2 = r1 * r1, r8 = r2 * r2 * r2 * r2;
                    float rays = r8 * r2 * (0.04f + 0.14f * a.bass) * (1 - vy);
                    float hz = haze_.at(x * hs + ft * 5.f, y * hs * 1.4f) * 0.08f;
                    Rgb col = Rgb{4, 4, 10} + tint * (0.05f + 0.10f * vy + hz + rays);
                    if (y > floorY) col = col * 0.55f;
                    out[xi] = pack(col);
                }
            }
        });
        c.splat(cx + v.shift(0.5f), floorY - h_ * 0.2f, h_ * 0.55f, tint * (0.08f + 0.25f * a.beat_env));

        const float area = w_ * 0.86f, x0 = (w_ - area) * 0.5f, slot = area / N, bw = slot * 0.72f;
        const float seg = std::max(3.f, 11 * u_), gap = std::max(1.f, 3 * u_), maxH = h_ * 0.56f;
        for (int i = 0; i < N; ++i) {
            float target = std::pow(band_lin(a, float(i) / (N - 1)), 1.1f);
            float prev = val_[i];
            val_[i] = target > val_[i] ? val_[i] + (target - val_[i]) * std::min(1.f, fdt * 20.f) : std::max(target, val_[i] - fdt * 1.4f);
            if (val_[i] >= peak_[i]) { peak_[i] = val_[i]; peakV_[i] = 0; }
            else { peakV_[i] += fdt * 1.3f; peak_[i] = std::max(0.f, peak_[i] - peakV_[i] * fdt); }

            float bx = x0 + i * slot + (slot - bw) * 0.5f + v.shift(-0.25f - 0.6f * val_[i]);
            float height = val_[i] * maxH;
            int nseg = int(height / (seg + gap));
            for (int k = 0; k < nseg; ++k) {
                float yb = floorY - k * (seg + gap);
                float frac = (k * (seg + gap)) / maxH;
                Rgb col = pal(frac * 0.55f + ft * 0.02f) * (0.7f + 0.5f * frac + 0.4f * a.beat_env);
                c.fill_rect(int(bx), int(yb - seg), int(bx + bw), int(yb), col);
                // reflection on the floor, fading out
                float ry = floorY + gap + k * (seg + gap);
                float alpha = 0.28f * (1.f - float(k) / std::max(1, nseg)) * (1.f - frac);
                if (ry < h_) c.fill_rect(int(bx), int(ry), int(bx + bw), int(ry + seg), col, alpha);
            }
            float topY = floorY - nseg * (seg + gap);
            if (nseg > 0) c.splat(bx + bw * 0.5f, topY, bw * 0.9f, pal(val_[i] * 0.55f + ft * 0.02f) * (0.25f * val_[i]));
            // falling peak cap
            float py = floorY - peak_[i] * maxH - seg * 0.6f;
            c.fill_rect(int(bx), int(py), int(bx + bw), int(py + std::max(2.f, 4 * u_)), Rgb{255, 255, 255} * 0.9f);
            // sparks shoot out of strongly rising bars
            if (v.primary && (target - prev > 0.18f || (a.beat && val_[i] > 0.6f && frand() < 0.4f)))
                for (int k = 0; k < 3; ++k)
                    sparks_.push_back({bx + bw * frand(), topY, frand(-60, 60) * u_, -frand(250, 600) * u_, frand(0.5f, 1.0f),
                                       pal(val_[i] * 0.55f + ft * 0.02f)});
        }
        for (auto& s : sparks_) {
            s.life -= fdt;
            s.vy += 700 * u_ * fdt;
            s.x += s.vx * fdt;
            s.y += s.vy * fdt;
            if (s.life > 0) c.splat(s.x + v.shift(-0.6f), s.y, 2.5f * u_, s.col * (1.6f * s.life));
        }
        sparks_.erase(std::remove_if(sparks_.begin(), sparks_.end(), [&](const Spark& s) { return s.life <= 0 || s.y > floorY; }),
                      sparks_.end());
        // glossy floor line
        float fl = v.shift(-0.25f);
        c.line(x0 - 20 * u_ + fl, floorY + gap * 0.5f, x0 + area + 20 * u_ + fl, floorY + gap * 0.5f, 1.5f * u_, tint * (0.5f + a.bass));
    }
};

// ---------------------------------------------------------------- Galaxy ---
class Galaxy : public Effect {
    struct S { float r, a0, y, size, hue, bright; };
    struct BgStar { float x, y, b; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    std::vector<S> stars_;
    std::vector<BgStar> bg_;
    NoiseTex neb_;
    float spin_ = 0, prec_ = 0, shock_ = -1, shockStr_ = 0;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        neb_ = NoiseTex::make(256, 5, 66);
        stars_.clear();
        const int arms = 3;
        for (int i = 0; i < 13000; ++i) {
            S s{};
            float r = std::pow(frand(), 1.5f);
            int arm = int(frand(0, float(arms))) % arms;
            float spread = (frand() + frand() + frand() - 1.5f) * 0.45f * (1.1f - r * 0.6f);
            s.r = r;
            s.a0 = arm * kTau / arms + std::log(r + 0.04f) * 2.4f + spread;
            s.y = (frand() + frand() - 1.f) * 0.05f * (1.f - r * 0.7f);
            s.size = (frand() < 0.06f ? frand(1.6f, 2.8f) : frand(0.7f, 1.4f)) * u_;
            s.hue = r * 0.6f + frand(-0.06f, 0.06f);
            s.bright = frand(0.35f, 1.f);
            stars_.push_back(s);
        }
        bg_.clear();
        for (int i = 0; i < 400; ++i) bg_.push_back({frand(0, float(w)), frand(0, float(h)), frand(0.2f, 0.8f)});
    }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        spin_ += fdt * (0.10f + a.mid * 0.45f);
        prec_ += fdt * 0.035f;
        if (v.primary && a.beat) { shock_ = 0; shockStr_ = a.beat_strength; }
        if (shock_ >= 0) { shock_ += fdt * 1.3f; if (shock_ > 1.4f) shock_ = -1; }

        // nebula background
        const float ns = 256.f / (h_ * 1.2f);
        const float bgShift = v.shift(1.f);
        Rgb n1 = pal(ft * 0.01f + 0.3f), n2 = pal(ft * 0.01f + 0.7f);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &c.px[size_t(y) * w_];
                for (int xi = 0; xi < w_; ++xi) {
                    float x = xi - bgShift;
                    float nv = neb_.at(x * ns + ft * 1.5f, y * ns);
                    float v2 = neb_.at(x * ns * 1.7f + 90.f, y * ns * 1.7f - ft * 1.2f);
                    float k = smoothstep(0.45f, 1.f, nv) * 0.10f, k2 = smoothstep(0.5f, 1.f, v2) * 0.07f;
                    Rgb col = Rgb{2, 2, 7} + n1 * k * (1.f + a.bass * 0.6f) + n2 * k2;
                    out[xi] = pack(col);
                }
            }
        });
        for (auto& b : bg_) c.add(int(b.x + bgShift), int(b.y), Rgb{200, 210, 255} * b.b);

        const float R = h_ * 0.78f * (1.f + a.bass * 0.10f + a.beat_env * 0.05f);
        const float tilt = 0.85f + 0.25f * std::sin(ft * 0.07f);
        const float ct = std::cos(tilt), st = std::sin(tilt), cp = std::cos(prec_), sp = std::sin(prec_);
        const float cx = w_ * 0.5f, cy = h_ * 0.5f, D = 2.6f;
        c.splat(cx, cy, R * 0.30f * (1.f + a.beat_env * 0.3f), Rgb{255, 220, 180} * (0.10f + 0.18f * a.bass));
        for (const auto& s : stars_) {
            float ang = s.a0 + spin_ * (1.2f / (0.25f + s.r));
            float X = std::cos(ang) * s.r, Z = std::sin(ang) * s.r, Y = s.y;
            float y2 = Y * ct - Z * st, z2 = Y * st + Z * ct;
            float x3 = X * cp - y2 * sp, y3 = X * sp + y2 * cp;
            float k = D / (D + z2);
            float sx = cx + x3 * R * k + v.shift(std::clamp(z2 * 1.6f, -1.f, 1.f)), sy = cy + y3 * R * k;
            float b = s.bright * (0.45f + 0.9f * band_lin(a, s.r));
            if (shock_ >= 0) {
                float d = s.r - shock_;
                b += std::exp(-d * d / 0.003f) * shockStr_ * 2.2f;
            }
            Rgb col = s.r < 0.1f ? Rgb{255, 235, 210} : pal(s.hue + ft * 0.01f);
            c.splat(sx, sy, std::max(1.1f, s.size * 1.3f * k), col * (b * 1.7f));
        }
        c.splat(cx, cy, R * 0.05f, Rgb{255, 245, 230} * (0.5f + 0.6f * a.beat_env));
    }
};

}  // namespace

std::unique_ptr<Effect> make_stage() { return std::make_unique<Stage>(); }
std::unique_ptr<Effect> make_tube() { return std::make_unique<Tube>(); }
std::unique_ptr<Effect> make_storm() { return std::make_unique<Storm>(); }
std::unique_ptr<Effect> make_bars() { return std::make_unique<Bars>(); }
std::unique_ptr<Effect> make_galaxy() { return std::make_unique<Galaxy>(); }

}  // namespace visualtv::viz::fx
