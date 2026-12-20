// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Visualizations from plugins (sdk/visualtv_plugin.h): the host side of the C interface. The canvas
// functions of the host table forward to Canvas, and every enabled VT_EXT_VISUALIZATION becomes an
// EffectInfo next to the built-in effects.
#include "viz/plugin_effects.hpp"

#include "plugins.hpp"
#include "viz/fxutil.hpp"

#include <cstring>
#include <mutex>
#include <set>

namespace visualtv::viz {

namespace {

static_assert(sizeof(VtRgb) == sizeof(Rgb), "VtRgb must match Rgb");
static_assert(sizeof(VtPalette) == sizeof(Palette), "VtPalette must match Palette");

Canvas& cv(VtCanvas* c) { return *static_cast<Canvas*>(c->impl); }
Rgb rgb(VtRgb c) { return {c.r, c.g, c.b}; }

void h_clear(VtCanvas* c, uint32_t argb) { cv(c).clear(argb); }
void h_fade(VtCanvas* c, float r, float g, float b) { cv(c).fade(r, g, b); }
void h_splat(VtCanvas* c, float x, float y, float r, VtRgb col) { cv(c).splat(x, y, r, rgb(col)); }
void h_line(VtCanvas* c, float x0, float y0, float x1, float y1, float r, VtRgb col) { cv(c).line(x0, y0, x1, y1, r, rgb(col)); }
void h_circle(VtCanvas* c, float cx, float cy, float r, float th, VtRgb col) { cv(c).circle(cx, cy, r, th, rgb(col)); }
void h_rect(VtCanvas* c, int x0, int y0, int x1, int y1, VtRgb col, float a) { cv(c).fill_rect(x0, y0, x1, y1, rgb(col), a); }
void h_poly(VtCanvas* c, const float* xy, int n, VtRgb col, float a, int add) { cv(c).fill_poly(xy, n, rgb(col), a, add != 0); }
void h_feedback(VtCanvas* c, float z, float r, float f, float s, float w, float t) { cv(c).feedback(z, r, f, s, w, t); }
uint32_t h_sample(const VtCanvas* c, float x, float y) { return static_cast<const Canvas*>(c->impl)->sample(x, y); }
void h_rows(int h, void (*fn)(void*, int, int), void* ctx) {
    parallel_rows(h, [fn, ctx](int y0, int y1) { fn(ctx, y0, y1); });
}

void fill(VtAnalysis& o, const Analysis& a, double t, double dt) {
    o.struct_size = sizeof(VtAnalysis);
    std::memcpy(o.bands, a.bands, sizeof o.bands);
    std::memcpy(o.wave_l, a.wave_l, sizeof o.wave_l);
    std::memcpy(o.wave_r, a.wave_r, sizeof o.wave_r);
    o.bass = a.bass; o.mid = a.mid; o.treble = a.treble; o.level = a.level;
    o.beat = a.beat; o.beat_strength = a.beat_strength; o.beat_env = a.beat_env;
    o.time = a.time;
    o.lookahead = a.lookahead; o.lookahead_s = a.lookahead_s;
    o.upcoming_n = std::min(a.upcoming_n, VT_UPCOMING);
    for (int i = 0; i < o.upcoming_n; ++i) { o.upcoming_t[i] = a.upcoming_t[i]; o.upcoming_s[i] = a.upcoming_s[i]; }
    o.energy = a.energy; o.tension = a.tension; o.next_drop = a.next_drop; o.section = a.section;
    o.accent = a.accent; o.accent_strength = a.accent_strength;
    o.drop = fx::drop_now(a, t, dt) ? 1 : 0;
}

class PluginEffect : public Effect {
public:
    explicit PluginEffect(const VtVisualization* d) : d_(d), self_(d->create ? d->create() : nullptr) {}
    ~PluginEffect() override { if (d_->destroy) d_->destroy(self_); }
    void resize(int w, int h) override { if (d_->resize) d_->resize(self_, w, h); }
    void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) override {
        if (!d_->render) return;
        VtCanvas lc{c.px.data(), c.w, c.h, &c};
        fill(an_, a, t, dt);
        const VtView lv{v.eye, v.sep, v.primary ? 1 : 0, v.fdt, v.index};
        d_->render(self_, &lc, &an_, reinterpret_cast<const VtPalette*>(&pal), t, dt, &lv);
    }

private:
    const VtVisualization* d_;
    void* self_;
    VtAnalysis an_{};
};

}  // namespace

void install_viz_host() {
    static std::once_flag once;
    std::call_once(once, [] {
        VtHost& h = plugins::host_table();
        h.clear = &h_clear; h.fade = &h_fade; h.splat = &h_splat; h.line = &h_line; h.circle = &h_circle;
        h.fill_rect = &h_rect; h.fill_poly = &h_poly; h.feedback = &h_feedback; h.sample = &h_sample;
        h.parallel_rows = &h_rows;
    });
}

std::vector<EffectInfo> plugin_effects(const std::vector<EffectInfo>& builtin) {
    install_viz_host();
    std::set<std::string> taken;
    for (const auto& e : builtin) taken.insert(e.id);
    std::vector<EffectInfo> out;
    for (const plugins::Extension* x : plugins::active(VT_EXT_VISUALIZATION)) {
        if (!taken.insert(x->id).second) continue;  // a built-in effect (or an earlier plugin) has that id
        const auto* d = static_cast<const VtVisualization*>(x->desc);
        out.push_back({x->id, x->name, x->description, [d] { return std::unique_ptr<Effect>(new PluginEffect(d)); }});
    }
    return out;
}

}  // namespace visualtv::viz
