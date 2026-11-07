// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Diashow – shipped plugin: more slideshow transitions and photo filters.
#include "lgcast_sdk.hpp"

#include <algorithm>
#include <cmath>

using namespace lgsdk;

namespace {

float clamp01(float v) { return v < 0 ? 0.f : v > 1 ? 1.f : v; }

// --- transitions: out[x] = share of the new photo (0 … 1) ---------------------------------------
// a heart grows from the middle (implicit heart curve, edge anti-aliased via f / |grad f|)
float heart_f(float X, float Y) {
    const float q = X * X + Y * Y - 1.f;
    return q * q * q - X * X * Y * Y * Y;  // < 0 inside
}
void heart(int y, int w, int h, float p, float* out) {
    const float s = std::max(p * 2.6f, 1e-3f);           // heart size relative to the picture height
    const float k = 1.1f / (h * 0.5f * s);               // heart units per pixel
    for (int x = 0; x < w; ++x) {
        const float X = (x - w * 0.5f) * k, Y = -(y - h * 0.55f) * k + 0.1f;
        const float f = heart_f(X, Y);
        const float gx = heart_f(X + k, Y) - f, gy = heart_f(X, Y + k) - f;  // per pixel
        const float d = f / std::max(1e-9f, std::sqrt(gx * gx + gy * gy));  // ≈ distance in pixels
        out[x] = clamp01(0.5f - d / 1.5f);
    }
}
// venetian blinds opening
void blinds(int y, int w, int h, float p, float* out) {
    const float band = h / 12.f, f = std::fmod(float(y), band) / band;
    const float k = clamp01((p * 1.3f - f) / 0.15f);
    for (int x = 0; x < w; ++x) out[x] = k;
}
// squares appear in a random order
void checker(int y, int w, int h, float p, float* out) {
    const float cell = h / 9.f;
    const int cy = int(y / cell);
    for (int x = 0; x < w; ++x) {
        const int cx = int(x / cell);
        uint32_t hh = uint32_t(cx) * 374761393u + uint32_t(cy) * 668265263u;
        hh = (hh ^ (hh >> 13)) * 1274126177u;
        const float r = float(hh & 0xffff) / 65535.f;
        out[x] = clamp01((p * 1.4f - r) / 0.25f);
    }
}
// clock hand sweeping around the middle
void clockwipe(int y, int w, int h, float p, float* out) {
    for (int x = 0; x < w; ++x) {
        float a = std::atan2(float(x) - w * 0.5f, -(float(y) - h * 0.5f)) / kTau;  // 0 at 12 o'clock, clockwise
        if (a < 0) a += 1.f;
        out[x] = clamp01((p * 1.08f - a) / 0.03f);
    }
}

const LgSlideTransition kHeart = {header(sizeof(LgSlideTransition), "heart", "Herz", "Das neue Foto wächst als Herz aus der Mitte"), 1.3f, &heart};
const LgSlideTransition kBlinds = {header(sizeof(LgSlideTransition), "blinds", "Jalousie", "Streifen öffnen sich wie eine Jalousie"), 1.1f, &blinds};
const LgSlideTransition kChecker = {header(sizeof(LgSlideTransition), "checker", "Kacheln", "Das neue Foto erscheint Kachel für Kachel"), 1.2f, &checker};
const LgSlideTransition kClock = {header(sizeof(LgSlideTransition), "clock", "Uhr", "Ein Zeiger dreht sich einmal herum"), 1.2f, &clockwipe};

// --- photo filters --------------------------------------------------------------------------------
template <class F> void each(uint32_t* px, int w, int h, F f) {
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint32_t& p = px[size_t(y) * w + x];
            float r = float((p >> 16) & 255), g = float((p >> 8) & 255), b = float(p & 255);
            f(x, y, r, g, b);
            p = pack(Rgb(r, g, b));
        }
}
void bw(uint32_t* px, int w, int h) {
    each(px, w, h, [](int, int, float& r, float& g, float& b) {
        const float l = 0.299f * r + 0.587f * g + 0.114f * b;
        r = g = b = std::min(255.f, (l - 128.f) * 1.08f + 128.f);
    });
}
void sepia(uint32_t* px, int w, int h) {
    each(px, w, h, [](int, int, float& r, float& g, float& b) {
        const float R = r, G = g, B = b;
        r = 0.393f * R + 0.769f * G + 0.189f * B;
        g = 0.349f * R + 0.686f * G + 0.168f * B;
        b = 0.272f * R + 0.534f * G + 0.131f * B;
    });
}
void vignette(uint32_t* px, int w, int h) {
    const float cx = w * 0.5f, cy = h * 0.5f, d = std::sqrt(cx * cx + cy * cy);
    each(px, w, h, [&](int x, int y, float& r, float& g, float& b) {
        const float q = std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) / d;
        const float k = 1.f - 0.6f * smoothstep(0.45f, 1.f, q);
        r *= k; g *= k; b *= k;
    });
}
void warm(uint32_t* px, int w, int h) {
    each(px, w, h, [](int, int, float& r, float& g, float& b) { r = r * 1.08f + 6; g = g * 1.02f + 2; b = b * 0.9f; });
}

const LgPhotoFilter kBw = {header(sizeof(LgPhotoFilter), "bw", "Schwarzweiß", "Alle Fotos schwarzweiß"), &bw};
const LgPhotoFilter kSepia = {header(sizeof(LgPhotoFilter), "sepia", "Sepia", "Alle Fotos in alten Brauntönen"), &sepia};
const LgPhotoFilter kVignette = {header(sizeof(LgPhotoFilter), "vignette", "Vignette", "Dunklere Ränder lenken den Blick in die Mitte"), &vignette};
const LgPhotoFilter kWarm = {header(sizeof(LgPhotoFilter), "warm", "Warme Farben", "Wärmeres, sonnigeres Licht"), &warm};

const LgExtension kExt[] = {
    extension(LG_EXT_SLIDE_TRANSITION, &kHeart), extension(LG_EXT_SLIDE_TRANSITION, &kBlinds),
    extension(LG_EXT_SLIDE_TRANSITION, &kChecker), extension(LG_EXT_SLIDE_TRANSITION, &kClock),
    extension(LG_EXT_PHOTO_FILTER, &kBw, false), extension(LG_EXT_PHOTO_FILTER, &kSepia, false),
    extension(LG_EXT_PHOTO_FILTER, &kVignette, false), extension(LG_EXT_PHOTO_FILTER, &kWarm, false),
};

}  // namespace

LGSDK_PLUGIN(plugin_info("de.lgcast.diashow", "Diashow-Extras", kExt)
                 .version("1.0")
                 .author("Patrick Baumgartner")
                 .released("2026-11-07")
                 .about("Vier weitere Übergänge für Diashows (Herz, Jalousie, Kacheln, Uhr) und Fotofilter "
                        "(Schwarzweiß, Sepia, Vignette, warme Farben – ausgeschaltet, bis man sie einschaltet)")
                 .license_("Apache-2.0"))
