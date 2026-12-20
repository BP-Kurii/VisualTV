// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Software canvas for the music visualizations (BGRA 32-bit, little endian = 0xAARRGGBB).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace visualtv::viz {

using Pixel = uint32_t;

struct Rgb {
    float r = 0, g = 0, b = 0;
    Rgb operator*(float f) const { return {r * f, g * f, b * f}; }
    Rgb operator+(const Rgb& o) const { return {r + o.r, g + o.g, b + o.b}; }
};

inline Pixel pack(float r, float g, float b) {
    auto c = [](float v) { return v <= 0 ? 0u : v >= 255 ? 255u : uint32_t(v); };
    return 0xff000000u | (c(r) << 16) | (c(g) << 8) | c(b);
}
inline Pixel pack(const Rgb& c) { return pack(c.r, c.g, c.b); }
inline Rgb unpack(Pixel p) { return {float((p >> 16) & 255), float((p >> 8) & 255), float(p & 255)}; }
Rgb hsv(float h, float s, float v);  // h in [0,1), result 0..255
Rgb parse_hex(const std::string& hex, Rgb fallback);

// Runs fn(y0, y1) over horizontal bands of [0, h) on all CPU cores.
void parallel_rows(int h, const std::function<void(int, int)>& fn);

struct Canvas {
    int w = 0, h = 0;
    std::vector<Pixel> px;

    void resize(int W, int H);
    void clear(Pixel c = 0xff000000u);
    // multiply every channel (trails); per-channel factors allow slow colour drift
    void fade(float fr, float fg, float fb);
    void fade(float f) { fade(f, f, f); }
    void add(int x, int y, const Rgb& c);           // additive, saturating
    void splat(float x, float y, float radius, const Rgb& c);  // soft round dot, additive
    void line(float x0, float y0, float x1, float y1, float radius, const Rgb& c);  // glow line
    void circle(float cx, float cy, float r, float thickness, const Rgb& c);
    void fill_rect(int x0, int y0, int x1, int y1, const Rgb& c, float alpha = 1.f);
    // Filled simple polygon (xy = x0,y0,x1,y1,…). alpha-blended, or additive if `additive`.
    void fill_poly(const float* xy, int n, const Rgb& c, float alpha = 1.f, bool additive = false);
    // Milkdrop-style feedback: new(p) = old(center + R(rot) * (p - center) * zoom) * fade
    void feedback(float zoom, float rot, float fade, float swirl = 0, float wobble = 0, float t = 0);
    Pixel sample(float x, float y) const;  // bilinear, clamped

private:
    std::vector<Pixel> tmp_;
};

inline float smoothstep(float a, float b, float x) {
    float t = x <= a ? 0.f : x >= b ? 1.f : (x - a) / (b - a);
    return t * t * (3 - 2 * t);
}

// Tileable fractal value noise (0..1), sampled with wrap-around.
struct NoiseTex {
    int n = 0;
    std::vector<float> v;
    static NoiseTex make(int size, int octaves, uint32_t seed);
    float at(float x, float y) const;  // x,y in texels, wraps
};

// 256-entry colour ramp used by the effects.
struct Palette {
    Rgb lut[256];
    const Rgb& at(int i) const { return lut[i & 255]; }
    Rgb operator()(float t) const;  // t wraps around [0,1)
    // schemes: see palette_names()
    static Palette make(const std::string& scheme, const Rgb& accent1, const Rgb& accent2);
    static Palette lerp(const Palette& a, const Palette& b, float k);
    static Palette from_colors(const std::vector<Rgb>& stops);  // cyclic gradient through the colours
};

// All colour schemes (the engine also accepts "random": a new scheme every 10–30 s).
const std::vector<std::string>& palette_names();

}  // namespace visualtv::viz
