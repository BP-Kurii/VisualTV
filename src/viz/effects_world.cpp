// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Scenes with people and places: DJ booth, neon city in the rain, pulsar, rhythm run.
#include "viz/fxutil.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace visualtv::viz::fx {

namespace {

Rgb mix(const Rgb& a, const Rgb& b, float k) { return a * (1 - k) + b * k; }

// --------------------------------------------------------------- DJ booth ---
// The DJ's view: two players and a mixer on the desk in front (jog wheels turn, the active player's display
// shows the real waveform scrolling past, the meters jump), beyond the booth the crowd as silhouettes against
// the light, moving heads sweep the haze on the beat. Every 32 beats the DJ fades over to the other deck;
// a build-up raises the hands and speeds the lights up, a drop sets off strobes and every hand goes up.
// The crowd jumps on the beat; a chaser runs along the truss, a light organ on the back wall plays the
// bass/mid/high bands, a mirror ball throws spots across the room, floor lights sweep up from the sides.
class DjBooth : public Effect {
    struct Person { float x, y, s, ph, arms, lean, jt, jd, jh; int row; };
    struct Beam { float x, a0, a1, hue; };
    static constexpr int kWave = 240;
    int w_ = 0, h_ = 0;
    float u_ = 1;
    Canvas small_;
    NoiseTex n_;
    std::vector<Person> crowd_;
    static constexpr int kBeams = 10;  // 8 moving heads on the truss + 2 floor lights
    Beam beams_[kBeams];
    BeatMotion move_;
    BeatPlanner plan_;
    float wave_[kWave][3] = {{0}};  // per frame: bass, mid, highs (newest at the end)
    float cue_[kWave][3] = {{0}};   // the track waiting on the other deck
    float rot_[2] = {0, 0}, xf_ = 0.f, xfTo_ = 0.f, jump_ = 0, strobe_ = 0, strobeT_ = 0, flash_ = 0, hands_ = 0, vu_[2] = {0, 0}, chase_ = 0, ball_ = 0;
    float organ_[4] = {0, 0, 0, 0}, organAvg_[4] = {0.2f, 0.2f, 0.2f, 0.2f};
    float tens_ = 0;
    int beats_ = 0;

    // a point on the desk: X across (−1 … 1), Z away from the DJ (0 near … 1 front edge)
    void desk(float X, float Z, float& sx, float& sy, float sh) const {
        const float d = 1.4f + 1.6f * Z;
        sx = w_ * 0.5f + X * w_ * 0.75f / d + sh;
        sy = h_ * 0.25f + h_ * 1.05f / d;
    }
    void quad(Canvas& c, float x0, float z0, float x1, float z1, const Rgb& col, float sh, float alpha = 1.f, bool add = false) const {
        float p[8];
        desk(x0, z0, p[0], p[1], sh); desk(x1, z0, p[2], p[3], sh); desk(x1, z1, p[4], p[5], sh); desk(x0, z1, p[6], p[7], sh);
        c.fill_poly(p, 4, col, alpha, add);
    }
    void ellipse(Canvas& c, float X, float Z, float r, const Rgb& col, float sh, bool add = false) const {
        float p[64];
        for (int i = 0; i < 32; ++i) {
            const float an = kTau * i / 32;
            desk(X + std::cos(an) * r, Z + std::sin(an) * r * 1.25f, p[i * 2], p[i * 2 + 1], sh);
        }
        c.fill_poly(p, 32, col, 1.f, add);
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        n_ = NoiseTex::make(256, 4, 3131);
        crowd_.clear();
        for (int r = 0; r < 5; ++r) {  // far rows first (drawn first)
            const int n = 18 + r * 3;
            for (int k = 0; k < n; ++k) {
                const float s = h_ * (0.035f + 0.016f * r) * frand(0.88f, 1.12f);
                crowd_.push_back({(k + frand(-0.35f, 0.35f) + (r % 2) * 0.5f) / n * w_ * 1.1f - w_ * 0.05f, h_ * (0.4f + 0.05f * r) + frand(-0.01f, 0.01f) * h_,
                                  s, frand(0, kTau), 0, frand(-0.15f, 0.15f), 1.f, 1.f, 0.f, r});
            }
        }
        for (int i = 0; i < kBeams; ++i) beams_[i] = {(i + 0.5f) / 8.f, frand(-0.5f, 0.5f), frand(-0.5f, 0.5f), i / 8.f};
        for (int i = 0; i < kWave; ++i) {  // a calm made-up track on the waiting deck
            const float e = 0.3f + 0.25f * std::sin(i * 0.05f) + 0.2f * frand();
            cue_[i][0] = e * (i % 8 < 2 ? 1.f : 0.4f); cue_[i][1] = e * 0.6f; cue_[i][2] = e * 0.4f * frand();
        }
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            const bool drop = drop_now(a, t, dt);
            plan_.tempo(a, t);
            move_.update(a, t, plan_.period, 2);
            if (move_.progress(t) <= 0.02f)
                for (auto& b : beams_) { b.a0 = b.a1; b.a1 = frand(-0.6f, 0.6f) * (1.f - 0.6f * tens_); }
            tens_ += (a.tension - tens_) * std::min(1.f, fdt * 3.f);
            jump_ = std::max(jump_ * std::pow(0.01f, fdt), a.beat ? 0.4f + 0.6f * a.beat_strength * (0.4f + 0.6f * a.energy) : 0.f);
            flash_ *= std::pow(0.002f, fdt);
            if (drop) { strobeT_ = 3.5f; hands_ = 1.f; flash_ = 1.f; }
            strobeT_ = std::max(0.f, strobeT_ - fdt);
            strobe_ = strobeT_ > 0 && a.beat ? 1.f : strobe_ * std::pow(1e-4f, fdt);
            if (tens_ > 0.5f && a.beat) strobe_ = std::max(strobe_, 0.5f * tens_);
            hands_ = std::max(hands_ * std::pow(0.5f, fdt), 0.9f * tens_);
            if (a.beat && ++beats_ % 32 == 0) xfTo_ = xfTo_ > 0.5f ? 0.f : 1.f;
            xf_ += (xfTo_ - xf_) * std::min(1.f, fdt * 0.8f);
            for (int d = 0; d < 2; ++d) {
                const float on = d == 0 ? 1.f - xf_ : xf_;
                rot_[d] += fdt * kTau * 0.55f * (on > 0.05f || d == int(xfTo_ + 0.5f) ? 1.f : 0.f);
                vu_[d] = std::max(on * a.level * 1.1f, vu_[d] - fdt * 1.4f);
            }
            std::copy(&wave_[1][0], &wave_[0][0] + 3 * kWave, &wave_[0][0]);
            wave_[kWave - 1][0] = a.bass; wave_[kWave - 1][1] = a.mid; wave_[kWave - 1][2] = a.treble;
            // crowd: on a beat most of them jump (everybody after a drop), the arc lasts most of a beat
            const float pJump = flash_ > 0.3f ? 1.f : 0.15f + 0.75f * a.energy + 0.2f * tens_;
            for (auto& p : crowd_) {
                p.jt += fdt;
                if (a.beat && p.jt > p.jd * 0.9f && frand() < pJump) {
                    p.jt = 0;
                    p.jd = plan_.period * frand(0.7f, 0.85f);
                    p.jh = p.s * frand(0.9f, 1.6f) * (0.35f + 0.65f * a.beat_strength) * (0.4f + 0.6f * a.energy + 0.5f * flash_);
                }
                p.arms += (hands_ * (0.75f + 0.25f * std::sin(p.ph)) - p.arms) * std::min(1.f, fdt * 4.f);
            }
            chase_ += fdt / std::max(0.2f, plan_.period) * (flash_ > 0.3f || tens_ > 0.6f ? 8.f : 4.f);
            ball_ += fdt * (0.25f + 0.35f * tens_);
            const float org[4] = {a.bass, band_lin(a, 0.2f) * 1.2f, band_lin(a, 0.45f) * 1.5f, band_lin(a, 0.75f) * 2.f};
            for (int i = 0; i < 4; ++i) {  // relative to the band's own recent level, so the lamps really flash
                organAvg_[i] += (org[i] - organAvg_[i]) * std::min(1.f, fdt * 0.7f);
                const float rel = std::clamp((org[i] / std::max(0.03f, organAvg_[i]) - 0.85f) * 1.6f, 0.f, 1.f);
                organ_[i] = std::max(rel, organ_[i] - fdt * 5.f);
            }
        }
        const float mp = move_.progress(t);
        const float flashAll = std::min(1.f, strobe_ + flash_ * 0.6f);

        // --- the club: dark back wall, haze lit by the beams (half resolution)
        const int W = small_.w, H = small_.h;
        struct B2 { float x, y, dx, dy; Rgb col; };
        B2 bm[kBeams];
        for (int i = 0; i < kBeams; ++i) {
            const float an = beams_[i].a0 + (beams_[i].a1 - beams_[i].a0) * mp + 0.15f * std::sin(ft * (0.6f + 2.f * tens_) + i);
            const Rgb col = mix(pal(beams_[i].hue), Rgb{255, 255, 255}, std::min(1.f, flashAll + 0.3f * tens_)) *
                            (0.35f + 0.45f * a.level + 0.6f * jump_ * a.energy + 0.8f * flashAll);
            if (i < 8) {
                bm[i] = {beams_[i].x * W, -H * 0.02f, std::sin(an), std::cos(an), col};
            } else {  // floor lights at the sides, sweeping up across the room
                const float sd = i == 8 ? 1.f : -1.f, th = 0.75f + 0.35f * std::sin(ft * (0.5f + 1.5f * tens_) + i * 2.f) + 0.2f * an;
                bm[i] = {i == 8 ? -W * 0.02f : W * 1.02f, H * 0.55f, sd * std::sin(th), -std::cos(th), col * 0.8f};
            }
        }
        const float bgs = v.shift(1.f) * 0.5f;
        const Rgb wall = pal(0.55f);
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                const float vy = float(y) / H;
                for (int x = 0; x < W; ++x) {
                    const float bx = x - bgs;
                    const float haze = 0.55f + 0.45f * n_.at(bx * 0.3f + ft * 4.f, y * 0.3f - ft * 1.5f);
                    // back wall with an LED strip pulsing with the bass, glow from the crowd's level
                    Rgb col = Rgb{5, 4, 9} + wall * (0.05f + 0.1f * a.bass) * smoothstep(0.1f, 0.45f, vy);
                    for (const auto& b : bm) {
                        const float rx = bx - b.x, ry = y - b.y;
                        const float along = rx * b.dx + ry * b.dy;
                        if (along <= 0) continue;
                        const float perp = std::fabs(rx * b.dy - ry * b.dx), wid = 2.f + along * 0.09f;
                        const float q = perp / wid;
                        if (q < 2.f) col = col + b.col * (std::exp(-q * q * 2.f) * haze * 0.55f * std::exp(-along / (H * 1.1f)));
                    }
                    col = col + Rgb{230, 230, 255} * (0.35f * flashAll * haze * (1.f - vy));
                    out[x] = pack(col);
                }
            }
        });
        upscale2(small_, c);
        const float wsh = bgs * 2.f;  // back-wall disparity in full-res pixels

        // light organ on the back wall: red bass, yellow low mids, green high mids, blue highs
        {
            static const Rgb oc[4] = {{255, 40, 30}, {255, 190, 30}, {40, 255, 70}, {50, 110, 255}};
            const int n = 16;
            const float pw = w_ * 0.5f, x0 = (w_ - pw) * 0.5f + wsh, y0 = h_ * 0.3f, bh = h_ * 0.045f, bw = pw / n;
            const float bp[8] = {x0 - bw * 0.2f, y0 - bh * 0.2f, x0 + pw + bw * 0.2f, y0 - bh * 0.2f,
                                 x0 + pw + bw * 0.2f, y0 + bh * 1.2f, x0 - bw * 0.2f, y0 + bh * 1.2f};
            c.fill_poly(bp, 4, Rgb{10, 10, 14}, 1.f);
            for (int i = 0; i < n; ++i) {
                const int g = i % 4;
                const float lv = organ_[g];
                const float lx = x0 + bw * (i + 0.12f), lw = bw * 0.76f;
                const float q[8] = {lx, y0, lx + lw, y0, lx + lw, y0 + bh, lx, y0 + bh};
                c.fill_poly(q, 4, oc[g] * (0.1f + 0.9f * lv), 1.f);
                if (lv > 0.05f) c.splat(lx + lw * 0.5f, y0 + bh * 0.5f, bw * 1.6f, oc[g] * (0.3f * lv));
            }
        }
        // truss with the chaser lights and the lamp heads
        {
            const float ty = h_ * 0.03f;
            const float tq[8] = {0, ty - h_ * 0.012f, float(w_), ty - h_ * 0.012f, float(w_), ty + h_ * 0.012f, 0, ty + h_ * 0.012f};
            c.fill_poly(tq, 4, Rgb{22, 22, 28}, 1.f);
            const int n = 48, step = int(std::floor(chase_));
            const bool frantic = flashAll > 0.3f;
            for (int i = 0; i < n; ++i) {
                const float x = (i + 0.5f) / n * w_ + wsh;
                const bool lit = frantic ? (i + step) % 2 == 0 : (i + step) % 6 == 0 || (n - i + step) % 6 == 0;
                const Rgb col = pal(float(i % 12) / 12.f + ft * 0.03f);
                c.splat(x, ty, 4.f * u_, lit ? mix(col, Rgb{255, 255, 255}, 0.4f) : col * 0.12f);
                if (lit) c.splat(x, ty, 14.f * u_, col * 0.4f);
            }
            for (int i = 0; i < 8; ++i) c.splat(bm[i].x * 2.f + wsh, h_ * 0.01f, h_ * 0.025f, bm[i].col * 0.8f);
            for (int i = 8; i < kBeams; ++i) c.splat(bm[i].x * 2.f + wsh, bm[i].y * 2.f, h_ * 0.03f, bm[i].col * 0.6f);
        }
        // mirror ball
        const float ballX = w_ * 0.5f + wsh, ballY = h_ * 0.1f, ballR = h_ * 0.04f;
        {
            float bp[48];
            for (int i = 0; i < 24; ++i) { const float an = kTau * i / 24; bp[i * 2] = ballX + std::cos(an) * ballR; bp[i * 2 + 1] = ballY + std::sin(an) * ballR; }
            c.line(ballX, h_ * 0.04f, ballX, ballY - ballR, 1.f * u_, Rgb{60, 60, 66});
            c.fill_poly(bp, 24, Rgb{70, 72, 80}, 1.f);
            for (int k = 0; k < 40; ++k) {  // facets glinting as it turns
                const float lon = k * 2.39996f + ball_ * kTau, lat = std::asin(2.f * (k + 0.5f) / 40.f - 1.f);
                const float z = std::cos(lon) * std::cos(lat);
                if (z < 0.1f) continue;
                const float gl = std::pow(std::max(0.f, std::sin(lon * 3.f + k)), 8.f);
                c.splat(ballX + std::sin(lon) * std::cos(lat) * ballR, ballY + std::sin(lat) * ballR, 2.f * u_,
                        Rgb{140, 140, 150} * (0.4f * z) + Rgb{255, 255, 255} * (gl * (0.5f + 0.5f * a.level)));
            }
        }

        // --- crowd: black silhouettes, rim-lit by the lights; they bounce on the beat
        const Rgb rimCol = mix(pal(0.5f), Rgb{255, 255, 255}, flashAll) * (0.25f + 0.4f * a.level + 0.6f * flashAll);
        for (const auto& p : crowd_) {
            const float depth = 1.f - p.row / 4.f;
            const float sh = v.shift(0.4f * depth - 0.1f);
            const float u = std::min(1.f, p.jt / p.jd);
            const float x = p.x + sh, y = p.y - p.jh * 4.f * u * (1.f - u);
            const float s = p.s;
            const Rgb body = Rgb{3, 3, 5} + rimCol * (0.08f * depth);
            // shoulders/torso
            const float tp[10] = {x - s * 0.95f, y + s * 0.75f, x - s * 0.7f, y + s * 0.45f, x + s * 0.7f, y + s * 0.45f,
                                  x + s * 0.95f, y + s * 0.75f, x, y + s * 3.f};
            float torso[8] = {tp[0], tp[1], tp[2], tp[3], tp[4], tp[5], tp[6], tp[7]};
            float lower[8] = {tp[0], tp[1], tp[6], tp[7], x + s * 1.f, y + s * 3.f, x - s * 1.f, y + s * 3.f};
            c.fill_poly(torso, 4, body, 1.f);
            c.fill_poly(lower, 4, body, 1.f);
            // arms: from the shoulders up in a V when raised
            if (p.arms > 0.08f) {
                for (int sd = -1; sd <= 1; sd += 2) {
                    const float ax = x + sd * s * 0.75f, ay = y + s * 0.55f;
                    const float an = (0.15f + 0.35f * (1.f - p.arms)) * sd + p.lean;
                    const float len = s * 1.9f * p.arms;
                    const float ex = ax + std::sin(an) * len, ey = ay - std::cos(an) * len;
                    c.line(ax, ay, ex, ey, s * 0.2f, body);
                    c.splat(ex, ey, s * 0.2f, body);
                    c.line(ax, ay, ex, ey, s * 0.03f, rimCol * (0.25f * depth));
                }
            }
            // head + rim light
            float hp[24];
            for (int i = 0; i < 12; ++i) { const float an = kTau * i / 12; hp[i * 2] = x + std::cos(an) * s * 0.36f; hp[i * 2 + 1] = y + std::sin(an) * s * 0.44f; }
            c.fill_poly(hp, 12, body, 1.f);
            c.splat(x - s * 0.15f, y - s * 0.35f, s * 0.22f, rimCol * (0.35f * depth));
        }

        // mirror ball spots wandering across the room (on the wall and over the crowd)
        {
            const float lvl = 0.25f + 0.5f * a.level + 0.5f * flashAll;
            for (int k = 0; k < 140; ++k) {
                const float lon = k * 2.39996f + ball_ * kTau, lat = std::asin(2.f * (k + 0.5f) / 140.f - 1.f) * 0.9f;
                const float z = std::cos(lon);
                if (z < 0.15f || lat < -0.2f) continue;
                const float x = ballX + std::sin(lon) / z * w_ * 0.22f, y = ballY + std::tan(std::max(0.f, lat)) * h_ * 0.35f + h_ * 0.05f;
                if (x < -10 || x > w_ + 10 || y > h_ * 0.62f) continue;
                const float tw = 0.6f + 0.4f * std::sin(k * 7.1f + ft * 9.f);
                c.splat(x, y, (3.5f + 2.5f * z) * u_, mix(pal(k * 0.07f), Rgb{255, 255, 255}, 0.7f) * (1.6f * lvl * tw * z));
            }
        }

        // --- the booth (in front of everything)
        const float dsh = v.shift(-0.8f);
        {
            float top[8];
            desk(-1.6f, 0.f, top[0], top[1], dsh); desk(1.6f, 0.f, top[2], top[3], dsh);
            desk(1.6f, 1.f, top[4], top[5], dsh); desk(-1.6f, 1.f, top[6], top[7], dsh);
            c.fill_poly(top, 4, Rgb{14, 14, 18}, 1.f);
            // chaser along the edge facing the crowd, running outwards from the middle
            const int n = 40, step = int(std::floor(chase_));
            for (int i = 0; i < n; ++i) {
                const float f = (i + 0.5f) / n;
                const int dist = std::abs(i - n / 2);
                const bool lit = flashAll > 0.3f ? (i + step) % 2 == 0 : (dist - step % 8 + 80) % 8 == 0;
                const Rgb col = pal(float(dist) / n + ft * 0.05f);
                const float x = top[6] + (top[4] - top[6]) * f, y = top[7] + (top[5] - top[7]) * f;
                c.splat(x, y, 4.f * u_, lit ? mix(col, Rgb{255, 255, 255}, 0.3f) : col * 0.15f);
                if (lit) c.splat(x, y, 13.f * u_, col * (0.35f + 0.3f * jump_));
            }
        }
        for (int d = 0; d < 2; ++d) {
            const float cx = d == 0 ? -0.62f : 0.62f;
            const float on = d == 0 ? 1.f - xf_ : xf_;
            const Rgb acc = pal(d * 0.45f + 0.1f);
            quad(c, cx - 0.36f, 0.06f, cx + 0.36f, 0.88f, Rgb{26, 26, 31}, dsh);
            quad(c, cx - 0.35f, 0.07f, cx + 0.35f, 0.87f, Rgb{20, 20, 24}, dsh);
            // display with the waveform: the playing deck shows the music as it passes the playhead
            const float sx0 = cx - 0.27f, sx1 = cx + 0.27f, sz0 = 0.6f, sz1 = 0.85f;
            quad(c, sx0, sz0, sx1, sz1, Rgb{6, 8, 14}, dsh);
            const int N = 96;
            for (int i = 0; i < N; ++i) {
                const int k = int(float(i) / N * (kWave - 1));
                const float* s = on > 0.3f ? wave_[k] : cue_[(k + beats_ * 2) % kWave];
                const float X0 = sx0 + (sx1 - sx0) * i / N, X1 = sx0 + (sx1 - sx0) * (i + 0.8f) / N;
                const float mid = (sz0 + sz1) * 0.5f, amp = (sz1 - sz0) * 0.45f;
                const float hl = std::min(1.f, s[0] * 0.9f + s[1] * 0.3f), hh = std::min(1.f, s[2] * 0.8f);
                const float bright = on > 0.3f ? 1.f : 0.45f;
                quad(c, X0, mid - amp * hl, X1, mid + amp * hl, Rgb{40, 110, 255} * bright, dsh);
                quad(c, X0, mid - amp * hh * 0.6f, X1, mid + amp * hh * 0.6f, Rgb{255, 170, 60} * bright, dsh);
            }
            float px0, py0, px1, py1;  // playhead
            desk(sx0 + (sx1 - sx0) * 0.98f, sz0, px0, py0, dsh); desk(sx0 + (sx1 - sx0) * 0.98f, sz1, px1, py1, dsh);
            c.line(px0, py0, px1, py1, 1.2f * u_, Rgb{255, 255, 255});
            // jog wheel: metal rim, dark platter, rotating marker, LED ring
            const float jz = 0.3f, jr = 0.18f;
            ellipse(c, cx, jz, jr * 1.12f, Rgb{55, 55, 62}, dsh);
            ellipse(c, cx, jz, jr, Rgb{16, 16, 20}, dsh);
            ellipse(c, cx, jz, jr * 0.38f, mix(Rgb{40, 40, 46}, acc, 0.5f * on), dsh);
            for (int k = 0; k < 28; ++k) {
                const float an = kTau * k / 28;
                float lx, ly;
                desk(cx + std::cos(an) * jr * 1.06f, jz + std::sin(an) * jr * 1.06f * 1.25f, lx, ly, dsh);
                const float lit = std::fmod(float(k) / 28.f - rot_[d] / kTau + 10.f, 1.f) < 0.12f ? 1.f : 0.25f;
                c.splat(lx, ly, 3.2f * u_, acc * (lit * (0.3f + 0.7f * on) * (0.6f + 0.6f * jump_)));
            }
            float ax, ay, bx2, by2;
            desk(cx + std::cos(rot_[d]) * jr * 0.4f, jz + std::sin(rot_[d]) * jr * 0.4f * 1.25f, ax, ay, dsh);
            desk(cx + std::cos(rot_[d]) * jr * 0.95f, jz + std::sin(rot_[d]) * jr * 0.95f * 1.25f, bx2, by2, dsh);
            c.line(ax, ay, bx2, by2, 1.6f * u_, Rgb{210, 210, 220});
            // play / cue buttons
            for (int b = 0; b < 2; ++b) {
                float qx, qy;
                desk(cx - 0.28f + b * 0.09f, 0.1f, qx, qy, dsh);
                const bool lit = b == 0 ? on > 0.5f : std::fmod(ft, 1.f) < 0.5f && on < 0.5f;
                c.splat(qx, qy, 6.f * u_, (b == 0 ? Rgb{60, 255, 90} : Rgb{255, 160, 30}) * (lit ? 0.9f : 0.12f));
            }
        }
        // mixer: two channels with EQ knobs, LED meters and faders, crossfader at the bottom
        quad(c, -0.2f, 0.04f, 0.2f, 0.9f, Rgb{28, 28, 34}, dsh);
        for (int d = 0; d < 2; ++d) {
            const float X = d == 0 ? -0.1f : 0.1f;
            for (int k = 0; k < 3; ++k) {
                float kx, ky;
                desk(X, 0.82f - 0.09f * k, kx, ky, dsh);
                c.splat(kx, ky, 5.f * u_, Rgb{90, 90, 100});
                const float an = -2.2f + 4.4f * (0.5f + 0.15f * std::sin(ft * 0.3f + k + d));
                c.line(kx, ky, kx + std::sin(an) * 5.f * u_, ky - std::cos(an) * 5.f * u_, 1.f * u_, Rgb{240, 240, 240});
            }
            for (int s2 = 0; s2 < 12; ++s2) {  // meter
                const float z = 0.5f - s2 * 0.022f;
                const bool lit = vu_[d] * 12.f > s2;
                const Rgb col = s2 > 9 ? Rgb{255, 50, 50} : s2 > 7 ? Rgb{255, 200, 40} : Rgb{40, 255, 90};
                quad(c, X + 0.03f, z, X + 0.065f, z + 0.014f, col * (lit ? 1.f : 0.1f), dsh);
            }
            const float fz = 0.18f + 0.18f * (d == 0 ? 1.f - xf_ : xf_);  // channel fader
            quad(c, X - 0.012f, 0.16f, X + 0.012f, 0.38f, Rgb{8, 8, 10}, dsh);
            quad(c, X - 0.035f, fz, X + 0.035f, fz + 0.03f, Rgb{200, 200, 210}, dsh);
        }
        quad(c, -0.12f, 0.08f, 0.12f, 0.095f, Rgb{8, 8, 10}, dsh);
        const float cxf = -0.1f + 0.2f * xf_;
        quad(c, cxf - 0.02f, 0.07f, cxf + 0.02f, 0.105f, Rgb{220, 220, 230}, dsh);
    }
};

// ---------------------------------------------------------- Neon city ---
// Down a wet street at night between tall buildings, slowly moving forward: neon signs with glyphs hang
// from the facades, each one lit by its own band of the spectrum (a street-sized equalizer), hi-hats make
// them flicker, the beat surges through all of them; lit windows, cars, rain, everything glows in the haze
// and smears in the wet asphalt. A build-up makes the power hum and flicker, a drop is lightning and full power.
class NeonCity : public Effect {
    struct Block { float z0, len, h, back, hue, seed; int side, vsign, board; float band, vY, vH, bY; };
    struct Car { float z, x, speed; bool toward; };
    struct Streak { float x, y, len, z; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    std::vector<Block> blocks_;
    std::vector<Car> cars_;
    std::vector<Streak> rain_;
    Canvas glow_;  // quarter resolution bloom
    std::vector<Pixel> tmp_;
    NoiseTex n_;
    float camZ_ = 0, surge_ = 0, flick_ = 0, flash_ = 0, speed_ = 3.f, nextZ_[2] = {0, 0};
    float bands_[16] = {0};

    void addBlock(int side) {
        Block b;
        b.side = side;
        b.z0 = nextZ_[side == -1 ? 0 : 1];
        b.len = frand(5.f, 11.f);
        b.h = frand(14.f, 40.f);
        b.back = frand(0.f, 1.2f);
        b.hue = frand(0, 1);
        b.seed = frand(0, 1000);
        b.vsign = frand() < 0.75f ? int(frand(3.f, 7.f)) : 0;  // vertical sign: number of glyphs
        b.board = frand() < 0.6f ? int(frand(3.f, 7.f)) : 0;   // horizontal board along the facade
        b.band = frand(0.02f, 0.95f);
        b.vY = frand(3.5f, 7.f);
        b.vH = b.vsign * 1.15f;
        b.bY = frand(2.6f, 3.4f);
        nextZ_[side == -1 ? 0 : 1] += b.len + frand(0.f, 2.f);
        blocks_.push_back(b);
    }
    // stroke glyph: up to 4 strokes between points of a 3×3 grid, picked by a hash
    template <class F>
    static void glyph(uint32_t seed, F&& stroke) {
        static const int pairs[][4] = {{0, 0, 2, 0}, {0, 1, 2, 1}, {0, 2, 2, 2}, {0, 0, 0, 2}, {1, 0, 1, 2}, {2, 0, 2, 2},
                                       {0, 0, 2, 2}, {2, 0, 0, 2}, {0, 1, 1, 0}, {1, 2, 2, 1}, {1, 0, 2, 1}, {0, 1, 1, 2}};
        int n = 0;
        for (int k = 0; k < 12 && n < 4; ++k)
            if (hash2(int(seed), k * 7 + 3) < 0.33f) { stroke(pairs[k][0] * 0.5f, pairs[k][1] * 0.5f, pairs[k][2] * 0.5f, pairs[k][3] * 0.5f); ++n; }
        if (!n) stroke(0.f, 0.5f, 1.f, 0.5f);
    }

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        glow_.resize((w + 3) / 4, (h + 3) / 4);
        tmp_.assign(glow_.px.size(), 0u);
        n_ = NoiseTex::make(256, 4, 4242);
        blocks_.clear(); cars_.clear(); rain_.clear();
        camZ_ = 0; nextZ_[0] = nextZ_[1] = 1.f;
        while (nextZ_[0] < 90) addBlock(-1);
        while (nextZ_[1] < 90) addBlock(1);
        for (int i = 0; i < 450; ++i) rain_.push_back({frand(0, 1) * w, frand(0, 1) * h, frand(0.03f, 0.09f) * h, frand(0.3f, 1.f)});
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            const bool drop = drop_now(a, t, dt);
            const float tone = std::clamp(a.treble / (a.bass + a.treble + 1e-3f), 0.f, 1.f);
            speed_ += ((1.2f + 3.5f * a.bass * a.energy + 5.f * a.tension) - speed_) * std::min(1.f, fdt * 1.5f);
            if (drop) speed_ = 12.f;
            camZ_ += fdt * speed_;
            surge_ = std::max(surge_ * std::pow(0.08f, fdt), a.beat ? 0.4f + 0.6f * a.beat_strength : 0.f);
            if (a.accent) surge_ = std::max(surge_, 0.8f * a.accent_strength + 0.3f);
            flick_ = a.beat && tone > 0.5f ? 1.f : flick_ * std::pow(0.001f, fdt);
            flash_ = std::max(flash_ * std::pow(0.03f, fdt), drop ? 1.f : 0.f);
            for (int i = 0; i < 16; ++i) bands_[i] = std::max(band_lin(a, (i + 0.5f) / 16.f), bands_[i] - fdt * 2.5f);
            blocks_.erase(std::remove_if(blocks_.begin(), blocks_.end(), [&](const Block& b) { return b.z0 + b.len < camZ_ - 2; }), blocks_.end());
            while (nextZ_[0] < camZ_ + 90) addBlock(-1);
            while (nextZ_[1] < camZ_ + 90) addBlock(1);
            if (a.beat && cars_.size() < 7 && frand() < 0.6f) {
                const bool toward = frand() < 0.55f;
                cars_.push_back({toward ? camZ_ + 90.f : camZ_ + 2.f, toward ? -1.9f : 1.9f, frand(12.f, 20.f), toward});
            }
            for (auto& car : cars_) car.z += (car.toward ? -car.speed : car.speed * 0.5f + speed_) * fdt;
            cars_.erase(std::remove_if(cars_.begin(), cars_.end(), [&](const Car& k) { return k.z < camZ_ + 0.8f || k.z > camZ_ + 110; }), cars_.end());
            for (auto& r : rain_) {
                r.y += h_ * (1.3f + 1.0f * r.z) * fdt;
                r.x -= h_ * 0.12f * r.z * fdt;
                if (r.y > h_) { r.y -= h_ + r.len; r.x = frand(0, 1.1f) * w_; }
            }
        }
        // power hum before a drop: everything flickers more the closer it gets
        const float hum = a.tension > 0.2f ? (hash2(int(t * 30), 5) < 0.25f * a.tension ? 0.35f : 1.f) : 1.f;
        const float cx = w_ * 0.5f, cy = h_ * 0.45f, f = h_ * 0.9f, eye = 1.7f, camX = -0.6f;
        auto proj = [&](float X, float Y, float Z, float& sx, float& sy) {
            const float z = std::max(0.4f, Z - camZ_);
            sx = cx + (X - camX) / z * f + v.shift(std::clamp(1.f - 6.f / z, -1.f, 1.f));
            sy = cy - (Y - eye) / z * f;
            return z;
        };
        // --- sky: city haze glowing from below, far skyline at the end of the street
        const Rgb hazeC = pal(0.75f), hazeW = pal(0.1f);
        const float fs = v.shift(1.f);
        parallel_rows(h_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &c.px[size_t(y) * w_];
                const float vy = float(y) / cy;
                for (int x = 0; x < w_; ++x) {
                    Rgb col = mix(Rgb{3, 2, 9}, Rgb{30, 14, 40} + hazeC * 0.18f, std::min(1.f, vy * vy)) + Rgb{170, 170, 230} * (0.55f * flash_);
                    if (y <= cy) {
                        // skyline far away: towers by column, tiny lit windows
                        const float bx = (x - fs) / (w_ * 0.006f);
                        const int col_i = int(std::floor(bx));
                        const float top = cy - h_ * (0.04f + 0.12f * hash2(col_i, 11) * hash2(col_i, 13));
                        if (y > top) {
                            col = Rgb{10, 7, 18} + hazeC * (0.06f * vy);
                            const int wx = int(x / (2.f * u_ + 1)), wy = int(y / (3.f * u_ + 1));
                            if (hash2(wx, wy) < 0.12f) col = col + hazeW * 0.35f;
                        }
                    } else {
                        col = Rgb{6, 5, 10};
                    }
                    out[x] = pack(col);
                }
            }
        });
        std::vector<const Block*> order;
        for (const auto& b : blocks_) order.push_back(&b);
        std::sort(order.begin(), order.end(), [](const Block* p, const Block* q) { return p->z0 > q->z0; });
        const float power = (0.55f + 0.5f * surge_ + 1.2f * flash_) * hum;
        auto drawBlocks = [&](bool mirror) {
            const float ms = mirror ? -1.f : 1.f, dim = mirror ? 0.8f : 1.f;
            for (const Block* b : order) {
                const float z0 = std::max(b->z0, camZ_ + 0.6f), z1 = b->z0 + b->len;
                if (z1 <= z0) continue;
                const float X = b->side * (7.f + b->back);
                float p[8], qx, qy;
                const float fogZ = proj(X, 0, (z0 + z1) * 0.5f, qx, qy);
                const float fog = std::clamp(fogZ / 95.f, 0.f, 1.f);
                const Rgb wall = mix(Rgb{12, 10, 18} + pal(b->hue) * 0.025f, Rgb{30, 14, 40} + hazeC * 0.15f, fog) * dim;
                if (b->z0 > camZ_ + 0.6f) {  // the side wall towards us (shows where the next block stands back)
                    proj(X, 0, z0, p[0], p[1]); proj(X, b->h * ms, z0, p[2], p[3]);
                    proj(X + b->side * 14.f, b->h * ms, z0, p[4], p[5]); proj(X + b->side * 14.f, 0, z0, p[6], p[7]);
                    c.fill_poly(p, 4, wall * 0.6f, 1.f);
                }
                proj(X, 0, z0, p[0], p[1]); proj(X, b->h * ms, z0, p[2], p[3]);
                proj(X, b->h * ms, z1, p[4], p[5]); proj(X, 0, z1, p[6], p[7]);
                c.fill_poly(p, 4, wall, 1.f);
                // shop fronts on the ground floor: lit glass between dark pillars, light falls onto the street
                const float near = 1.f - fog;
                for (float sz0 = b->z0 + 0.4f; sz0 < z1 - 0.6f; sz0 += 3.2f) {
                    const float sz1 = std::min(sz0 + 2.6f, z1 - 0.4f);
                    if (sz1 <= z0) continue;
                    const float hs = hash2(int(b->seed + sz0 * 3), 77);
                    if (hs < 0.25f) continue;
                    const float za = std::max(sz0, z0);
                    float q[8];
                    proj(X, 0.3f * ms, za, q[0], q[1]); proj(X, 2.5f * ms, za, q[2], q[3]);
                    proj(X, 2.5f * ms, sz1, q[4], q[5]); proj(X, 0.3f * ms, sz1, q[6], q[7]);
                    const Rgb shop = (hs > 0.7f ? pal(b->hue + 0.2f) * 0.5f : Rgb{255, 200, 140} * 0.4f) * (near * dim * (0.85f + 0.3f * surge_));
                    c.fill_poly(q, 4, shop, 1.f);
                    proj(X, 2.6f * ms, za, q[0], q[1]); proj(X, 2.6f * ms, sz1, q[2], q[3]);  // light strip of the awning
                    c.line(q[0], q[1], q[2], q[3], std::max(0.8f, 0.05f / std::max(0.4f, za - camZ_) * f), pal(b->hue) * (power * near * dim * 0.7f));
                }
                // windows: warm and cool, some flicker with the hi-hats
                for (float wy = 3.8f; wy < b->h - 1.f; wy += 1.5f)
                    for (float wz = b->z0 + 0.5f; wz < z1 - 0.5f; wz += 1.1f) {
                        if (wz < z0) continue;
                        const float hsh = hash2(int(b->seed + wz * 7), int(wy * 3));
                        if (hsh < 0.45f) continue;
                        float a0x, a0y, a1x, a1y;
                        proj(X, wy * ms, wz, a0x, a0y);
                        proj(X, (wy + 0.8f) * ms, wz + 0.6f, a1x, a1y);
                        if (std::fabs(a1y - a0y) < 1.f) continue;
                        const float fl = hsh > 0.97f && flick_ > 0.5f ? 0.2f : 1.f;
                        const Rgb wc = (hsh > 0.85f ? Rgb{120, 190, 255} * 0.5f : hsh > 0.7f ? pal(b->hue + 0.3f) * 0.35f : Rgb{255, 180, 90} * 0.45f) * (near * dim * fl);
                        const float wp[8] = {a0x, a0y, a0x, a1y, a1x, a1y, a1x, a0y};
                        c.fill_poly(wp, 4, wc, 1.f);
                    }
                // the block's signs, lit by their band of the spectrum
                const float lvl = std::min(1.3f, 0.25f + 1.1f * bands_[std::clamp(int(b->band * 16), 0, 15)]);
                const float fl = (flick_ > 0.3f && hash2(int(b->seed), int(t * 12)) < 0.3f) ? 0.25f : 1.f;
                const Rgb nc = pal(b->hue) * (power * lvl * fl * (1.f - 0.6f * fog) * dim);
                if (b->board && b->z0 + 0.8f > camZ_ + 1.f) {  // horizontal board along the facade, glyphs in a row
                    const float bz0 = b->z0 + 0.8f, gw = 1.1f, Xs = X - b->side * 0.08f;
                    float q[8];
                    proj(Xs, b->bY * ms, bz0, q[0], q[1]); proj(Xs, (b->bY + 1.4f) * ms, bz0, q[2], q[3]);
                    proj(Xs, (b->bY + 1.4f) * ms, bz0 + gw * b->board + 0.3f, q[4], q[5]); proj(Xs, b->bY * ms, bz0 + gw * b->board + 0.3f, q[6], q[7]);
                    c.fill_poly(q, 4, Rgb{8, 6, 12} * dim, 1.f);
                    for (int g = 0; g < b->board; ++g) {
                        const float gz = bz0 + 0.25f + g * gw;
                        float sz = 0;
                        glyph(uint32_t(b->seed) * 31 + g, [&](float u0, float v0, float u1, float v1) {
                            float x0, y0, x1, y1;
                            sz = proj(Xs, (b->bY + 0.25f + v0 * 0.9f) * ms, gz + u0 * 0.8f, x0, y0);
                            proj(Xs, (b->bY + 0.25f + v1 * 0.9f) * ms, gz + u1 * 0.8f, x1, y1);
                            c.line(x0, y0, x1, y1, std::max(0.7f, 0.09f / sz * f), nc);
                        });
                    }
                }
                if (b->vsign && b->z0 + 0.3f > camZ_ + 1.f) {  // vertical sign sticking out into the street, facing us
                    const float sz = b->z0 + 0.3f, xIn = X - b->side * 0.3f, xOut = X - b->side * 1.6f;
                    float q[8];
                    proj(xIn, b->vY * ms, sz, q[0], q[1]); proj(xIn, (b->vY + b->vH + 0.3f) * ms, sz, q[2], q[3]);
                    proj(xOut, (b->vY + b->vH + 0.3f) * ms, sz, q[4], q[5]); proj(xOut, b->vY * ms, sz, q[6], q[7]);
                    c.fill_poly(q, 4, Rgb{10, 6, 14} * dim, 1.f);
                    const float lw = std::max(0.8f, 0.1f / std::max(0.4f, sz - camZ_) * f);
                    c.line(q[0], q[1], q[2], q[3], lw, nc * 0.8f); c.line(q[2], q[3], q[4], q[5], lw, nc * 0.8f);
                    c.line(q[4], q[5], q[6], q[7], lw, nc * 0.8f); c.line(q[6], q[7], q[0], q[1], lw, nc * 0.8f);
                    const Rgb gc = pal(b->hue + 0.5f) * (power * lvl * fl * (1.f - 0.6f * fog) * dim);
                    for (int g = 0; g < b->vsign; ++g) {
                        const float gy = b->vY + b->vH + 0.1f - (g + 1) * 1.15f;
                        glyph(uint32_t(b->seed) * 17 + g, [&](float u0, float v0, float u1, float v1) {
                            float x0, y0, x1, y1;
                            const float xa = xIn + (xOut - xIn) * (0.2f + 0.6f * u0), xb = xIn + (xOut - xIn) * (0.2f + 0.6f * u1);
                            proj(xa, (gy + 0.15f + (1.f - v0) * 0.8f) * ms, sz, x0, y0);
                            proj(xb, (gy + 0.15f + (1.f - v1) * 0.8f) * ms, sz, x1, y1);
                            c.line(x0, y0, x1, y1, lw, gc);
                        });
                    }
                }
            }
        };
        drawBlocks(true);
        // wet asphalt over the mirrored city: dark, the reflections smeared into vertical streaks
        const int gy0 = int(cy) + 1;
        {
            std::vector<Pixel> src(c.px.begin() + size_t(gy0) * w_, c.px.end());
            parallel_rows(h_ - gy0, [&](int r0, int r1) {
                for (int y = gy0 + r0; y < gy0 + r1; ++y) {
                    Pixel* out = &c.px[size_t(y) * w_];
                    const float depth = (y - cy) / (h_ - cy);
                    const Rgb base = Rgb{7, 6, 11} * (0.6f + 0.6f * depth);
                    for (int x = 0; x < w_; ++x) {
                        const float nn = n_.at(x * 0.15f, y * 0.012f * (1.f + 4.f * depth) + ft * 0.4f);
                        const int sy = std::clamp(y + int((nn - 0.5f) * h_ * 0.12f * depth), gy0, h_ - 1);
                        const float puddle = 0.45f + 0.5f * smoothstep(0.45f, 0.7f, n_.at(x * 0.02f + 50.f, (y - cy) * 0.15f / (0.05f + depth) + camZ_ * 2.f));
                        out[x] = pack(base + unpack(src[size_t(sy - gy0) * w_ + x]) * puddle);
                    }
                }
            });
        }
        // lane markings
        // flat dashes on the road in perspective, clipped at the near plane: they slide out under the
        // bottom edge instead of vanishing
        for (float z = std::floor(camZ_ / 4.f) * 4.f; z < camZ_ + 80; z += 4.f) {
            const float za = std::max(z, camZ_ + 0.45f), zb = z + 1.8f;
            if (zb <= za) continue;
            float q[8];
            const float zz = proj(-0.08f, 0, za, q[0], q[1]);
            proj(0.08f, 0, za, q[2], q[3]);
            proj(0.08f, 0, zb, q[4], q[5]);
            proj(-0.08f, 0, zb, q[6], q[7]);
            c.fill_poly(q, 4, Rgb{70, 70, 64} * std::max(0.f, 1.f - zz / 70.f), 1.f);
        }
        drawBlocks(false);
        // cars: head lights towards us, tail lights going away, with long reflections
        for (const auto& car : cars_) {
            for (int s = -1; s <= 1; s += 2) {
                float lx, ly;
                const float z = proj(car.x + s * 0.75f, 0.7f, car.z, lx, ly);
                const float r = std::min(h_ * 0.02f, std::max(1.f, 0.3f / z * f));
                const Rgb lc = car.toward ? Rgb{255, 245, 220} : Rgb{255, 30, 40};
                const float fade = std::max(0.f, 1.f - z / 95.f) * smoothstep(1.f, 4.f, z);
                c.splat(lx, ly, r * 3.f, lc * (0.25f * fade));
                c.splat(lx, ly, r, lc * fade);
                float mx, my;
                proj(car.x + s * 0.75f, -0.7f, car.z, mx, my);
                c.line(mx, my, mx, my + r * 12.f, r * 0.8f, lc * (0.22f * fade));
            }
        }
        // bloom: the bright parts, blurred at quarter resolution, added back (the neon glow in the haze)
        {
            const int GW = glow_.w, GH = glow_.h;
            parallel_rows(GH, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y)
                    for (int x = 0; x < GW; ++x) {
                        float r = 0, g = 0, b = 0;
                        for (int k = 0; k < 4; ++k) {
                            const Rgb p = unpack(c.px[size_t(std::min(y * 4 + (k >> 1) * 2, h_ - 1)) * w_ + std::min(x * 4 + (k & 1) * 2, w_ - 1)]);
                            const float m = std::max({p.r, p.g, p.b});
                            const float k2 = m > 70.f ? (m - 70.f) / m : 0.f;
                            r += p.r * k2; g += p.g * k2; b += p.b * k2;
                        }
                        glow_.px[size_t(y) * GW + x] = pack(r * 0.25f, g * 0.25f, b * 0.25f);
                    }
            });
            for (int pass = 0; pass < 3; ++pass) {  // box blur, horizontal then vertical
                const int R = 4;
                parallel_rows(GH, [&](int y0, int y1) {
                    for (int y = y0; y < y1; ++y) {
                        const Pixel* row = &glow_.px[size_t(y) * GW];
                        for (int x = 0; x < GW; ++x) {
                            float r = 0, g = 0, b = 0;
                            for (int k = -R; k <= R; ++k) { const Rgb p = unpack(row[std::clamp(x + k, 0, GW - 1)]); r += p.r; g += p.g; b += p.b; }
                            tmp_[size_t(y) * GW + x] = pack(r / (2 * R + 1), g / (2 * R + 1), b / (2 * R + 1));
                        }
                    }
                });
                parallel_rows(GH, [&](int y0, int y1) {
                    for (int y = y0; y < y1; ++y)
                        for (int x = 0; x < GW; ++x) {
                            float r = 0, g = 0, b = 0;
                            for (int k = -R; k <= R; ++k) { const Rgb p = unpack(tmp_[size_t(std::clamp(y + k, 0, GH - 1)) * GW + x]); r += p.r; g += p.g; b += p.b; }
                            glow_.px[size_t(y) * GW + x] = pack(r / (2 * R + 1), g / (2 * R + 1), b / (2 * R + 1));
                        }
                });
            }
            const float bloom = 1.6f + 0.8f * surge_;
            parallel_rows(h_, [&](int y0, int y1) {
                for (int y = y0; y < y1; ++y) {
                    Pixel* out = &c.px[size_t(y) * w_];
                    const float gy = (y + 0.5f) / 4.f - 0.5f;
                    for (int x = 0; x < w_; ++x) {
                        const Rgb gl = unpack(glow_.sample((x + 0.5f) / 4.f - 0.5f, gy));
                        out[x] = pack(unpack(out[x]) + gl * bloom);
                    }
                }
            });
        }
        // rain: thin streaks, brighter near the camera
        const Rgb rcol = mix(Rgb{150, 160, 200}, hazeC, 0.3f) * (0.12f + 0.12f * a.level);
        for (const auto& r : rain_) {
            const int n = int(r.len * r.z);
            for (int k2 = 0; k2 < n; ++k2) {
                const float q = float(k2) / std::max(1, n);
                c.add(int(r.x - r.len * 0.1f * q), int(r.y + r.len * r.z * q), rcol * r.z);
            }
        }
        if (flash_ > 0.5f) {  // lightning over the roofs
            float x = w_ * (0.3f + 0.4f * hash2(int(t * 0.5), 3)), y = 0;
            for (int i = 0; i < 12; ++i) {
                const float nx = x + (hash2(i, int(t * 4)) - 0.5f) * w_ * 0.05f, ny = y + cy * 0.06f;
                c.line(x, y, nx, ny, 2.f * u_, Rgb{225, 225, 255} * flash_);
                x = nx; y = ny;
            }
        }
    }
};

// ---------------------------------------------------------------- Pulsar ---
// A spinning neutron star: its two beams sweep past the viewer exactly on every beat (a flash), lighting
// the remnant gas they cross; magnetic field lines turn with it; a drop is a starquake shock wave.
class Pulsar : public Effect {
    int w_ = 0, h_ = 0;
    float u_ = 1;
    Canvas small_;
    NoiseTex n_;
    BeatPlanner plan_;
    BeatMotion motion_;
    float phi_ = 0, quake_ = -1, glow_ = 0;

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        n_ = NoiseTex::make(256, 6, 1201);
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        if (v.primary && dt > 0) {
            plan_.tempo(a, t);
            motion_.update(a, t, plan_.period, 1);
            // linear half turn per beat: a beam points at the viewer exactly when the beat hits
            float u = float(std::clamp((t - motion_.from) / std::max(1e-3, motion_.to - motion_.from), 0.0, 1.0));
            phi_ = kTau * 0.5f * (motion_.pose + u) + kTau * 0.25f;
            if (drop_now(a, t, dt)) quake_ = 0;
            if (quake_ >= 0) { quake_ += fdt * 0.6f; if (quake_ > 1.2f) quake_ = -1; }
            glow_ += ((0.4f + 0.6f * a.bass + 1.2f * a.tension) - glow_) * std::min(1.f, fdt * 5.f);  // charging up before the drop
        }
        // spin axis in the screen plane (tilted), beam perpendicular to it: through the viewer twice a turn
        const float beta = 0.35f;
        const float Ax = std::sin(beta), Ay = std::cos(beta);
        const float Px = std::cos(beta), Py = -std::sin(beta);
        const float bx = Px * std::cos(phi_), by = Py * std::cos(phi_), bz = std::sin(phi_);
        const float toViewer = std::max(-bz, bz);  // either beam pointing at us (z = -1 is the viewer)
        const float flash = std::pow(toViewer, 120.f);
        const float plen = std::sqrt(bx * bx + by * by) + 1e-4f, ux = bx / plen, uy = by / plen;
        const int W = small_.w, H = small_.h;
        const float cx = W * 0.5f, cy = H * 0.5f;
        const float shellR = H * 0.38f, qR = quake_ >= 0 ? quake_ * H * 0.8f : -1e9f;
        const Rgb neb1 = pal(0.6f), neb2 = pal(0.85f), beamC = Rgb{180, 200, 255} * 0.6f + pal(0.5f) * 0.4f;
        const float bgs = v.shift(1.f) * 0.5f;
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                for (int x = 0; x < W; ++x) {
                    float dx = x - cx - bgs * 0.3f, dy = y - cy, r = std::sqrt(dx * dx + dy * dy) + 1e-3f;
                    Rgb col = Rgb{2, 2, 6} + Rgb{210, 215, 255} * star_field(x - bgs, float(y), 6.f, 0.04f);
                    // remnant shell: filaments in a ring + diffuse inner glow
                    float ang = std::atan2(dy, dx);
                    float fil = n_.at(ang * 40.f + 20.f, r * 0.08f) * n_.at(ang * 120.f, r * 0.25f + ft * 0.3f);
                    float shell = std::exp(-std::pow((r - shellR) / (H * 0.12f), 2.f)) * smoothstep(0.15f, 0.5f, fil);
                    float inner = std::exp(-r / (H * 0.12f)) * 0.4f;
                    // the beams: cones along ±u, foreshortened when pointing at us
                    float along = dx * ux + dy * uy, across = std::fabs(dx * uy - dy * ux);
                    float wdt = H * 0.01f + std::fabs(along) * 0.12f;
                    float reach = H * 1.1f * plen + H * 0.05f;
                    float beam = std::exp(-across * across / (wdt * wdt)) * std::exp(-std::fabs(along) / reach);
                    float gasLit = shell * (0.35f + 2.5f * beam) + inner * glow_;
                    col = col + mix(neb1, neb2, fil) * (gasLit * 0.6f) + beamC * (beam * 0.35f);
                    if (qR > 0) col = col + pal(0.15f) * (std::exp(-std::pow((r - qR) / (H * 0.02f), 2.f)) * (1.2f - quake_));
                    col = col + Rgb{200, 210, 255} * (flash * 0.85f * std::exp(-r / (H * 0.6f)) + flash * 0.25f);
                    out[x] = pack(col);
                }
            }
        });
        upscale2(small_, c);
        // magnetic field lines (dipole loops r = L sin²θ) turning with the star
        const float scx = w_ * 0.5f, scy = h_ * 0.5f;
        for (int k = 0; k < 6; ++k) {
            float ph = phi_ + kTau * k / 6.f;
            float mx = Px * std::cos(ph), my = Py * std::cos(ph), mz = std::sin(ph);
            float Ls = h_ * (0.16f + 0.05f * (k % 3));
            float px0 = 0, py0 = 0;
            for (int i = 0; i <= 40; ++i) {
                float th = kTau * 0.5f * i / 40.f;
                float rr = Ls * std::sin(th) * std::sin(th);
                float X = (Ax * std::cos(th) + mx * std::sin(th)) * rr, Y = (Ay * std::cos(th) + my * std::sin(th)) * rr;
                float bright = 0.12f + 0.15f * glow_ + 0.1f * mz;
                if (i > 0) c.line(scx + px0, scy - py0, scx + X, scy - Y, 1.f * u_, pal(0.5f) * std::max(0.03f, bright));
                px0 = X; py0 = Y;
            }
        }
        // the star
        c.splat(scx, scy, h_ * 0.05f * (1.f + flash), Rgb{180, 200, 255} * (0.5f + glow_ * 0.4f));
        c.splat(scx, scy, h_ * 0.012f, Rgb{255, 255, 255});
    }
};

// ---------------------------------------------------------- Rhythm run ---
// A glowing runner on an endless track. Obstacles come in so that they reach the runner exactly on the
// coming beats: deep beats = blocks to jump over, bright beats = bars to slide under, held bass = a gap
// for a long jump. Orbs between the beats get collected. A drop = boost with a light trail.
class RhythmRun : public Effect {
    enum Type { Block, Bar, Gap };
    struct Obs { double T; Type type; float len; bool cleared; };
    struct Orb { double T; bool got; };
    struct Spark { float x, y, vx, vy, life; Rgb c; };
    int w_ = 0, h_ = 0;
    float u_ = 1;
    Canvas small_;
    NoiseTex n_;
    BeatPlanner plan_;
    std::vector<Obs> obs_;
    std::vector<Orb> orbs_;
    std::vector<Spark> sparks_;
    std::vector<float> sky_;  // skyline building heights per small column
    double lastT_ = -1;
    float scroll_ = 0, boost_ = 0, toneAvg_ = 0.5f;

    float speed() const { return w_ * 0.42f; }  // px per second (constant: obstacles are timed with it)

public:
    void resize(int w, int h) override {
        w_ = w; h_ = h; u_ = h / 1080.f;
        small_.resize((w + 1) / 2, (h + 1) / 2);
        n_ = NoiseTex::make(256, 4, 1301);
        sky_.assign(512, 0.f);
        for (auto& s : sky_) s = frand(0.04f, 0.16f);
        obs_.clear(); orbs_.clear(); sparks_.clear();
    }

    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        const float fdt = float(dt), ft = float(t);
        const float runX = w_ * 0.22f, ground = h_ * 0.8f, sp = speed();
        if (v.primary && dt > 0) {
            scroll_ += sp * fdt;
            if (drop_now(a, t, dt)) boost_ = 1.f;
            boost_ *= std::pow(0.7f, fdt);
            const double lead = (w_ * 1.08 - runX) / sp;
            plan_.plan(a, t, lead, [&](double T, float s, float len, float tone, double) {
                if (!obs_.empty() && T - obs_.back().T < std::max(0.32, plan_.period * 0.9)) return;  // keep it runnable
                // brighter than usual for this song = bar to slide under, deeper = block, held bass = gap
                Type ty = len > 0.35f ? Gap : tone > toneAvg_ + 0.06f ? Bar : Block;
                toneAvg_ += (tone - toneAvg_) * 0.15f;
                if (!obs_.empty()) orbs_.push_back({(obs_.back().T + T) * 0.5, false});
                obs_.push_back({T, ty, std::clamp(len, 0.25f, 0.8f), false});
                (void)s;
            });
            for (auto& o : obs_)
                if (!o.cleared && t >= o.T + (o.type == Gap ? o.len : 0.0)) {
                    o.cleared = true;
                    for (int i = 0; i < 14; ++i)
                        sparks_.push_back({runX, ground, frand(-1, 1) * h_ * 0.3f, -frand(0.1f, 0.5f) * h_, 1.f, pal(0.15f + frand(0, 0.2f))});
                }
            for (auto& o : orbs_)
                if (!o.got && t >= o.T) {
                    o.got = true;
                    for (int i = 0; i < 10; ++i)
                        sparks_.push_back({runX, ground - h_ * 0.08f, frand(-1, 1) * h_ * 0.4f, frand(-1, 1) * h_ * 0.4f, 1.f, pal(0.55f)});
                }
            obs_.erase(std::remove_if(obs_.begin(), obs_.end(), [&](const Obs& o) { return runX + (o.T + o.len - t) * sp < -w_ * 0.1f; }), obs_.end());
            orbs_.erase(std::remove_if(orbs_.begin(), orbs_.end(), [&](const Orb& o) { return o.T < t - 2; }), orbs_.end());
            for (auto& s : sparks_) { s.vy += h_ * 0.8f * fdt; s.x += s.vx * fdt; s.y += s.vy * fdt; s.life -= fdt * 1.6f; }
            sparks_.erase(std::remove_if(sparks_.begin(), sparks_.end(), [](const Spark& s) { return s.life <= 0; }), sparks_.end());
            lastT_ = t;
        }
        // --- background: night sky, skyline whose buildings follow the spectrum, scrolling neon floor
        const int W = small_.w, H = small_.h;
        const float gy = ground * 0.5f, sc = scroll_ * 0.5f;
        const Rgb neon = pal(0.5f), city = pal(0.75f);
        parallel_rows(H, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &small_.px[size_t(y) * W];
                const float vy = float(y) / H;
                for (int x = 0; x < W; ++x) {
                    Rgb col = mix(Rgb{3, 2, 12}, Rgb{24, 10, 36} + city * 0.06f, vy / 0.8f);
                    col = col + Rgb{200, 200, 240} * star_field(x + sc * 0.02f, float(y), 6.f, 0.04f) * (1.f - vy);
                    // far skyline, slow parallax; each building rises with "its" band
                    float fx = x + sc * 0.15f;
                    int bi = int(fx / (H * 0.06f));
                    float bh = sky_[size_t(bi & 511)] * (0.6f + 0.7f * band_lin(a, float(bi % 24) / 23.f));
                    float top = gy - bh * H;
                    if (y > top && y < gy) {
                        col = Rgb{8, 5, 14} + city * 0.025f;
                        bool win = (int(fx / 3.f) % 3 == 0) && (int(y / 4.f) % 3 == 0) && hash2(int(fx / 3.f), int(y / 4.f)) > 0.6f;
                        if (win) col = col + city * 0.5f;
                        if (y - top < 1.2f) col = col + city * (0.25f + 0.5f * a.bass);
                    }
                    // nearer hills
                    float hill = gy - H * (0.05f + 0.06f * n_.at((x + sc * 0.4f) * 0.4f, 7.f));
                    if (y > hill && y < gy) col = Rgb{6, 4, 10};
                    if (y >= gy) {  // floor: neon edge, scrolling markers, fading grid
                        float d = (y - gy) / (H - gy);
                        col = Rgb{5, 4, 10} * (1.f - d * 0.5f);
                        if (y - gy < 1.5f) col = col + neon * (1.2f + 0.8f * a.beat_env);
                        float mk = std::fmod(x + sc, H * 0.12f);
                        if (mk < 1.2f) col = col + neon * (0.35f * (1.f - d));
                        if (std::fmod(y - gy, H * 0.04f) < 1.f) col = col + neon * (0.15f * (1.f - d));
                    }
                    out[x] = pack(col);
                }
            }
        });
        upscale2(small_, c);
        // --- obstacles (positioned by their hit time) and orbs
        const float depthShift = v.shift(0.f);
        for (const auto& o : obs_) {
            float x = runX + float(o.T - t) * sp + depthShift;
            Rgb col = pal(o.type == Bar ? 0.85f : o.type == Gap ? 0.6f : 0.05f);
            if (o.type == Block) {
                float bw = w_ * 0.04f, bh = h_ * 0.08f;
                c.fill_rect(int(x - bw / 2), int(ground - bh), int(x + bw / 2), int(ground), col * 0.35f);
                c.line(x - bw / 2, ground - bh, x + bw / 2, ground - bh, 2.f * u_, col);
                c.line(x - bw / 2, ground - bh, x - bw / 2, ground, 2.f * u_, col);
                c.line(x + bw / 2, ground - bh, x + bw / 2, ground, 2.f * u_, col);
            } else if (o.type == Bar) {
                // laser gate: two posts, a glowing beam at head height
                float by = ground - h_ * 0.13f, hw = w_ * 0.035f;
                c.line(x - hw, ground, x - hw, by - h_ * 0.02f, 3.f * u_, Rgb{90, 90, 110});
                c.line(x + hw, ground, x + hw, by - h_ * 0.02f, 3.f * u_, Rgb{90, 90, 110});
                c.line(x - hw, by, x + hw, by, 10.f * u_, col * 0.35f);
                c.line(x - hw, by, x + hw, by, 3.f * u_, col * 1.4f + Rgb{80, 80, 80});
                c.splat(x - hw, by, 6.f * u_, col);
                c.splat(x + hw, by, 6.f * u_, col);
            } else {
                float gw = o.len * sp;
                c.fill_rect(int(x), int(ground - 1), int(x + gw), h_, Rgb{0, 0, 0});
                c.line(x, ground, x, ground + h_ * 0.05f, 2.f * u_, col);
                c.line(x + gw, ground, x + gw, ground + h_ * 0.05f, 2.f * u_, col);
            }
        }
        for (const auto& o : orbs_) {
            if (o.got) continue;
            float x = runX + float(o.T - t) * sp + depthShift, y = ground - h_ * 0.12f + std::sin(ft * 4.f + float(o.T)) * 4.f * u_;
            c.splat(x, y, h_ * 0.02f, pal(0.55f) * 0.5f);
            c.splat(x, y, h_ * 0.007f, Rgb{255, 255, 255} * 0.8f);
        }
        // --- the runner: jump / slide decided by the obstacle at hand
        const float period = plan_.period;
        float lift = 0, crouch = 0;
        for (const auto& o : obs_) {
            if (o.type == Bar) {
                float k = float(std::fabs(t - o.T));
                crouch = std::max(crouch, 1.f - smoothstep(0.12f, 0.24f, k));
            } else {
                float dur = o.type == Gap ? o.len + 0.36f : std::clamp(period * 0.85f, 0.32f, 0.6f);
                double s0 = o.type == Gap ? o.T - 0.18 : o.T - dur * 0.5;
                float u = float((t - s0) / dur);
                if (u > 0 && u < 1) lift = std::max(lift, 4.f * u * (1 - u) * h_ * (o.type == Gap ? 0.17f : 0.14f));
            }
        }
        const float stepPhase = ft / std::max(0.2f, period) * kTau;  // two steps per beat
        auto drawRunner = [&](float ox, float alpha) {
            const Rgb rc = pal(0.15f) * alpha + Rgb{255, 255, 255} * (0.3f * alpha);
            const float bodyH = h_ * 0.19f * (1.f - 0.5f * crouch);
            const float footY = ground - lift, hipY = footY - bodyH * 0.45f, neckY = footY - bodyH * 0.85f;
            const float lean = 0.15f + 0.25f * crouch;
            const float hx = runX + ox, nx = hx + bodyH * lean;
            const float lw = 3.4f * u_;
            c.line(hx, hipY, nx, neckY, lw, rc);
            c.circle(nx + bodyH * 0.05f, neckY - bodyH * 0.1f, bodyH * 0.09f, lw, rc);
            c.splat(nx + bodyH * 0.05f, neckY - bodyH * 0.1f, bodyH * 0.25f, rc * 0.15f);
            const bool air = lift > 1.f;
            for (int s = -1; s <= 1; s += 2) {
                float ph = stepPhase + (s > 0 ? 0.f : kTau * 0.5f);
                float swing = air ? 0.5f * s : std::sin(ph) * 0.8f;
                float kx = hx + std::sin(swing) * bodyH * 0.25f, ky = hipY + std::cos(swing) * bodyH * 0.25f;
                float fx = kx + std::sin(swing - (air ? 1.2f : 0.6f + 0.6f * std::max(0.f, std::cos(ph)))) * bodyH * 0.25f;
                float fy = std::min(footY, ky + bodyH * 0.25f);
                c.line(hx, hipY, kx, ky, lw, rc);
                c.line(kx, ky, fx, fy, lw, rc);
                float as = air ? -1.2f * s : -std::sin(ph) * 0.9f;
                float ex = nx + std::sin(as) * bodyH * 0.2f, ey = neckY + bodyH * 0.06f + std::cos(as) * bodyH * 0.2f;
                c.line(nx, neckY + bodyH * 0.06f, ex, ey, lw * 0.9f, rc);
                c.line(ex, ey, ex + bodyH * 0.15f, ey - bodyH * 0.05f, lw * 0.9f, rc);
            }
        };
        if (boost_ > 0.05f)
            for (int k = 4; k >= 1; --k) drawRunner(-k * w_ * 0.012f, boost_ * (0.5f - k * 0.1f));
        drawRunner(depthShift * 0.f, 1.f);
        for (const auto& s : sparks_) c.splat(s.x, s.y, 2.5f * u_, s.c * s.life);
    }
};

}  // namespace

std::unique_ptr<Effect> make_djbooth() { return std::make_unique<DjBooth>(); }
std::unique_ptr<Effect> make_neoncity() { return std::make_unique<NeonCity>(); }
std::unique_ptr<Effect> make_pulsar() { return std::make_unique<Pulsar>(); }
std::unique_ptr<Effect> make_rhythmrun() { return std::make_unique<RhythmRun>(); }

}  // namespace visualtv::viz::fx
