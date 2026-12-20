// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include "viz/effects.hpp"
#include "viz/text.hpp"
#include "viz/style.hpp"
#include "viz/track_assets.hpp"
#include "viz/slideshow.hpp"

#include <atomic>

#include <future>
#include <optional>
#include <map>
#include <memory>
#include <mutex>

#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace visualtv::viz {

struct EngineSettings {
    int width = 1280, height = 720;
    std::string mode = "fixed";            // fixed | random | cycle
    std::string preset = "tunnel";         // for "fixed"
    std::vector<std::string> pool;         // enabled effects for random/cycle (empty = all)
    double cycle_seconds = 30;
    std::string palette = "theme";         // a scheme from palette_names() or "random"
    Rgb accent1{255, 43, 214}, accent2{0, 229, 255};
    uint32_t seed = 1;  // effect choice in random/cycle mode (same seed => same sequence)
    // stereoscopic 3D: "off", "tab" (top-and-bottom, best for passive/polarised TVs) or "sbs" (side-by-side)
    std::string stereo = "off";
    float depth = 0.6f;  // 0 … 1 strength of the 3D effect
    // drop staging, chosen at random per drop among these (empty = off):
    // darkflash, switch, shockwave, palette, desaturate, strobe
    std::vector<std::string> drops;
    bool show_title = false;  // animated artist/title when a song starts
    bool show_cover = false;  // album cover flies in with the title
    bool karaoke = false;     // synced lyrics from .lrc files
    bool lyrics_online = false;  // karaoke: missing lyrics from lrclib.net (cached)
    bool songinfo_online = false;  // genre / year of songs without tags and of radio titles from MusicBrainz (cached)
};

// German names/descriptions of the drop styles (for the options window)
struct DropStyleInfo { std::string id, name, description; bool default_on; };
const std::vector<DropStyleInfo>& drop_styles();

// Stable 32-bit FNV-1a hash, e.g. to derive a per-song seed shared by TV stream and GUI preview.
uint32_t stable_hash(const std::string& s);

// Renders the selected effect(s); switches effects in "cycle" mode with a cross-fade.
class Engine {
public:
    explicit Engine(const EngineSettings& s);
    // Renders one frame at the output resolution; result stays valid until the next call.
    // Above 1080p the effects render at half resolution and are upscaled (keeps 4K real-time).
    const Canvas& render(const Analysis& a, double t, double dt);
    // Slow computers: the effects are drawn at this fraction (0.4 … 1) of the render resolution and enlarged;
    // titles, lyrics and drop effects stay sharp. Can change at any time.
    void set_render_scale(float k);
    const std::string& current() const { return cur_.id; }
    void set_palette(const std::string& scheme, const Rgb& a1, const Rgb& a2);
    const std::string& palette_name() const { return pal_name_; }
    // A song that starts at engine time `start` (at position `offset` inside the file): its title,
    // cover, cover colours and lyrics are prepared in the background as needed.
    void add_track(double start, const std::string& path, double offset = 0, const std::string& display = "");
    // Live radio: the stream announced a new title ("Artist - Title", ICY). It is heard `delay` seconds after the
    // current stream time (the live look-ahead). Thread-safe; shown and used from the next frame on.
    void live_song(const std::string& streamTitle, double delay);
    // Photo slideshow instead of an effect (music video); offset = position inside the show.
    void set_slides(std::vector<std::string> images, double interval, double offset, bool captions = false,
                    bool places_online = false);
    void wait_slides(double seconds) { if (slides_) slides_->wait_first(seconds); }

private:
    struct Slot {
        std::string id;
        std::unique_ptr<Effect> fx;
        Canvas canvas[2];  // [1] only used for the right eye in 3D
    };
    // renders one eye (or mono) incl. cross-fade, result in render resolution
    const Canvas& render_view(const Analysis& a, double t, double dt, const View& v);
    void pack_stereo(const Canvas& left, const Canvas& right);
    bool stereo_ = false;
    Canvas eyeOut_[2];
    void start(Slot& s, const std::string& id);
    std::string pick(const std::string& avoid);

    EngineSettings s_;
    std::mt19937 rng_;
    Palette pal_;
    // "random" colours: own RNG so effect and colour choices never influence each other
    std::mt19937 pal_rng_;
    bool pal_random_ = false;
    std::string pal_name_;
    Palette pal_from_, pal_to_;
    double pal_next_ = -1, pal_fade_ = -1e9;
    void update_palette(double t);
    std::string pick_palette(const std::string& avoid);
    static constexpr double kPalFade = 2.5;
    Slot cur_, prev_;
    double switched_at_ = -1e9, fade_start_ = -1e9, started_ = -1;
    Canvas out_;    // final frame when it differs from the effect canvases (3D packing)
    Canvas big_;    // upscaled output when rendering below the output resolution
    int rw_ = 0, rh_ = 0;  // render resolution
    int ew_ = 0, eh_ = 0;  // resolution of the effects (smaller than rw_/rh_ on slow computers)
    Canvas scaled_[2];     // effects enlarged to the render resolution
    const Canvas& enlarge(const Canvas& src, int index);
    std::unique_ptr<SlideShow> slides_;
    const Canvas& finish(const Canvas& frame);
    static constexpr double kFade = 1.5;

    // --- drops ---
    struct DropFx { float dark = 0, flash = 0, add = 0, sat = 1, zoom = 1; bool active() const; };
    struct DropState { std::string style; bool fired = false; };
    std::mt19937 drop_rng_;
    std::map<long, DropState> drop_states_;  // key: break start in ms
    DropFx fx_;
    void update_drops(const Analysis& a, double t, double dt);
    // calm parts: weaker reactions, only clear beats; accents become a beat (see Analysis::energy/accent)
    Analysis shape(const Analysis& a) const;
    float accent_ = 0;  // glow of the last accent
    // --- songs: title, cover, cover colours, lyrics ---
    struct TitleLine { GrayImage img; std::vector<std::pair<int, int>> glyphs; };
    struct Assets {
        TitleLine artist, title;
        ColorImage cover;
        bool hasCover = false;
        Palette coverPal;
    };
    struct Lyrics {  // found (maybe downloaded) and rasterised line by line in the background
        std::atomic<bool> loaded{false};  // lines/imgs may be read only after this
        std::vector<LyricLine> lines;
        std::vector<TitleLine> imgs;
        std::atomic<int> ready{0};
    };
    struct Track {
        double start, offset;
        std::string path, display;  // display: fixed title (live sources) instead of the file's tags
        std::string artist;         // live songs: the artist line (else "Live")
        std::shared_future<Assets> assets;
        std::shared_ptr<Lyrics> lyrics;
        std::shared_future<std::optional<SongStyle>> style;  // dance style, analysed in the background
        bool launched = false;
        double shown = -1;  // when the title animation actually started (assets ready, ≥ start)
    };
    std::vector<Track> tracks_;
    std::mutex liveMu_;
    std::vector<std::pair<std::string, double>> livePending_;  // ICY titles not shown yet: title, delay
    double now_ = 0;  // stream time of the last frame
    int coverTrack_ = -1;  // track whose cover colours are on screen
    void launch_track(Track& tr);
    bool tracks_visible(double t) const;
    void update_cover_palette(double t);
    void draw_titles(Canvas& c, const Analysis& a, double t, const View& v);
    void draw_lyrics(Canvas& c, const Analysis& a, double t, const View& v);
    // white text mask with a coloured glow; columns [sx0, sx1) of `img`, centred at (x, y)
    void blit_text(Canvas& c, const GrayImage& img, float sx0, float sx1, float x, float y, float scale, float alpha,
                   const Rgb& glow, const Rgb& core, float glowScale = 1.18f) const;
    // copy of the eye image with drop effects + titles applied (effect canvases stay untouched)
    Canvas post_[2];
    const Canvas& post(const Canvas& src, const Analysis& a, double t, const View& v);
};

}  // namespace visualtv::viz
