// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "viz/engine.hpp"

#include "songinfo.hpp"
#include "util.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <random>
#include <thread>

namespace visualtv::viz {

uint32_t stable_hash(const std::string& s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

const std::vector<DropStyleInfo>& drop_styles() {
    // built on first use (after i18n::init), so the texts are in the chosen language
    auto style = [](const char* id, bool on) {
        const std::string k = std::string("vizfx.drop.") + id;
        return DropStyleInfo{id, i18n::tr((k + ".name").c_str()), i18n::tr((k + ".desc").c_str()), on};
    };
    static const std::vector<DropStyleInfo> list = {
        style("darkflash", true), style("switch", true), style("shockwave", true),
        style("palette", true),   style("desaturate", true), style("strobe", false),
    };
    return list;
}

Engine::Engine(const EngineSettings& s)
    : s_(s), rng_(s.seed), pal_rng_(s.seed ^ 0x9e3779b9u), drop_rng_(s.seed ^ 0x5bd1e995u) {
    s_.pool.erase(std::remove_if(s_.pool.begin(), s_.pool.end(), [](const std::string& id) { return !find_effect(id); }),
                  s_.pool.end());
    if (s_.pool.empty())
        for (auto& e : effects()) s_.pool.push_back(e.id);
    if (!find_effect(s_.preset)) s_.preset = effects().front().id;
    set_palette(s_.palette, s_.accent1, s_.accent2);
    stereo_ = s_.stereo == "tab" || s_.stereo == "sbs";
    rw_ = s_.width;
    rh_ = s_.height;
    if (stereo_) {
        // each eye is rendered as a normal 16:9 picture (max. 1280×720) and squeezed into its half
        rh_ = std::min(s_.height, 720) & ~1;
        rw_ = (rh_ * 16 / 9) & ~1;
        out_.resize(s_.width, s_.height);
    } else if (rh_ > 1080) {
        rw_ = (s_.width / 2) & ~1;
        rh_ = (s_.height / 2) & ~1;
        big_.resize(s_.width, s_.height);
    }
    ew_ = rw_;
    eh_ = rh_;
    eyeOut_[0].resize(rw_, rh_);
    if (stereo_) eyeOut_[1].resize(rw_, rh_);
    post_[0].resize(rw_, rh_);
    if (stereo_) post_[1].resize(rw_, rh_);
    start(cur_, s_.mode == "fixed" ? s_.preset : pick(""));
}

void Engine::set_palette(const std::string& scheme, const Rgb& a1, const Rgb& a2) {
    s_.palette = scheme;
    s_.accent1 = a1;
    s_.accent2 = a2;
    pal_random_ = scheme == "random";
    if (scheme == "cover") {  // album colours come per song; until then the theme colours
        pal_name_ = "theme";
        coverTrack_ = -1;
    } else if (pal_random_) {
        pal_name_ = pick_palette("");
        pal_next_ = -1;  // first change is scheduled on the next frame
        pal_fade_ = -1e9;
    } else {
        pal_name_ = scheme;
    }
    pal_ = pal_to_ = Palette::make(pal_name_, a1, a2);
    pal_fade_ = -1e9;
}

std::string Engine::pick_palette(const std::string& avoid) {
    std::vector<std::string> c;
    for (auto& n : palette_names())
        if (n != avoid) c.push_back(n);
    return c[std::uniform_int_distribution<size_t>(0, c.size() - 1)(pal_rng_)];
}

void Engine::update_palette(double t) {
    update_cover_palette(t);
    if (pal_random_ && pal_next_ < 0) pal_next_ = t + std::uniform_real_distribution<double>(10, 30)(pal_rng_);
    if (pal_random_ && t >= pal_next_) {
        pal_from_ = pal_;  // fade from whatever is on screen right now
        pal_name_ = pick_palette(pal_name_);
        pal_to_ = Palette::make(pal_name_, s_.accent1, s_.accent2);
        pal_fade_ = t;
        pal_next_ = t + std::uniform_real_distribution<double>(10, 30)(pal_rng_);
    }
    double k = (t - pal_fade_) / kPalFade;
    if (k < 1.0) {
        float e = float(k * k * (3 - 2 * k));
        pal_ = Palette::lerp(pal_from_, pal_to_, e);
    } else {
        pal_ = pal_to_;
    }
}

std::string Engine::pick(const std::string& avoid) {
    std::vector<std::string> c;
    for (auto& id : s_.pool)
        if (id != avoid) c.push_back(id);
    if (c.empty()) return s_.pool.front();
    return c[std::uniform_int_distribution<size_t>(0, c.size() - 1)(rng_)];
}

void Engine::start(Slot& s, const std::string& id) {
    s.id = id;
    const EffectInfo* info = find_effect(id);  // a plugin effect may have been switched off meanwhile
    s.fx = (info ? info : &effects().front())->create();
    s.canvas[0].resize(ew_, eh_);
    if (stereo_) s.canvas[1].resize(ew_, eh_);
    s.fx->resize(ew_, eh_);
}

void Engine::set_render_scale(float k) {
    k = std::clamp(k, 0.4f, 1.f);
    const int w = std::max(160, int(rw_ * k) & ~1), h = std::max(90, int(rh_ * k) & ~1);
    if (slides_ || (w == ew_ && h == eh_)) return;  // (photos: cheap anyway)
    ew_ = w;
    eh_ = h;
    for (int i = 0; i < (stereo_ ? 2 : 1); ++i) {
        eyeOut_[i].resize(w, h);
        if (w != rw_ || h != rh_) scaled_[i].resize(rw_, rh_);
    }
    for (Slot* s : {&cur_, &prev_}) {
        if (!s->fx) continue;
        for (int i = 0; i < (stereo_ ? 2 : 1); ++i) s->canvas[i].resize(w, h);
        s->fx->resize(w, h);
    }
}

const Canvas& Engine::enlarge(const Canvas& src, int index) {
    if (src.w == rw_ && src.h == rh_) return src;
    Canvas& dst = scaled_[index];
    const float sx = float(src.w) / rw_, sy = float(src.h) / rh_;
    parallel_rows(rh_, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            Pixel* out = &dst.px[size_t(y) * rw_];
            const float fy = (y + 0.5f) * sy - 0.5f;
            for (int x = 0; x < rw_; ++x) out[x] = src.sample((x + 0.5f) * sx - 0.5f, fy);
        }
    });
    return dst;
}

Analysis Engine::shape(const Analysis& in) const {
    Analysis a = in;
    const float e = std::clamp(in.energy, 0.f, 1.f);
    // calm parts look calm: lower levels, and only clear beats count (hi-hats and voices are no beats there)
    const float k = 0.5f + 0.5f * e;
    for (float& b : a.bands) b *= k;
    a.bass *= k; a.mid *= k; a.treble *= k;
    const float need = 0.55f * (1.f - e);
    if (a.beat && a.beat_strength < need) { a.beat = false; a.beat_env *= 0.3f; }
    a.beat_strength *= 0.5f + 0.5f * e;
    a.beat_env *= 0.4f + 0.6f * e;
    int n = 0;
    for (int i = 0; i < in.upcoming_n; ++i) {
        if (in.upcoming_s[i] < need) continue;
        a.upcoming_t[n] = in.upcoming_t[i];
        a.upcoming_s[n] = in.upcoming_s[i] * (0.5f + 0.5f * e);
        a.upcoming_len[n] = in.upcoming_len[i];
        a.upcoming_tone[n] = in.upcoming_tone[i];
        ++n;
    }
    a.upcoming_n = n;
    // a single hit in a calm part: a full beat for the effects
    if (in.accent) {
        a.beat = true;
        a.beat_strength = std::max(in.accent_strength, 0.7f);
        a.beat_env = 1.f;
    }
    return a;
}

const Canvas& Engine::render(const Analysis& raw, double t, double dt) {
    Analysis a = shape(raw);
    // dance style + tempo of the song playing now (when its background analysis is done)
    now_ = t;
    {  // radio titles announced by the stream (ICY): a track each, from the moment they are heard
        std::lock_guard<std::mutex> lk(liveMu_);
        for (const auto& [title, delay] : livePending_) {
            const auto [artist, song] = split_artist_title(title);
            add_track(t + delay, "", 0, song);
            tracks_.back().artist = artist;
            launch_track(tracks_.back());
        }
        livePending_.clear();
    }
    // live sources: -2 (no file to analyse) unless the song's genre is known (radio title looked up online)
    for (const auto& tr : tracks_) {
        if (tr.start > t) continue;
        const bool liveTrack = !tr.display.empty();
        if (liveTrack) { a.dance_style = -2; a.song_bpm = 0; }
        if (tr.style.valid() && tr.style.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            if (const auto& st = tr.style.get()) { a.dance_style = int(st->style); a.song_bpm = st->bpm; }
            else if (!liveTrack) { a.dance_style = -1; a.song_bpm = 0; }
        }
    }
    // calibration aid (demo videos, tuning the dance floor): VISUALTV_DANCE_STYLE=<number> forces a dance style
    static const int forcedStyle = [] { const char* e = std::getenv("VISUALTV_DANCE_STYLE"); return e && *e ? std::atoi(e) : -1; }();
    if (forcedStyle >= 0 && forcedStyle < kDanceStyles) a.dance_style = forcedStyle;
    if (started_ < 0) {
        started_ = t;
        switched_at_ = t;
    }
    if (!slides_ && s_.mode == "cycle" && s_.pool.size() > 1 && t - switched_at_ >= s_.cycle_seconds) {
        std::swap(prev_, cur_);
        start(cur_, pick(prev_.id));
        switched_at_ = t;
        fade_start_ = t;
    }
    update_palette(t);
    update_drops(a, t, dt);
    if (!stereo_) {
        View mono;
        mono.fdt = float(dt);
        const Canvas& frame = post(render_view(a, t, dt, mono), a, t, mono);
        if (prev_.fx && (t - fade_start_) >= kFade) prev_.fx.reset();
        return finish(frame);
    }
    // disparity: up to ~3.5 % of the eye width at full depth
    const float sep = std::clamp(s_.depth, 0.f, 1.f) * rw_ * 0.035f;
    View left{-1.f, sep, true, float(dt), 0}, right{+1.f, sep, false, float(dt), 1};
    const Canvas& l = post(render_view(a, t, dt, left), a, t, left);
    const Canvas& r = post(render_view(a, t, 0.0, right), a, t, right);  // same moment, second camera
    pack_stereo(l, r);
    if (prev_.fx && (t - fade_start_) >= kFade) prev_.fx.reset();
    return out_;
}

void Engine::set_slides(std::vector<std::string> images, double interval, double offset, bool captions, bool places_online) {
    slides_ = std::make_unique<SlideShow>(std::move(images), interval, rw_, rh_, s_.seed ^ 0x51DE5u, offset, captions, places_online);
}

const Canvas& Engine::render_view(const Analysis& a, double t, double dt, const View& full) {
    View v = full;
    v.sep *= float(ew_) / float(rw_);  // disparity in pixels of the effect canvas
    Canvas& curC = cur_.canvas[v.index];
    if (slides_) {
        slides_->render(curC, a, t, v);
        return curC;
    }
    cur_.fx->render(curC, a, pal_, t, dt, v);
    double f = (t - fade_start_) / kFade;
    if (!prev_.fx || f >= 1.0) return enlarge(curC, v.index);
    Canvas& prevC = prev_.canvas[v.index];
    prev_.fx->render(prevC, a, pal_, t, dt, v);
    uint32_t k = uint32_t(std::clamp(f, 0.0, 1.0) * 256);
    const Pixel* A = prevC.px.data();
    const Pixel* B = curC.px.data();
    Pixel* O = eyeOut_[v.index].px.data();
    parallel_rows(eh_, [&](int y0, int y1) {
        for (size_t i = size_t(y0) * ew_, e = size_t(y1) * ew_; i < e; ++i) {
            uint32_t r = 0xff000000u;
            for (int sh = 0; sh <= 16; sh += 8)
                r |= ((((A[i] >> sh) & 255) * (256 - k) + ((B[i] >> sh) & 255) * k) >> 8) << sh;
            O[i] = r;
        }
    });
    return enlarge(eyeOut_[v.index], v.index);
}

void Engine::pack_stereo(const Canvas& left, const Canvas& right) {
    const bool tab = s_.stereo == "tab";
    const int W = out_.w, H = out_.h;
    const int hw = tab ? W : W / 2, hh = tab ? H / 2 : H;  // size of one eye's half
    const float sx = float(left.w) / hw, sy = float(left.h) / hh;
    parallel_rows(H, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            Pixel* out = &out_.px[size_t(y) * W];
            if (tab) {
                const Canvas& src = y < hh ? left : right;
                float fy = ((y % hh) + 0.5f) * sy - 0.5f;
                for (int x = 0; x < W; ++x) out[x] = src.sample((x + 0.5f) * sx - 0.5f, fy);
            } else {
                float fy = (y + 0.5f) * sy - 0.5f;
                for (int x = 0; x < W; ++x) {
                    const Canvas& src = x < hw ? left : right;
                    out[x] = src.sample(((x % hw) + 0.5f) * sx - 0.5f, fy);
                }
            }
        }
    });
}

const Canvas& Engine::finish(const Canvas& frame) {
    if (big_.w == 0) return frame;
    const float sx = float(frame.w) / big_.w, sy = float(frame.h) / big_.h;
    parallel_rows(big_.h, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            Pixel* out = &big_.px[size_t(y) * big_.w];
            float fy = (y + 0.5f) * sy - 0.5f;
            for (int x = 0; x < big_.w; ++x) out[x] = frame.sample((x + 0.5f) * sx - 0.5f, fy);
        }
    });
    return big_;
}

// ------------------------------------------------------------------ drops ---

bool Engine::DropFx::active() const { return dark > 0.001f || flash > 0.001f || add > 0.5f || std::fabs(sat - 1) > 0.01f || std::fabs(zoom - 1) > 0.001f; }

void Engine::update_drops(const Analysis& a, double t, double dt) {
    fx_ = DropFx{};
    if (s_.drops.empty()) return;
    accent_ = a.accent ? std::max(accent_, a.accent_strength) : accent_ * float(std::pow(0.01, dt));
    // tempo-dependent decay: about two beats (from the upcoming beat times), 0.25 … 1.0 s
    double period = 0.45;
    if (a.upcoming_n >= 3) {
        std::vector<double> d;
        for (int i = 1; i < a.upcoming_n; ++i) d.push_back(a.upcoming_t[i] - a.upcoming_t[i - 1]);
        std::nth_element(d.begin(), d.begin() + long(d.size() / 2), d.end());
        period = std::clamp(d[d.size() / 2], 0.2, 1.0);
    }
    const float tau = float(std::clamp(period * 1.6, 0.25, 1.0));
    for (int i = 0; i < a.drops_n; ++i) {
        double brk = a.drop_break[i], imp = a.drop_impact[i];
        if (t < brk) continue;
        if (imp >= 0 && t > imp + 4) continue;
        long key = long(std::lround(brk * 1000));
        auto it = drop_states_.find(key);
        if (it == drop_states_.end()) {
            // pick the style for this drop (deterministic: the GUI mirror makes the same choice)
            std::vector<std::string> c;
            for (auto& st : s_.drops)
                if (st != "switch" || s_.pool.size() > 1) c.push_back(st);
            if (c.empty()) return;
            DropState ds;
            ds.style = c[std::uniform_int_distribution<size_t>(0, c.size() - 1)(drop_rng_)];
            it = drop_states_.emplace(key, ds).first;
        }
        DropState& ds = it->second;
        const std::string& st = ds.style;
        // break: ramp over ~1 s (or until the impact if that comes sooner)
        double rampEnd = imp >= 0 ? std::min(brk + 1.0, imp) : brk + 1.0;
        float ramp = (t >= imp && imp >= 0) ? 0.f : smoothstep(float(brk), float(std::max(rampEnd, brk + 0.05)), float(t));
        float k = (imp >= 0 && t >= imp) ? std::exp(-float(t - imp) / tau) : 0.f;  // 1 at the impact, decays
        if (imp >= 0 && t >= imp && !ds.fired) {
            ds.fired = true;
            if (slides_) slides_->drop(t);  // slideshow: the next photo hits with the drop
            if (st == "switch" && s_.pool.size() > 1) {  // hard cut, no cross-fade
                prev_.fx.reset();
                start(cur_, pick(cur_.id));
                switched_at_ = t;
                fade_start_ = -1e9;
            } else if (st == "palette") {
                pal_name_ = pick_palette(pal_name_);
                pal_ = pal_to_ = Palette::make(pal_name_, s_.accent1, s_.accent2);
                pal_fade_ = -1e9;
            }
        }
        if (st == "darkflash") {
            fx_.dark = 0.8f * ramp;
            fx_.flash = 1.8f * k;
            fx_.add = 235.f * k * k;
        } else if (st == "switch") {
            fx_.dark = 0.45f * ramp;
            float q = (imp >= 0 && t >= imp) ? std::exp(-float(t - imp) / 0.18f) : 0.f;
            fx_.add = 150.f * q * q;
        } else if (st == "shockwave") {
            fx_.dark = 0.55f * ramp;
            float q = (imp >= 0 && t >= imp) ? std::exp(-float(t - imp) / (tau * 0.6f)) : 0.f;
            // zoom in only: zooming out would show what lies outside the picture (smeared edges)
            fx_.zoom = 1.f + 0.06f * ramp + 0.20f * q;
            fx_.add = 90.f * q * q;
        } else if (st == "palette") {
            fx_.dark = 0.3f * ramp;
            fx_.sat = 1.f - 0.65f * ramp + 0.6f * k;
            fx_.add = 70.f * k * k;
        } else if (st == "desaturate") {
            fx_.dark = 0.25f * ramp;
            fx_.sat = 1.f - ramp + 0.9f * k;
            fx_.add = 50.f * k * k;
        } else if (st == "strobe") {
            fx_.dark = 0.6f * ramp;
            if (imp >= 0 && t >= imp && t < imp + 1.2) {
                double ph = std::fmod(t - imp, 1.0 / 3.0);  // max. 3 flashes per second
                fx_.add = ph < 0.07 ? 255.f : 0.f;
                fx_.dark = ph < 0.07 ? 0.f : 0.5f;
            }
        }
        // a big drop (after a calm part / a build-up) hits harder than a break
        const float strength = 0.6f + 0.4f * std::clamp(a.drop_strength[i], 0.f, 1.f);
        fx_.flash *= strength;
        fx_.add *= strength;
        break;  // one drop at a time
    }
    // forget old drops
    for (auto it = drop_states_.begin(); it != drop_states_.end();)
        it = (it->first / 1000.0 < t - 60) ? drop_states_.erase(it) : std::next(it);
    // short pause in the groove (a fill): only a slight dip and a small flash when the beat is back
    if (!fx_.active() && a.pause_impact >= 0 && t >= a.pause_break) {
        if (t < a.pause_impact) fx_.dark = 0.25f * smoothstep(float(a.pause_break), float(a.pause_break) + 0.3f, float(t));
        else {
            float q = std::exp(-float(t - a.pause_impact) / 0.25f);
            fx_.add = 40.f * q * q;
        }
    }
    // build-up: colours drain, the picture slowly closes in, the beats pulse harder – until the drop
    if (a.tension > 0.01f) {
        fx_.sat = std::min(fx_.sat, 1.f - 0.4f * a.tension);
        fx_.zoom = std::max(fx_.zoom, 1.f + 0.03f * a.tension);
        fx_.add += 45.f * a.tension * a.tension * a.beat_env;
    }
    // accent: a soft wave of light
    if (accent_ > 0.01f) {
        fx_.add += 55.f * accent_ * accent_;
        fx_.zoom = std::max(fx_.zoom, 1.f + 0.015f * accent_);
    }
}

const Canvas& Engine::post(const Canvas& src, const Analysis& a, double t, const View& v) {
    const bool titles = tracks_visible(t);
    if (!fx_.active() && !titles) return src;
    Canvas& dst = post_[v.index];
    if (!fx_.active()) {
        dst.px = src.px;
    } else {
        const float mul = (1.f - fx_.dark) * (1.f + fx_.flash), add = fx_.add, sat = fx_.sat, zoom = fx_.zoom;
        const float cx = rw_ * 0.5f, cy = rh_ * 0.5f, iz = 1.f / zoom;
        const bool zoomed = std::fabs(zoom - 1.f) > 0.001f;
        parallel_rows(rh_, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                Pixel* out = &dst.px[size_t(y) * rw_];
                const Pixel* in = &src.px[size_t(y) * rw_];
                for (int x = 0; x < rw_; ++x) {
                    Pixel p = in[x];
                    if (zoomed) {
                        const float sx = cx + (x - cx) * iz, sy = cy + (y - cy) * iz;
                        // outside the picture: black instead of repeated edge pixels
                        p = (sx < 0 || sy < 0 || sx > rw_ - 1 || sy > rh_ - 1) ? 0xff000000u : src.sample(sx, sy);
                    }
                    float r = float((p >> 16) & 255), g = float((p >> 8) & 255), b = float(p & 255);
                    if (sat != 1.f) {
                        float gray = 0.299f * r + 0.587f * g + 0.114f * b;
                        r = gray + (r - gray) * sat;
                        g = gray + (g - gray) * sat;
                        b = gray + (b - gray) * sat;
                    }
                    out[x] = pack(r * mul + add, g * mul + add, b * mul + add);
                }
            }
        });
    }
    if (titles) {
        draw_titles(dst, a, t, v);
        draw_lyrics(dst, a, t, v);
    }
    return dst;
}

// ------------------------------------------------------------------ songs ---

void Engine::add_track(double start, const std::string& path, double offset, const std::string& display) {
    tracks_.push_back({start, offset, path, display, "", {}, nullptr, {}, false, -1});
    if (tracks_.size() == 1) launch_track(tracks_.back());  // the first song is needed right away
}

void Engine::live_song(const std::string& streamTitle, double delay) {
    std::lock_guard<std::mutex> lk(liveMu_);
    livePending_.push_back({streamTitle, delay});
}

void Engine::launch_track(Track& tr) {
    tr.launched = true;
    const std::string path = tr.path, display = tr.display, liveArtist = tr.artist;
    const int px = std::max(12, rh_ / 13);
    const bool wantTitle = s_.show_title, wantCover = s_.show_cover || s_.palette == "cover";
    const int coverSize = std::max(64, rh_ / 4);
    tr.assets = std::async(std::launch::async, [=] {
        Assets as;
        if (wantTitle) {
            auto [artist, title] = display.empty() ? artist_title(path)
                                   : std::make_pair(liveArtist.empty() ? std::string(i18n::tr("vizfx.engine.live")) : liveArtist, display);
            as.artist.img = render_text(artist, px * 6 / 10);
            as.artist.glyphs = split_glyphs(as.artist.img);
            as.title.img = render_text(title, px);
            as.title.glyphs = split_glyphs(as.title.img);
        }
        if (wantCover && display.empty()) {
            if (auto img = load_cover(path, coverSize)) {
                as.cover = std::move(*img);
                as.hasCover = true;
                as.coverPal = Palette::from_colors(cover_colors(as.cover));
            }
        }
        return as;
    }).share();
    const bool online = s_.songinfo_online;
    if (display.empty())  // a file (not a live source): its dance style, analysed in the background
        tr.style = std::async(std::launch::async, [path, online] { return song_style(path, online); }).share();
    else if (!tr.artist.empty())  // a radio title: its genre (cached / online) decides the dance
        tr.style = std::async(std::launch::async, [a = tr.artist, s = display, online]() -> std::optional<SongStyle> {
            const auto info = song_info(a, s, online);
            if (!info) return std::nullopt;
            const auto st = style_from_genre(info->genre);
            if (!st) return std::nullopt;
            SongStyle r;
            r.style = *st;
            r.from_tag = true;
            r.year = info->year;
            return r;
        }).share();
    if (s_.karaoke && display.empty()) {
        auto ly = std::make_shared<Lyrics>();
        tr.lyrics = ly;
        {
            const int lpx = std::max(10, rh_ / 17);
            const bool online = s_.lyrics_online;
            std::thread([ly, lpx, path, online] {  // find (download), then rasterise in song order
                ly->lines = find_lyrics(path, online);
                ly->imgs.resize(ly->lines.size());
                ly->loaded.store(true);
                // one font per song for its script (Punjabi, Japanese …): every line looks the same; pure Latin lines
                // keep the normal font, mixed lines get a font with both if there is one. No font → no text.
                std::string sample;
                for (const auto& l : ly->lines)
                    if (needs_own_font(l.text)) sample += l.text + " ";
                const std::string songFont = sample.empty() ? std::string() : drawtext_font_option(sample);
                const bool noFont = !sample.empty() && songFont.empty();
                for (size_t i = 0; i < ly->lines.size(); ++i) {
                    const std::string& txt = ly->lines[i].text;
                    std::string font;  // "" = chosen for the line itself
                    if (needs_own_font(txt)) {
                        if (noFont) { ly->ready.store(int(i) + 1); continue; }  // nothing installed can show it
                        bool latin = false;
                        for (char ch : txt) latin |= (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
                        font = latin ? drawtext_font_option(txt) : songFont;
                        if (font.empty()) font = songFont;
                    }
                    ly->imgs[i].img = render_text(txt, lpx, font);
                    ly->imgs[i].glyphs = split_glyphs(ly->imgs[i].img);
                    ly->ready.store(int(i) + 1);
                }
            }).detach();
        }
    }
}

bool Engine::tracks_visible(double t) const {
    if (tracks_.empty() || (!s_.show_title && !s_.show_cover && !s_.karaoke)) return false;
    if (s_.karaoke) return t >= tracks_.front().start;
    for (const auto& tr : tracks_)
        if (t >= tr.start - 0.1 && t <= std::max(tr.start, tr.shown) + 8.5) return true;
    return false;
}

void Engine::update_cover_palette(double t) {
    for (auto& tr : tracks_)
        if (!tr.launched && t >= tr.start - 4) launch_track(tr);
    if (s_.palette != "cover" || tracks_.empty()) return;
    int k = -1;
    for (int i = 0; i < int(tracks_.size()); ++i)
        if (tracks_[size_t(i)].start <= t) k = i;
    if (k < 0 || k == coverTrack_) return;
    auto& tr = tracks_[size_t(k)];
    if (!tr.assets.valid() || tr.assets.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    // fade to this song's cover colours (theme colours if it has no cover)
    pal_from_ = pal_;
    pal_to_ = tr.assets.get().hasCover ? tr.assets.get().coverPal : Palette::make("theme", s_.accent1, s_.accent2);
    pal_fade_ = coverTrack_ < 0 ? t - kPalFade : t;  // first song: no fade from the theme colours
    coverTrack_ = k;
}

void Engine::blit_text(Canvas& c, const GrayImage& img, float sx0, float sx1, float x, float y, float scale, float alpha,
                       const Rgb& glow, const Rgb& core, float glowScale) const {
    for (int pass = 0; pass < 2; ++pass) {  // soft coloured glow (bigger), then the letter
        if (pass == 0 && glowScale <= 0.f) continue;
        float sc = scale * (pass == 0 ? glowScale : 1.f);
        float w = (sx1 - sx0) * sc, h = img.h * sc;
        int X0 = int(std::floor(x - w / 2)) - 1, X1 = int(std::ceil(x + w / 2)) + 1;
        int Y0 = int(std::floor(y - h / 2)) - 1, Y1 = int(std::ceil(y + h / 2)) + 1;
        for (int yy = std::max(0, Y0); yy < std::min(rh_, Y1); ++yy) {
            float sy = (yy + 0.5f - (y - h / 2)) / sc - 0.5f;
            Pixel* row = &c.px[size_t(yy) * rw_];
            for (int xx = std::max(0, X0); xx < std::min(rw_, X1); ++xx) {
                float sx = sx0 + (xx + 0.5f - (x - w / 2)) / sc - 0.5f;
                if (sx < sx0 - 1 || sx > sx1) continue;
                float cov = img.sample(sx, sy) * alpha;
                if (cov <= 0.004f) continue;
                Rgb o = unpack(row[xx]);
                if (pass == 0) {
                    float k = cov * 0.45f;
                    row[xx] = pack(o.r + glow.r * k, o.g + glow.g * k, o.b + glow.b * k);
                } else {
                    row[xx] = pack(o.r + (core.r - o.r) * cov, o.g + (core.g - o.g) * cov, o.b + (core.b - o.b) * cov);
                }
            }
        }
    }
}

void Engine::draw_titles(Canvas& c, const Analysis& a, double t, const View& v) {
    if (!s_.show_title && !s_.show_cover) return;
    for (size_t k = 0; k < tracks_.size(); ++k) {
        auto& tr = tracks_[k];
        if (!tr.launched || t < tr.start || !tr.assets.valid()) continue;
        // a newer title that has started replaces this one (radio: the next song is announced)
        if (k + 1 < tracks_.size() && tracks_[k + 1].start <= t && tracks_[k + 1].shown >= 0) continue;
        if (tr.shown < 0) {
            // start the animation once everything is ready (a late text still gets its full fly-in)
            if (t > tr.start + 4) continue;
            if (tr.assets.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
            tr.shown = t;
        }
        double lt = t - tr.shown;
        if (lt > 8) continue;
        const Assets& as = tr.assets.get();
        const bool hasLyrics = s_.karaoke && tr.lyrics && tr.lyrics->loaded.load() && !tr.lyrics->lines.empty();
        const float lift = hasLyrics ? rh_ * 0.1f : 0.f;  // room for the lyrics below
        // album cover: flies in from the depth above the title and pulses with the beat
        if (s_.show_cover && as.hasCover) {
            float p = smoothstep(0.f, 1.0f, float(lt)), q = smoothstep(6.f, 7.1f, float(lt));
            if (p > 0 && q < 1) {
                float depth = 0.9f + (-0.3f - 0.9f) * p - 0.7f * q - 0.05f * a.beat_env;
                float size = rh_ * 0.27f * (0.15f + 0.85f * p) * (1.f + 0.9f * q) * (1.f + 0.06f * a.beat_env);
                float alpha = p * (1.f - q);
                float cx = rw_ * 0.5f + v.shift(depth), cy = rh_ * (s_.show_title ? 0.44f : 0.5f) - (1.f - p) * rh_ * 0.05f - lift;
                c.splat(cx, cy, size * 0.95f, as.coverPal(0.f) * (0.35f * alpha * (1.f + a.beat_env)));
                int x0 = int(cx - size / 2), y0 = int(cy - size / 2), n = int(size);
                float rad = size * 0.08f;  // rounded corners
                for (int yy = std::max(0, y0); yy < std::min(rh_, y0 + n); ++yy) {
                    Pixel* row = &c.px[size_t(yy) * rw_];
                    for (int xx = std::max(0, x0); xx < std::min(rw_, x0 + n); ++xx) {
                        float lx = xx - x0 + 0.5f, ly = yy - y0 + 0.5f;
                        float dx = std::max({rad - lx, lx - (size - rad), 0.f}), dy = std::max({rad - ly, ly - (size - rad), 0.f});
                        float edge = 1.f - smoothstep(rad - 1.f, rad, std::sqrt(dx * dx + dy * dy));
                        float k = alpha * edge;
                        if (k <= 0.003f) continue;
                        Rgb col = as.cover.sample(lx / size * as.cover.w - 0.5f, ly / size * as.cover.h - 0.5f);
                        Rgb o = unpack(row[xx]);
                        row[xx] = pack(o * (1 - k) + col * k);
                    }
                }
            }
        }
        if (!s_.show_title) continue;
        for (int li = 0; li < 2; ++li) {
            const TitleLine& L = li == 0 ? as.artist : as.title;
            if (L.img.w == 0) continue;
            const float fit = std::min(1.f, rw_ * 0.9f / L.img.w);
            const float lineY = rh_ * (li == 0 ? 0.70f : 0.80f) - lift;
            const int n = int(L.glyphs.size());
            const double stagger = std::min(0.045, 0.7 / std::max(1, n));
            for (int gi = 0; gi < n; ++gi) {
                // fly in from far behind, hover slightly in front of the screen, then fly towards the viewer
                double tg = lt - li * 0.3 - gi * stagger;
                float p = smoothstep(0.f, 0.9f, float(tg));
                float q = smoothstep(6.f, 7.1f, float(lt - gi * 0.015));
                if (p <= 0.f || q >= 1.f) continue;
                float depth = 0.9f + (-0.25f - 0.9f) * p - 0.75f * q - 0.05f * a.beat_env;
                float scale = fit * (0.15f + 0.85f * p) * (1.f + 0.9f * q) * (1.f + 0.05f * a.beat_env);
                auto [g0, g1] = L.glyphs[size_t(gi)];
                float gcx = 0.5f * (g0 + g1) - 0.5f * L.img.w;  // glyph centre relative to the line centre
                blit_text(c, L.img, float(g0), float(g1), rw_ * 0.5f + gcx * scale + v.shift(depth),
                          lineY - (1.f - p) * rh_ * 0.06f, scale, p * (1.f - q),
                          pal_(float(gi) / std::max(1, n) * 0.6f + float(t) * 0.05f), Rgb{255, 255, 255});
            }
        }
    }
}

void Engine::draw_lyrics(Canvas& c, const Analysis& a, double t, const View& v) {
    if (!s_.karaoke) return;
    // the song playing now
    const Track* tr = nullptr;
    for (const auto& x : tracks_)
        if (x.start <= t) tr = &x;
    if (!tr || !tr->lyrics || !tr->lyrics->loaded.load()) return;
    const Lyrics& ly = *tr->lyrics;
    const double st = t - tr->start + tr->offset;  // position inside the song
    int cur = -1;
    for (int i = 0; i < int(ly.lines.size()); ++i)
        if (ly.lines[size_t(i)].t <= st) cur = i;
    const int ready = ly.ready.load();
    auto lineEnd = [&](int i) { return i + 1 < int(ly.lines.size()) ? ly.lines[size_t(i + 1)].t : ly.lines[size_t(i)].t + 5.0; };
    // current line (sung part in the colours of the scheme), next line smaller below; both fly in from the depth
    for (int slot = 0; slot < 2; ++slot) {
        int i = cur + slot;
        if (i < 0 || i >= ready || i >= int(ly.lines.size())) continue;
        const TitleLine& L = ly.imgs[size_t(i)];
        if (L.img.w == 0) continue;
        double since = st - (slot == 0 ? ly.lines[size_t(i)].t : (cur >= 0 ? ly.lines[size_t(cur)].t : st - 1));
        float p = smoothstep(0.f, 0.35f, float(since));
        float alpha = slot == 0 ? p : 0.45f * p;
        // a long pause after a line: let it fade out
        if (slot == 0 && st > lineEnd(i) - 0.05) alpha *= 1.f - smoothstep(float(lineEnd(i)) - 0.05f, float(lineEnd(i)) + 0.3f, float(st));
        if (alpha <= 0.01f) continue;
        float scale = std::min(1.f, rw_ * 0.92f / L.img.w) * (slot == 0 ? 1.f : 0.72f) * (0.6f + 0.4f * p);
        float depth = (slot == 0 ? -0.15f : 0.35f) + (1.f - p) * 0.8f - (slot == 0 ? 0.04f * a.beat_env : 0.f);
        float x = rw_ * 0.5f + v.shift(depth), y = rh_ * (slot == 0 ? 0.885f : 0.955f);
        float frac = slot == 0 ? float(std::clamp((st - ly.lines[size_t(i)].t) / std::max(0.3, lineEnd(i) - ly.lines[size_t(i)].t), 0.0, 1.0)) : 0.f;
        float split = frac * L.img.w;  // karaoke sweep: sung part coloured, the rest white
        float sx = scale;
        if (split > 0.5f) {
            float cx = x - (L.img.w * 0.5f - split * 0.5f) * sx;
            blit_text(c, L.img, 0.f, split, cx, y, scale, alpha, Rgb{}, pal_(0.05f) * 0.6f + Rgb{255, 255, 255} * 0.4f, 0.f);
        }
        if (split < L.img.w - 0.5f) {
            float cx = x + (split * 0.5f) * sx;
            blit_text(c, L.img, split, float(L.img.w), cx, y, scale, alpha, Rgb{}, Rgb{255, 255, 255}, 0.f);
        }
    }
}

}  // namespace visualtv::viz
