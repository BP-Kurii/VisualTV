// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Text for the visualizations (song titles). Rasterised once by ffmpeg's drawtext with the
// system's bold sans font – no extra font library needed – then animated by the engine.
#include <string>
#include <utility>
#include <vector>

namespace visualtv::viz {

struct GrayImage {
    int w = 0, h = 0;
    std::vector<unsigned char> a;  // coverage 0..255
    unsigned char at(int x, int y) const { return (x < 0 || y < 0 || x >= w || y >= h) ? 0 : a[size_t(y) * w + x]; }
    float sample(float x, float y) const;  // bilinear, 0..1
};

// `text` as a tightly cropped coverage mask, `px` = font size in pixels. Empty on failure – and when no installed font
// has the text's characters (nothing is shown instead of boxes). `font`: a drawtext font option chosen beforehand
// (e.g. one font for all lyrics of a song); empty = chosen for this text.
GrayImage render_text(const std::string& text, int px, const std::string& font = "");
// The text has characters beyond Latin/Greek/Cyrillic basics that may need a font of their own (Indic, CJK …).
bool needs_own_font(const std::string& text);

// Horizontal pieces of a text mask separated by empty columns (≈ letters), as [x0, x1).
std::vector<std::pair<int, int>> split_glyphs(const GrayImage& img);

// Artist and title from the file's tags; without tags: ("", file name without extension).
std::pair<std::string, std::string> artist_title(const std::string& path);

}  // namespace visualtv::viz
