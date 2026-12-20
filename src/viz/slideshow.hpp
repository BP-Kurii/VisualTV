// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Photo slideshow as a music video: Ken Burns pan/zoom, slide changes on the beat (after the slideshow
// interval), five transition styles, and a hard "impact" transition when a drop hits.
// Portrait / odd-sized photos sit on a blurred, darkened copy of themselves instead of black bars.
#include "viz/analyzer.hpp"
#include "viz/canvas.hpp"
#include "viz/effects.hpp"
#include "viz/text.hpp"
#include "../sdk/visualtv_plugin.h"

#include <future>
#include <random>
#include <string>
#include <vector>

namespace visualtv::viz {

class SlideShow {
public:
    // w×h: render size. start_t: engine time of the first frame; offset: position inside the show (seek).
    // captions: "date · place" from the photo's EXIF (places_online: look up place names on OpenStreetMap)
    SlideShow(std::vector<std::string> images, double interval, int w, int h, uint32_t seed, double offset,
              bool captions = false, bool places_online = false);
    void render(Canvas& c, const Analysis& a, double t, const View& v);
    void drop(double t);  // a drop hit: switch to the next photo right now with the impact transition
    int index() const { return cur_; }
    void wait_first(double seconds);  // the encoder waits for the first photo instead of sending black frames

private:
    struct Image {
        int w = 0, h = 0;
        std::vector<Pixel> px;  // BGRA as the canvas uses it
    };
    struct Slide {
        int idx = -1;
        std::shared_future<Image> img;
        std::shared_future<GrayImage> caption;
        double start = 0;              // when it began to appear
        float z0 = 1, z1 = 1.1f;       // Ken Burns zoom from → to
        float x0 = 0, y0 = 0, x1 = 0, y1 = 0;  // pan (−1 … 1 of the free margin)
        bool ready() const;
    };
    enum class Kind { Fade, Push, Zoom, Circle, Wipe, Impact, Plugin };

    Slide make(int idx, double start);
    void prefetch();
    void begin_transition(double t, Kind k);
    // colour of slide s at canvas pixel (x, y) at time t, with an extra zoom/offset (transitions)
    void draw(Canvas& c, const Analysis& a, double t, const View& v);

    std::vector<std::string> images_;
    double interval_;
    int w_, h_, iw_, ih_;  // canvas size, decoded image size (with Ken Burns margin)
    std::mt19937 rng_;
    int cur_ = 0;
    Slide a_, b_;          // a_ = current, b_ = next (preloaded / incoming)
    bool trans_ = false;
    Kind kind_ = Kind::Fade;
    const VtSlideTransition* plugTrans_ = nullptr;  // Kind::Plugin: transition from a plugin
    double transStart_ = 0, transDur_ = 1.0;
    double started_ = -1;  // first frame
    double offset_;
    double lastDrop_ = -100;
    bool captions_, online_;
    void draw_caption(Canvas& c, const Slide& s, float alpha) const;
};

}  // namespace visualtv::viz
