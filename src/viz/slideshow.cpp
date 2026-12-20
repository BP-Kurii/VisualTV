// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "viz/slideshow.hpp"

#include "plugins.hpp"

#include "exif.hpp"
#include "util.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace visualtv::viz {

namespace {
constexpr float kMargin = 1.12f;  // decoded images are 12 % larger than the canvas: room for pan/zoom

// Decodes a photo straight into the canvas pixel format: the photo fitted inside, on top of a blurred,
// darkened, filling copy of itself (portrait photos get no black bars).
std::vector<Pixel> decode(const std::string& path, int W, int H) {
    const std::string s = std::to_string(W) + ":" + std::to_string(H);
    const int blur = std::max(4, std::min(W, H) / 40);
    const std::string fc = "[0:v]split[a][b];[a]scale=" + s + ":force_original_aspect_ratio=increase,crop=" + s +
                           ",boxblur=" + std::to_string(blur) + ":2,eq=brightness=-0.07:saturation=0.85[bg];[b]scale=" + s +
                           ":force_original_aspect_ratio=decrease[fg];[bg][fg]overlay=(W-w)/2:(H-h)/2,format=bgra";
    std::string out;
    run_capture({"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-i", path, "-frames:v", "1",
                 "-filter_complex", fc, "-f", "rawvideo", "pipe:1"},
                out);
    std::vector<Pixel> px(size_t(W) * H, 0xff101018u);
    if (out.size() >= px.size() * 4) std::memcpy(px.data(), out.data(), px.size() * 4);
    for (auto& p : px) p |= 0xff000000u;
    return px;
}

inline Pixel bilinear(const std::vector<Pixel>& px, int w, int h, float x, float y) {
    x = std::clamp(x, 0.f, float(w) - 1.001f);
    y = std::clamp(y, 0.f, float(h) - 1.001f);
    const int ix = int(x), iy = int(y);
    const uint32_t fx = uint32_t((x - ix) * 256), fy = uint32_t((y - iy) * 256);
    const Pixel* r0 = &px[size_t(iy) * w + ix];
    const Pixel* r1 = r0 + w;
    Pixel o = 0xff000000u;
    for (int sh = 0; sh <= 16; sh += 8) {
        uint32_t a = (r0[0] >> sh) & 255, b = (r0[1] >> sh) & 255, c = (r1[0] >> sh) & 255, d = (r1[1] >> sh) & 255;
        uint32_t top = a * (256 - fx) + b * fx, bot = c * (256 - fx) + d * fx;
        o |= ((top * (256 - fy) + bot * fy) >> 16) << sh;
    }
    return o;
}

inline Pixel mix(Pixel a, Pixel b, uint32_t k) {  // k: 0 = a … 256 = b
    Pixel o = 0xff000000u;
    for (int sh = 0; sh <= 16; sh += 8) o |= ((((a >> sh) & 255) * (256 - k) + ((b >> sh) & 255) * k) >> 8) << sh;
    return o;
}

inline float ease(float x) {
    x = std::clamp(x, 0.f, 1.f);
    return x * x * (3 - 2 * x);
}
}  // namespace

bool SlideShow::Slide::ready() const {
    return img.valid() && img.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

SlideShow::SlideShow(std::vector<std::string> images, double interval, int w, int h, uint32_t seed, double offset,
                     bool captions, bool places_online)
    : images_(std::move(images)), interval_(std::max(2.0, interval)), w_(w), h_(h),
      iw_(int(std::lround(w * kMargin)) & ~1), ih_(int(std::lround(h * kMargin)) & ~1), rng_(seed), offset_(offset),
      captions_(captions), online_(places_online) {
    if (images_.empty()) return;
    cur_ = int(std::floor(std::max(0.0, offset) / interval_)) % int(images_.size());
    a_ = make(cur_, 0);
    prefetch();
}

SlideShow::Slide SlideShow::make(int idx, double start) {
    Slide s;
    s.idx = idx;
    s.start = start;
    std::uniform_real_distribution<float> u(-1.f, 1.f);
    const bool zoomIn = std::uniform_int_distribution<int>(0, 1)(rng_) == 1;
    s.z0 = zoomIn ? 1.0f : 1.11f;
    s.z1 = zoomIn ? 1.11f : 1.0f;
    s.x0 = u(rng_);
    s.y0 = u(rng_) * 0.6f;
    s.x1 = u(rng_);
    s.y1 = u(rng_) * 0.6f;
    const std::string path = images_[size_t(idx)];
    const int W = iw_, H = ih_;
    s.img = std::async(std::launch::async, [path, W, H] {
        Image im;
        im.w = W;
        im.h = H;
        im.px = decode(path, W, H);
        // photo filters from plugins (black & white, sepia, …), once per photo
        if (im.px.size() == size_t(W) * size_t(H))
            for (const plugins::Extension* x : plugins::active(VT_EXT_PHOTO_FILTER))
                if (auto* f = static_cast<const VtPhotoFilter*>(x->desc); f->apply) f->apply(im.px.data(), W, H);
        return im;
    }).share();
    if (captions_) {
        const bool online = online_;
        const int px = std::max(10, h_ / 30);
        s.caption = std::async(std::launch::async, [path, online, px] { return render_text(photo_caption(path, online), px); }).share();
    }
    return s;
}

void SlideShow::wait_first(double seconds) {
    if (a_.img.valid()) a_.img.wait_for(std::chrono::milliseconds(int(seconds * 1000)));
}

void SlideShow::prefetch() {
    if (images_.size() < 2) return;
    const int next = (cur_ + 1) % int(images_.size());
    if (b_.idx != next || !b_.img.valid()) b_ = make(next, 0);
}

void SlideShow::begin_transition(double t, Kind k) {
    trans_ = true;
    kind_ = k;
    transStart_ = t;
    transDur_ = k == Kind::Impact ? 0.45 : k == Kind::Push ? 0.9 : 1.2;
    if (k == Kind::Plugin && plugTrans_) transDur_ = std::clamp(double(plugTrans_->duration), 0.2, 5.0);
    b_.start = t;
}

void SlideShow::drop(double t) {
    if (images_.size() < 2 || t - lastDrop_ < 4) return;
    lastDrop_ = t;
    if (trans_) {  // finish the running transition at once
        a_ = b_;
        cur_ = a_.idx;
        trans_ = false;
        b_ = Slide{};
        prefetch();
    }
    if (b_.ready()) begin_transition(t, Kind::Impact);
}

void SlideShow::render(Canvas& c, const Analysis& a, double t, const View& v) {
    if (images_.empty()) {
        c.clear();
        return;
    }
    if (started_ < 0) {
        started_ = t;
        a_.start = t - std::fmod(std::max(0.0, offset_), interval_);
    }
    if (v.primary) {
        // end of a transition: the incoming photo becomes the current one
        if (trans_ && t - transStart_ >= transDur_) {
            a_ = b_;
            cur_ = a_.idx;
            trans_ = false;
            b_ = Slide{};
            prefetch();
        }
        // next photo on the first beat after the interval (or a little later without a beat)
        const double shown = t - a_.start;
        if (!trans_ && images_.size() > 1 && b_.ready() && shown >= interval_ && (a.beat || shown >= interval_ + 1.5)) {
            static const Kind kinds[] = {Kind::Fade, Kind::Push, Kind::Zoom, Kind::Circle, Kind::Wipe};
            // built-in transitions plus those from plugins, all equally likely
            const auto extra = plugins::active(VT_EXT_SLIDE_TRANSITION);
            const int n = std::uniform_int_distribution<int>(0, 4 + int(extra.size()))(rng_);
            if (n < 5) {
                begin_transition(t, kinds[n]);
            } else {
                plugTrans_ = static_cast<const VtSlideTransition*>(extra[size_t(n - 5)]->desc);
                begin_transition(t, plugTrans_->mask_row ? Kind::Plugin : Kind::Fade);
            }
        }
    }
    draw(c, a, t, v);
}

void SlideShow::draw(Canvas& c, const Analysis& a, double t, const View& v) {
    if (!a_.ready()) {  // the very first photo is still loading
        c.clear(0xff08060cu);
        return;
    }
    const Image& A = a_.img.get();
    const Image* B = trans_ && b_.ready() ? &b_.img.get() : nullptr;
    const float p = B ? float((t - transStart_) / transDur_) : 0.f, e = ease(p);
    const float pulse = 1.f + 0.012f * a.beat_env;  // breathes a little with the beat
    const float life = float(interval_ + 1.5);

    // Ken Burns: zoom + pan inside the margin, eased over the photo's life
    struct Cam {
        float z, cx, cy;
    };
    auto cam = [&](const Slide& s, const Image& im) {
        float u = ease(float((t - s.start) / life));
        Cam k;
        k.z = (s.z0 + (s.z1 - s.z0) * u) * pulse;
        const float visW = w_ / k.z, visH = h_ / k.z;  // visible part of the image (image pixels)
        const float freeX = std::max(0.f, (im.w - visW) * 0.5f), freeY = std::max(0.f, (im.h - visH) * 0.5f);
        k.cx = im.w * 0.5f + (s.x0 + (s.x1 - s.x0) * u) * freeX;
        k.cy = im.h * 0.5f + (s.y0 + (s.y1 - s.y0) * u) * freeY;
        return k;
    };
    const Cam ca = cam(a_, A);
    Cam cb{1, 0, 0};
    if (B) cb = cam(b_, *B);
    // transition geometry
    float zA = 1, zB = 1, dxA = 0, dxB = 0, shake = 0;
    if (B) {
        switch (kind_) {
            case Kind::Push: dxA = -e * w_; dxB = (1 - e) * w_; break;
            case Kind::Zoom: zA = 1 + 0.25f * e; zB = 1.35f - 0.35f * e; break;
            case Kind::Impact: zB = 1.45f - 0.45f * ease(p * 1.6f); shake = (1 - p) * w_ * 0.012f; break;
            default: break;
        }
    }
    if (shake > 0) dxB += std::sin(float(t) * 83.f) * shake;  // a function of time: the GUI mirror shakes alike
    const float dispA = v.shift(0.15f), dispB = v.shift(0.15f);  // 3D: the photos sit just behind the screen
    const float cx = w_ * 0.5f, cy = h_ * 0.5f, diag = std::sqrt(cx * cx + cy * cy);
    Pixel* out = c.px.data();
    const int W = w_;
    const VtSlideTransition* pt = B && kind_ == Kind::Plugin ? plugTrans_ : nullptr;
    parallel_rows(h_, [&](int y0, int y1) {
        std::vector<float> row(pt ? size_t(W) : 0);
        for (int y = y0; y < y1; ++y) {
            if (pt) pt->mask_row(y, W, h_, e, row.data());
            for (int x = 0; x < W; ++x) {
                // mask: share of the incoming photo at this pixel
                uint32_t m = 0;
                if (B) {
                    float k = 0;
                    switch (kind_) {
                        case Kind::Fade: case Kind::Zoom: k = e; break;
                        case Kind::Push: k = x >= dxB ? 1.f : 0.f; break;
                        case Kind::Impact: k = 1.f; break;
                        case Kind::Plugin: k = std::clamp(row[size_t(x)], 0.f, 1.f); break;
                        case Kind::Circle: {
                            float d = std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) / diag;
                            k = std::clamp((e * 1.15f - d) / 0.08f, 0.f, 1.f);
                            break;
                        }
                        case Kind::Wipe: {  // soft diagonal edge
                            float d = (float(x) / W + float(y) / h_) * 0.5f;
                            k = std::clamp((e * 1.25f - d) / 0.12f, 0.f, 1.f);
                            break;
                        }
                    }
                    m = uint32_t(k * 256);
                }
                Pixel pa = 0, pb = 0;
                if (m < 256) {
                    const float z = ca.z * zA;
                    pa = bilinear(A.px, A.w, A.h, ca.cx + (x - cx - dxA - dispA) / z, ca.cy + (y - cy) / z);
                }
                if (m > 0) {
                    const float z = cb.z * zB;
                    pb = bilinear(B->px, B->w, B->h, cb.cx + (x - cx - dxB - dispB) / z, cb.cy + (y - cy) / z);
                }
                out[size_t(y) * W + x] = m == 0 ? pa : m >= 256 ? pb : mix(pa, pb, m);
            }
        }
    });
    // caption of the current photo: fades in after it appeared, fades out with the transition
    if (captions_) {
        float k = ease(float((t - a_.start - 0.6) / 0.8));
        if (B) k *= 1.f - std::min(1.f, p * 2.5f);
        draw_caption(c, a_, k);
    }
}

void SlideShow::draw_caption(Canvas& c, const Slide& s, float alpha) const {
    if (alpha <= 0.01f || !s.caption.valid() || s.caption.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const GrayImage& g = s.caption.get();
    if (g.w == 0) return;
    const int x0 = h_ / 30, y0 = h_ - h_ / 30 - g.h, sh = std::max(1, h_ / 360);
    for (int pass = 0; pass < 2; ++pass) {  // soft shadow, then the white text
        const int ox = pass == 0 ? sh : 0;
        for (int y = 0; y < g.h; ++y) {
            const int Y = y0 + y + ox;
            if (Y < 0 || Y >= c.h) continue;
            for (int x = 0; x < g.w; ++x) {
                const int X = x0 + x + ox;
                if (X < 0 || X >= c.w) continue;
                const float k = g.a[size_t(y) * g.w + x] / 255.f * alpha * (pass == 0 ? 0.7f : 1.f);
                if (k <= 0.004f) continue;
                Pixel& o = c.px[size_t(Y) * c.w + X];
                const Rgb col = unpack(o), target = pass == 0 ? Rgb{0, 0, 0} : Rgb{255, 255, 255};
                o = pack(col.r + (target.r - col.r) * k, col.g + (target.g - col.g) * k, col.b + (target.b - col.b) * k);
            }
        }
    }
}

}  // namespace visualtv::viz
