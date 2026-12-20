// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "viz/text.hpp"
#include "util.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <unistd.h>

namespace visualtv::viz {

float GrayImage::sample(float x, float y) const {
    int ix = int(std::floor(x)), iy = int(std::floor(y));
    float fx = x - ix, fy = y - iy;
    float a00 = at(ix, iy), a10 = at(ix + 1, iy), a01 = at(ix, iy + 1), a11 = at(ix + 1, iy + 1);
    return ((a00 * (1 - fx) + a10 * fx) * (1 - fy) + (a01 * (1 - fx) + a11 * fx) * fy) / 255.f;
}


bool needs_own_font(const std::string& text) {
    for (uint32_t cp : utf8_codepoints(text))
        if (cp >= 0x250 && !(cp >= 0x2000 && cp <= 0x206F)) return true;
    return false;
}

GrayImage render_text(const std::string& text, int px, const std::string& font) {
    GrayImage img;
    if (text.empty() || px < 4) return img;
    const std::string fontOpt = font.empty() ? drawtext_font_option(text) : font;
    if (fontOpt.empty()) return img;  // no installed font has these characters: show nothing rather than boxes
    static std::atomic<int> counter{0};
    std::string tf = cache_dir() + "/text-" + std::to_string(getpid()) + "-" + std::to_string(counter++) + ".txt";
    if (FILE* f = std::fopen(tf.c_str(), "w")) {
        std::fputs(text.c_str(), f);
        std::fclose(f);
    } else {
        return img;
    }
    // even sizes: the lavfi colour source rounds odd sizes down (yuv420p), the output would be shorter
    const int W = std::clamp(int(text.size()) * px + 2 * px, 64, 8192) & ~1, H = (px * 2) & ~1;
    // font and text file go into filter options: escaped where needed (Windows: "C:" …)
    std::string vf = "drawtext=" + fontOpt + ":textfile=" + filter_path(tf) + ":expansion=none:fontsize=" + std::to_string(px) +
                     ":fontcolor=white:x=" + std::to_string(px / 2) + ":y=(h-th)/2,format=gray";
    std::string out;
    run_capture({"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
                 "color=c=black:s=" + std::to_string(W) + "x" + std::to_string(H), "-vf", vf, "-frames:v", "1", "-f",
                 "rawvideo", "pipe:1"},
                out);
    ::unlink(tf.c_str());
    if (out.size() < size_t(W) * H) return img;
    // crop to the inked area
    int x0 = W, x1 = -1, y0 = H, y1 = -1;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            if ((unsigned char)out[size_t(y) * W + x] > 8) {
                x0 = std::min(x0, x); x1 = std::max(x1, x);
                y0 = std::min(y0, y); y1 = std::max(y1, y);
            }
    if (x1 < x0) return img;
    img.w = x1 - x0 + 1;
    img.h = y1 - y0 + 1;
    img.a.resize(size_t(img.w) * img.h);
    for (int y = 0; y < img.h; ++y)
        for (int x = 0; x < img.w; ++x) img.a[size_t(y) * img.w + x] = (unsigned char)out[size_t(y + y0) * W + x + x0];
    return img;
}

std::vector<std::pair<int, int>> split_glyphs(const GrayImage& img) {
    std::vector<std::pair<int, int>> out;
    int start = -1;
    for (int x = 0; x <= img.w; ++x) {
        bool ink = false;
        if (x < img.w)
            for (int y = 0; y < img.h && !ink; ++y) ink = img.a[size_t(y) * img.w + x] > 24;
        if (ink && start < 0) start = x;
        if (!ink && start >= 0) {
            out.emplace_back(start, x);
            start = -1;
        }
    }
    return out;
}

std::pair<std::string, std::string> artist_title(const std::string& path) {
    std::string out, artist, title;
    run_capture({"ffprobe", "-v", "error", "-show_entries", "format_tags=artist,title", "-of", "default=nw=1", path}, out);
    for (auto& line : split(out, '\n')) {
        std::string l = trim(line);
        if (starts_with(lower(l), "tag:artist=")) artist = l.substr(11);
        if (starts_with(lower(l), "tag:title=")) title = l.substr(10);
    }
    if (title.empty()) {
        std::string b = basename_of(path);
        size_t dot = b.find_last_of('.');
        title = dot == std::string::npos ? b : b.substr(0, dot);
    }
    return {artist, title};
}

}  // namespace visualtv::viz
