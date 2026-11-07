// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// C++ convenience layer for LG Cast plugins (header-only, compiled into the plugin).
// Everything here only uses the C interface in lgcast_plugin.h, so plugins built with it keep working
// with newer LG Cast versions and don't depend on LG Cast's own C++ classes or compiler.
//
// A visualization plugin in short:
//
//   #include "lgcast_sdk.hpp"
//   class Rings {
//   public:
//       void resize(int w, int h) { w_ = w; h_ = h; }
//       void render(lgsdk::Canvas& c, const LgAnalysis& a, const lgsdk::Palette& pal, double t, double dt,
//                   const lgsdk::View& v) {
//           c.fade(0.9f);
//           if (a.beat) c.circle(w_ / 2.f + v.shift(0), h_ / 2.f, h_ * 0.3f, 3, pal(float(t) * 0.1f));
//       }
//   private:
//       int w_ = 0, h_ = 0;
//   };
//   static const LgVisualization kRings = lgsdk::visualization<Rings>("rings", "Ringe", "Ein Ring pro Beat");
//   static const LgExtension kExt[] = {lgsdk::extension(LG_EXT_VISUALIZATION, &kRings)};
//   LGSDK_PLUGIN(lgsdk::plugin_info("de.example.rings", "Ringe", kExt).version("1.0").author("Ich"))
#pragma once
#include "lgcast_plugin.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>

namespace lgsdk {

// size of the host table at API level 1 – everything a plugin with min_api = 1 may use
constexpr size_t kHostSizeV1 = offsetof(LgHost, get_param) + sizeof(void*);

inline const LgHost*& host() {
    static const LgHost* h = nullptr;
    return h;
}

constexpr float kTau = 6.2831853f;

struct Rgb {
    float r = 0, g = 0, b = 0;
    Rgb() = default;
    Rgb(float r_, float g_, float b_) : r(r_), g(g_), b(b_) {}
    Rgb(const LgRgb& c) : r(c.r), g(c.g), b(c.b) {}
    operator LgRgb() const { return LgRgb{r, g, b}; }
    Rgb operator*(float f) const { return {r * f, g * f, b * f}; }
    Rgb operator+(const Rgb& o) const { return {r + o.r, g + o.g, b + o.b}; }
};
inline Rgb mix(const Rgb& a, const Rgb& b, float k) { return a * (1 - k) + b * k; }

inline uint32_t pack(const Rgb& c) {
    auto q = [](float v) { return v <= 0 ? 0u : v >= 255 ? 255u : uint32_t(v); };
    return 0xff000000u | (q(c.r) << 16) | (q(c.g) << 8) | q(c.b);
}
inline Rgb unpack(uint32_t p) { return {float((p >> 16) & 255), float((p >> 8) & 255), float(p & 255)}; }

// The colour ramp LG Cast hands to visualizations (the user's colour scheme).
class Palette {
public:
    explicit Palette(const LgPalette* p) : p_(p) {}
    Rgb operator()(float t) const {  // t wraps around [0, 1)
        t = t - std::floor(t);
        const float f = t * 255.f;
        const int i = int(f);
        const float k = f - i;
        return Rgb(p_->lut[i & 255]) * (1 - k) + Rgb(p_->lut[(i + 1) & 255]) * k;
    }
    Rgb at(int i) const { return p_->lut[i & 255]; }

private:
    const LgPalette* p_;
};

struct View {
    LgView v;
    float shift(float depth) const { return v.eye * v.sep * 0.5f * depth; }  // -1 in front … +1 behind
    bool primary() const { return v.primary != 0; }
    float fdt() const { return v.fdt; }
    int index() const { return v.index; }
};

// Drawing on the frame (forwards to LG Cast's renderer; the pixels are also directly accessible).
class Canvas {
public:
    explicit Canvas(LgCanvas* c) : c_(c), w(c->w), h(c->h), px(c->px) {}
    void clear(uint32_t argb = 0xff000000u) { host()->clear(c_, argb); }
    void fade(float f) { host()->fade(c_, f, f, f); }
    void fade(float r, float g, float b) { host()->fade(c_, r, g, b); }
    void splat(float x, float y, float radius, const Rgb& col) { host()->splat(c_, x, y, radius, col); }
    void line(float x0, float y0, float x1, float y1, float radius, const Rgb& col) { host()->line(c_, x0, y0, x1, y1, radius, col); }
    void circle(float cx, float cy, float r, float thickness, const Rgb& col) { host()->circle(c_, cx, cy, r, thickness, col); }
    void fill_rect(int x0, int y0, int x1, int y1, const Rgb& col, float alpha = 1.f) { host()->fill_rect(c_, x0, y0, x1, y1, col, alpha); }
    void fill_poly(const float* xy, int n, const Rgb& col, float alpha = 1.f, bool additive = false) {
        host()->fill_poly(c_, xy, n, col, alpha, additive ? 1 : 0);
    }
    void feedback(float zoom, float rot, float fade, float swirl = 0, float wobble = 0, float t = 0) {
        host()->feedback(c_, zoom, rot, fade, swirl, wobble, t);
    }
    uint32_t sample(float x, float y) const { return host()->sample(c_, x, y); }
    // fn(y0, y1) over bands of rows on all cores
    template <class F> void parallel_rows(F&& fn) {
        host()->parallel_rows(h, [](void* ctx, int y0, int y1) { (*static_cast<F*>(ctx))(y0, y1); }, &fn);
    }
    LgCanvas* raw() { return c_; }

private:
    LgCanvas* c_;

public:
    const int w, h;
    uint32_t* const px;
};

// --- small helpers ------------------------------------------------------------------------------
inline std::mt19937& rng() {
    static thread_local std::mt19937 r{std::random_device{}()};
    return r;
}
inline float frand(float a = 0, float b = 1) { return std::uniform_real_distribution<float>(a, b)(rng()); }
inline float smoothstep(float a, float b, float x) {
    const float t = x <= a ? 0.f : x >= b ? 1.f : (x - a) / (b - a);
    return t * t * (3 - 2 * t);
}
// spectrum lookup: x 0 (bass) … 1 (treble), interpolated
inline float band_lin(const LgAnalysis& a, float x) {
    const float f = std::fmin(std::fmax(x, 0.f), 1.f) * (LG_BANDS - 1);
    const int i = int(f);
    const float k = f - i;
    return a.bands[i] * (1 - k) + a.bands[std::min(i + 1, LG_BANDS - 1)] * k;
}
// mirrored: bass at both ends, treble in the middle (x wraps)
inline float band_at(const LgAnalysis& a, float x) {
    x = x - std::floor(x);
    return band_lin(a, x < 0.5f ? x * 2 : (1 - x) * 2);
}
// a setting of one of this plugin's extensions (see LgParam)
inline float param(const char* plugin_id, const char* extension_id, const char* param_id) {
    const LgHost* h = host();
    if (!h || h->struct_size < kHostSizeV1 || !h->get_param) return 0.f;
    return h->get_param(plugin_id, extension_id, param_id);
}

// --- descriptors ------------------------------------------------------------------------------
// T needs: resize(int, int) and render(Canvas&, const LgAnalysis&, const Palette&, double t, double dt, const View&)
template <class T>
LgVisualization visualization(const char* id, const char* name, const char* description) {
    LgVisualization d{};
    d.h = LgExtHeader{sizeof(LgVisualization), id, name, description};
    d.create = []() -> void* { return new T(); };
    d.destroy = [](void* self) { delete static_cast<T*>(self); };
    d.resize = [](void* self, int w, int h) { static_cast<T*>(self)->resize(w, h); };
    d.render = [](void* self, LgCanvas* c, const LgAnalysis* a, const LgPalette* p, double t, double dt, const LgView* v) {
        Canvas cv(c);
        static_cast<T*>(self)->render(cv, *a, Palette(p), t, dt, View{*v});
    };
    return d;
}

inline LgExtHeader header(size_t size, const char* id, const char* name, const char* description) {
    return LgExtHeader{uint32_t(size), id, name, description};
}

inline LgParam slider(const char* id, const char* label, float min, float max, float def, float step = 0,
                      const char* unit = nullptr, int decimals = 2, uint32_t flags = 0, const char* description = nullptr) {
    return LgParam{sizeof(LgParam), id, label, description, LG_PARAM_SLIDER, min, max, step, def, unit, nullptr, flags, decimals};
}
inline LgParam toggle(const char* id, const char* label, bool def, uint32_t flags = 0, const char* description = nullptr) {
    return LgParam{sizeof(LgParam), id, label, description, LG_PARAM_SWITCH, 0, 1, 1, def ? 1.f : 0.f, nullptr, nullptr, flags, 0};
}
inline LgParam choice(const char* id, const char* label, const char* choices, int def, uint32_t flags = 0,
                      const char* description = nullptr) {
    return LgParam{sizeof(LgParam), id, label, description, LG_PARAM_CHOICE, 0, 0, 1, float(def), nullptr, choices, flags, 0};
}

inline LgExtension extension(uint32_t type, const void* desc, bool default_enabled = true) {
    return LgExtension{type, default_enabled ? 1u : 0u, desc, 0, nullptr};
}
// with settings: static const LgParam kParams[] = {slider(...), toggle(...)}; extension(type, &desc, kParams)
template <size_t N>
LgExtension extension(uint32_t type, const void* desc, const LgParam (&params)[N], bool default_enabled = true) {
    return LgExtension{type, default_enabled ? 1u : 0u, desc, uint32_t(N), params};
}

// Plugin description with optional fields set by chaining: plugin_info(...).version("1.0").author("…")
struct PluginInfo : LgPluginInfo {
    template <size_t N>
    PluginInfo(const char* id_, const char* name_, const LgExtension (&ext)[N]) : LgPluginInfo{} {
        struct_size = sizeof(LgPluginInfo);
        api_version = LGCAST_PLUGIN_API;
        min_api = 1;
        id = id_;
        name = name_;
        n_extensions = uint32_t(N);
        extensions = ext;
    }
    PluginInfo& version(const char* s) { LgPluginInfo::version = s; return *this; }
    PluginInfo& author(const char* s) { LgPluginInfo::author = s; return *this; }
    PluginInfo& email(const char* s) { LgPluginInfo::email = s; return *this; }
    PluginInfo& website(const char* s) { LgPluginInfo::website = s; return *this; }
    PluginInfo& released(const char* s) { release_date = s; return *this; }
    PluginInfo& about(const char* s) { description = s; return *this; }
    PluginInfo& license_(const char* s) { license = s; return *this; }
};
template <size_t N>
PluginInfo plugin_info(const char* id, const char* name, const LgExtension (&ext)[N]) { return PluginInfo(id, name, ext); }

}  // namespace lgsdk

// Defines the entry point. `expr` builds the LgPluginInfo (e.g. with lgsdk::plugin_info(...)).
#define LGSDK_PLUGIN(expr)                                                                         \
    extern "C" LGCAST_PLUGIN_EXPORT const LgPluginInfo* lgcast_plugin_init(const LgHost* host) { \
        lgsdk::host() = host;                                                                      \
        if (!host || host->struct_size < lgsdk::kHostSizeV1) return nullptr;                           \
        static const LgPluginInfo info = (expr);                                                   \
        return &info;                                                                              \
    }
