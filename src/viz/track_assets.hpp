// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Per-song extras for the visualizations: album cover (+ colours derived from it) and lyrics.
#include "viz/canvas.hpp"

#include <optional>
#include <string>
#include <vector>

namespace visualtv::viz {

struct ColorImage {
    int w = 0, h = 0;
    std::vector<unsigned char> rgb;
    Rgb sample(float x, float y) const;  // bilinear, clamped
};

// Embedded cover art, or cover.jpg/folder.jpg/front.jpg/… next to the file; square `size`×`size`.
std::optional<ColorImage> load_cover(const std::string& path, int size);

// 2–4 dominant, vivid colours of an image (ordered by importance).
std::vector<Rgb> cover_colors(const ColorImage& img);

// One synced lyrics line from a .lrc file (enhanced LRC word timings are folded into the line).
struct LyricLine {
    double t = 0;     // start, seconds into the song
    std::string text;
};
// Lyrics from "<song>.lrc" next to the file (empty if none).
std::vector<LyricLine> load_lyrics(const std::string& path);
std::vector<LyricLine> parse_lrc(const std::string& text);
// Local .lrc, else (online) from the cache or downloaded from lrclib.net (needs curl). Blocks – call in the background.
std::vector<LyricLine> find_lyrics(const std::string& path, bool online);

}  // namespace visualtv::viz
