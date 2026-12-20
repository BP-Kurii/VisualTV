// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "viz/canvas.hpp"

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>
#include <algorithm>
#include <cmath>
#include <random>
#include <thread>

namespace visualtv::viz {

Rgb hsv(float h, float s, float v) {
    h = h - std::floor(h);
    float i = std::floor(h * 6), f = h * 6 - i;
    float p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s);
    float r, g, b;
    switch (int(i) % 6) {
        case 0: r = v; g = t; b = p; break;
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = t; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
    return {r * 255, g * 255, b * 255};
}

Rgb parse_hex(const std::string& hex, Rgb fallback) {
    std::string h = hex;
    if (!h.empty() && h[0] == '#') h = h.substr(1);
    if (h.size() != 6) return fallback;
    unsigned v = 0;
    try { v = std::stoul(h, nullptr, 16); } catch (...) { return fallback; }
    return {float((v >> 16) & 255), float((v >> 8) & 255), float(v & 255)};
}

// Worker threads that stay alive (starting threads for every step of every frame is expensive). The rows are handed
// out in small pieces, so on CPUs with fast and slow cores (Intel laptops) nobody waits for the slowest core.
namespace {
struct RowJob {
    const std::function<void(int, int)>* fn;
    int h, step, pieces;
    std::atomic<int> next{0};
    int done = 0;  // guarded by the pool's mutex
};
class RowPool {
public:
    explicit RowPool(int workers) {
        for (int i = 0; i < workers; ++i) std::thread([this] { loop(); }).detach();
    }
    void run(int h, int step, const std::function<void(int, int)>& fn) {
        auto job = std::make_shared<RowJob>();
        job->fn = &fn;
        job->h = h;
        job->step = step;
        job->pieces = (h + step - 1) / step;
        {
            std::lock_guard<std::mutex> lk(mu_);
            jobs_.push_back(job);
        }
        wake_.notify_all();
        work(*job);  // the caller helps, so nested and simultaneous calls can't block each other
        std::unique_lock<std::mutex> lk(mu_);
        finished_.wait(lk, [&] { return job->done == job->pieces; });
        jobs_.erase(std::remove(jobs_.begin(), jobs_.end(), job), jobs_.end());
    }

private:
    void work(RowJob& j) {
        int n = 0;
        for (int i; (i = j.next.fetch_add(1)) < j.pieces; ++n) (*j.fn)(i * j.step, std::min(j.h, (i + 1) * j.step));
        if (!n) return;
        std::lock_guard<std::mutex> lk(mu_);
        j.done += n;
        if (j.done == j.pieces) finished_.notify_all();
    }
    void loop() {
        std::unique_lock<std::mutex> lk(mu_);
        for (;;) {
            std::shared_ptr<RowJob> job;
            wake_.wait(lk, [&] {
                for (auto& j : jobs_)
                    if (j->next < j->pieces) { job = j; return true; }
                return false;
            });
            lk.unlock();
            work(*job);
            job.reset();
            lk.lock();
        }
    }
    std::mutex mu_;
    std::condition_variable wake_, finished_;
    std::vector<std::shared_ptr<RowJob>> jobs_;
};
}  // namespace

void parallel_rows(int h, const std::function<void(int, int)>& fn) {
    static const int cores = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    const int n = std::min(cores * 4, h / 16);
    if (cores <= 1 || n <= 1) { fn(0, h); return; }
    static RowPool* pool = new RowPool(cores - 1);  // never freed: the threads live until the process ends
    pool->run(h, (h + n - 1) / n, fn);
}

void Canvas::resize(int W, int H) {
    w = W;
    h = H;
    px.assign(size_t(W) * size_t(H), 0xff000000u);
    tmp_.assign(px.size(), 0xff000000u);
}

void Canvas::clear(Pixel c) { std::fill(px.begin(), px.end(), c); }

void Canvas::fade(float fr, float fg, float fb) {
    uint32_t mr = uint32_t(std::clamp(fr, 0.f, 1.f) * 256), mg = uint32_t(std::clamp(fg, 0.f, 1.f) * 256),
             mb = uint32_t(std::clamp(fb, 0.f, 1.f) * 256);
    parallel_rows(h, [&](int y0, int y1) {
        for (size_t i = size_t(y0) * w, e = size_t(y1) * w; i < e; ++i) {
            Pixel p = px[i];
            uint32_t r = (((p >> 16) & 255) * mr) >> 8, g = (((p >> 8) & 255) * mg) >> 8, b = ((p & 255) * mb) >> 8;
            px[i] = 0xff000000u | (r << 16) | (g << 8) | b;
        }
    });
}

void Canvas::add(int x, int y, const Rgb& c) {
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    Pixel& p = px[size_t(y) * w + x];
    Rgb o = unpack(p);
    p = pack(o.r + c.r, o.g + c.g, o.b + c.b);
}

void Canvas::splat(float x, float y, float radius, const Rgb& c) {
    if (radius < 0.6f) radius = 0.6f;
    int x0 = int(std::floor(x - radius)), x1 = int(std::ceil(x + radius));
    int y0 = int(std::floor(y - radius)), y1 = int(std::ceil(y + radius));
    if (x1 < 0 || y1 < 0 || x0 >= w || y0 >= h) return;
    float inv = 1.f / (radius * radius);
    for (int yy = std::max(0, y0); yy <= std::min(h - 1, y1); ++yy) {
        float dy = yy + 0.5f - y;
        for (int xx = std::max(0, x0); xx <= std::min(w - 1, x1); ++xx) {
            float dx = xx + 0.5f - x;
            float d = (dx * dx + dy * dy) * inv;
            if (d >= 1) continue;
            float k = (1 - d) * (1 - d);
            add(xx, yy, c * k);
        }
    }
}

void Canvas::line(float x0, float y0, float x1, float y1, float radius, const Rgb& c) {
    float dx = x1 - x0, dy = y1 - y0;
    float len = std::sqrt(dx * dx + dy * dy);
    float step = std::max(0.5f, radius * 0.6f);
    int n = std::max(1, int(len / step));
    if (n > 4000) n = 4000;
    Rgb cc = c * std::min(1.f, step / std::max(0.8f, radius) * 1.4f);
    for (int i = 0; i <= n; ++i) {
        float t = float(i) / n;
        splat(x0 + dx * t, y0 + dy * t, radius, cc);
    }
}

void Canvas::circle(float cx, float cy, float r, float thickness, const Rgb& c) {
    int n = std::max(24, int(r * 0.8f));
    float px0 = cx + r, py0 = cy;
    for (int i = 1; i <= n; ++i) {
        float a = 6.2831853f * i / n;
        float px1 = cx + r * std::cos(a), py1 = cy + r * std::sin(a);
        line(px0, py0, px1, py1, thickness, c);
        px0 = px1;
        py0 = py1;
    }
}

void Canvas::fill_rect(int x0, int y0, int x1, int y1, const Rgb& c, float alpha) {
    x0 = std::max(0, x0); y0 = std::max(0, y0); x1 = std::min(w, x1); y1 = std::min(h, y1);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            Pixel& p = px[size_t(y) * w + x];
            if (alpha >= 1.f) { p = pack(c); continue; }
            Rgb o = unpack(p);
            p = pack(o.r + (c.r - o.r) * alpha, o.g + (c.g - o.g) * alpha, o.b + (c.b - o.b) * alpha);
        }
}

void Canvas::fill_poly(const float* xy, int n, const Rgb& c, float alpha, bool additive) {
    if (n < 3) return;
    float ymin = xy[1], ymax = xy[1];
    for (int i = 1; i < n; ++i) { ymin = std::min(ymin, xy[i * 2 + 1]); ymax = std::max(ymax, xy[i * 2 + 1]); }
    int y0 = std::max(0, int(std::ceil(ymin - 0.5f))), y1 = std::min(h - 1, int(std::floor(ymax - 0.5f)));
    float xs[32];
    for (int y = y0; y <= y1; ++y) {
        float sy = y + 0.5f;
        int k = 0;
        for (int i = 0; i < n && k < 32; ++i) {
            float ax = xy[i * 2], ay = xy[i * 2 + 1];
            float bx = xy[((i + 1) % n) * 2], by = xy[((i + 1) % n) * 2 + 1];
            if ((ay <= sy && by > sy) || (by <= sy && ay > sy)) xs[k++] = ax + (sy - ay) / (by - ay) * (bx - ax);
        }
        std::sort(xs, xs + k);
        for (int j = 0; j + 1 < k; j += 2) {
            int xa = std::max(0, int(std::ceil(xs[j] - 0.5f))), xb = std::min(w - 1, int(std::floor(xs[j + 1] - 0.5f)));
            Pixel* row = &px[size_t(y) * w];
            if (!additive && alpha >= 1.f) {  // opaque: no blending needed
                std::fill(row + xa, row + std::max(xa, xb + 1), pack(c));
                continue;
            }
            for (int x = xa; x <= xb; ++x) {
                Rgb o = unpack(row[x]);
                if (additive) row[x] = pack(o.r + c.r * alpha, o.g + c.g * alpha, o.b + c.b * alpha);
                else row[x] = pack(o.r + (c.r - o.r) * alpha, o.g + (c.g - o.g) * alpha, o.b + (c.b - o.b) * alpha);
            }
        }
    }
}

NoiseTex NoiseTex::make(int size, int octaves, uint32_t seed) {
    NoiseTex t;
    t.n = size;
    t.v.assign(size_t(size) * size, 0.f);
    std::mt19937 rng(seed);
    float amp = 1, total = 0;
    for (int o = 0; o < octaves; ++o) {
        int cells = 4 << o;  // lattice points per side (divides size for power-of-two sizes)
        std::vector<float> lat(size_t(cells) * cells);
        for (auto& l : lat) l = std::uniform_real_distribution<float>(0, 1)(rng);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x) {
                float fx = float(x) * cells / size, fy = float(y) * cells / size;
                int ix = int(fx), iy = int(fy);
                float ax = fx - ix, ay = fy - iy;
                ax = ax * ax * (3 - 2 * ax);
                ay = ay * ay * (3 - 2 * ay);
                auto L = [&](int a, int b) { return lat[size_t((b % cells) * cells + (a % cells))]; };
                float v = (L(ix, iy) * (1 - ax) + L(ix + 1, iy) * ax) * (1 - ay) + (L(ix, iy + 1) * (1 - ax) + L(ix + 1, iy + 1) * ax) * ay;
                t.v[size_t(y) * size + x] += v * amp;
            }
        total += amp;
        amp *= 0.5f;
    }
    for (auto& x : t.v) x /= total;
    // stretch to use the full 0..1 range
    auto [mn, mx] = std::minmax_element(t.v.begin(), t.v.end());
    float lo = *mn, span = std::max(1e-6f, *mx - *mn);
    for (auto& x : t.v) x = (x - lo) / span;
    return t;
}

float NoiseTex::at(float x, float y) const {
    float fx = x - std::floor(x / n) * n, fy = y - std::floor(y / n) * n;
    int ix = int(fx) % n, iy = int(fy) % n;
    float ax = fx - std::floor(fx), ay = fy - std::floor(fy);
    int jx = (ix + 1) % n, jy = (iy + 1) % n;
    const float* r0 = &v[size_t(iy) * n];
    const float* r1 = &v[size_t(jy) * n];
    return (r0[ix] * (1 - ax) + r0[jx] * ax) * (1 - ay) + (r1[ix] * (1 - ax) + r1[jx] * ax) * ay;
}

static inline Pixel bilinear(const Pixel* buf, int w, int h, float x, float y) {
    x = std::clamp(x, 0.f, float(w - 1) - 0.001f);
    y = std::clamp(y, 0.f, float(h - 1) - 0.001f);
    int ix = int(x), iy = int(y);
    float fx = x - ix, fy = y - iy;
    const Pixel* r0 = buf + size_t(iy) * w + ix;
    const Pixel* r1 = r0 + (iy + 1 < h ? w : 0);
    int o = ix + 1 < w ? 1 : 0;
    uint32_t wx = uint32_t(fx * 256), wy = uint32_t(fy * 256);
    auto lerp = [](uint32_t a, uint32_t b, uint32_t t) { return (a * (256 - t) + b * t) >> 8; };
    uint32_t out = 0xff000000u;
    for (int sh = 0; sh <= 16; sh += 8) {
        uint32_t top = lerp((r0[0] >> sh) & 255, (r0[o] >> sh) & 255, wx);
        uint32_t bot = lerp((r1[0] >> sh) & 255, (r1[o] >> sh) & 255, wx);
        out |= lerp(top, bot, wy) << sh;
    }
    return out;
}

Pixel Canvas::sample(float x, float y) const { return bilinear(px.data(), w, h, x, y); }

void Canvas::feedback(float zoom, float rot, float fadeF, float swirl, float wobble, float t) {
    tmp_.swap(px);  // tmp_ = previous frame
    const float cx = w * 0.5f, cy = h * 0.5f, norm = 1.f / (h * 0.5f);
    uint32_t m = uint32_t(std::clamp(fadeF, 0.f, 1.f) * 256);
    const Pixel* prev = tmp_.data();
    parallel_rows(h, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            float ry = (y - cy);
            for (int x = 0; x < w; ++x) {
                float rx = (x - cx);
                float r = std::sqrt(rx * rx + ry * ry) * norm;
                float a = rot + swirl * (1.2f - r);
                float ca = std::cos(a), sa = std::sin(a);
                float sx = cx + (rx * ca - ry * sa) * zoom;
                float sy = cy + (rx * sa + ry * ca) * zoom;
                if (wobble != 0) {
                    sx += wobble * w * std::sin(ry * norm * 5.f + t * 1.7f);
                    sy += wobble * h * std::sin(rx * norm * 4.f + t * 1.3f);
                }
                Pixel p = bilinear(prev, w, h, sx, sy);
                uint32_t rr = (((p >> 16) & 255) * m) >> 8, gg = (((p >> 8) & 255) * m) >> 8, bb = ((p & 255) * m) >> 8;
                px[size_t(y) * w + x] = 0xff000000u | (rr << 16) | (gg << 8) | bb;
            }
        }
    });
}

Rgb Palette::operator()(float t) const {
    t = t - std::floor(t);
    float f = t * 255.f;
    int i = int(f);
    float k = f - i;
    return lut[i] * (1 - k) + lut[(i + 1) & 255] * k;
}

const std::vector<std::string>& palette_names() {
    static const std::vector<std::string> names = {"theme",  "neon",  "rainbow", "fire",     "ice",       "sunset",
                                                   "matrix", "ocean", "aurora",  "lava",     "gold",      "cyberpunk",
                                                   "vaporwave", "candy", "forest", "mono",
                                                   "emerald", "ruby", "sakura", "autumn", "tropical", "deepsea", "toxic",
                                                   "miami", "copper", "cosmic", "police", "desert", "electric",
                                                   "halloween", "christmas"};
    return names;
}

Palette Palette::lerp(const Palette& a, const Palette& b, float k) {
    Palette p;
    for (int i = 0; i < 256; ++i) p.lut[i] = a.lut[i] * (1 - k) + b.lut[i] * k;
    return p;
}

Palette Palette::from_colors(const std::vector<Rgb>& stops) {
    Palette p;
    int n = std::max<int>(1, int(stops.size()));
    for (int i = 0; i < 256; ++i) {
        float f = float(i) / 256.f * n;
        int s = int(f);
        float k = f - s;
        k = k * k * (3 - 2 * k);
        p.lut[i] = stops.empty() ? Rgb{255, 255, 255} : stops[size_t(s % n)] * (1 - k) + stops[size_t((s + 1) % n)] * k;
    }
    return p;
}

Palette Palette::make(const std::string& scheme, const Rgb& a1, const Rgb& a2) {
    Palette p;
    auto ramp = [&](std::vector<Rgb> stops) { p = Palette::from_colors(stops); };
    if (scheme == "rainbow") {
        for (int i = 0; i < 256; ++i) p.lut[i] = hsv(i / 256.f, 0.85f, 1.f);
    } else if (scheme == "fire") {
        ramp({{60, 0, 0}, {220, 30, 0}, {255, 140, 0}, {255, 230, 90}, {255, 120, 20}, {160, 10, 0}});
    } else if (scheme == "ice") {
        ramp({{10, 30, 120}, {0, 140, 255}, {120, 230, 255}, {240, 250, 255}, {60, 160, 255}, {40, 20, 160}});
    } else if (scheme == "neon") {
        ramp({{255, 43, 214}, {120, 40, 255}, {0, 229, 255}, {60, 255, 160}, {255, 220, 0}});
    } else if (scheme == "sunset") {
        ramp({{255, 94, 98}, {255, 154, 0}, {255, 214, 102}, {200, 80, 192}, {70, 40, 160}});
    } else if (scheme == "matrix") {
        ramp({{0, 70, 20}, {0, 255, 102}, {180, 255, 0}, {0, 160, 60}});
    } else if (scheme == "ocean") {
        ramp({{0, 40, 90}, {0, 120, 190}, {0, 210, 200}, {120, 255, 230}, {0, 90, 160}});
    } else if (scheme == "aurora") {
        ramp({{20, 255, 140}, {0, 200, 180}, {60, 120, 255}, {170, 70, 255}, {40, 230, 120}});
    } else if (scheme == "lava") {
        ramp({{90, 0, 0}, {200, 20, 0}, {255, 90, 0}, {255, 200, 40}, {150, 0, 20}});
    } else if (scheme == "gold") {
        ramp({{120, 70, 0}, {230, 160, 20}, {255, 220, 100}, {255, 250, 220}, {200, 120, 10}});
    } else if (scheme == "cyberpunk") {
        ramp({{255, 230, 0}, {255, 0, 140}, {0, 240, 255}, {120, 0, 255}});
    } else if (scheme == "vaporwave") {
        ramp({{255, 113, 206}, {185, 103, 255}, {1, 205, 254}, {5, 255, 161}, {255, 251, 150}});
    } else if (scheme == "candy") {
        ramp({{255, 120, 180}, {255, 200, 120}, {140, 255, 200}, {150, 180, 255}, {230, 140, 255}});
    } else if (scheme == "forest") {
        ramp({{20, 80, 20}, {90, 170, 40}, {200, 220, 90}, {60, 140, 90}, {150, 110, 50}});
    } else if (scheme == "mono") {
        ramp({{70, 75, 90}, {170, 180, 200}, {255, 255, 255}, {120, 130, 150}});
    } else if (scheme == "emerald") {
        ramp({{0, 90, 60}, {0, 200, 120}, {120, 255, 190}, {0, 150, 140}, {30, 110, 70}});
    } else if (scheme == "ruby") {
        ramp({{110, 0, 20}, {220, 20, 60}, {255, 90, 130}, {255, 190, 200}, {160, 0, 60}});
    } else if (scheme == "sakura") {
        ramp({{255, 183, 197}, {255, 140, 180}, {255, 235, 240}, {230, 120, 170}, {190, 150, 255}});
    } else if (scheme == "autumn") {
        ramp({{150, 40, 0}, {230, 100, 10}, {255, 170, 40}, {200, 60, 30}, {120, 70, 20}});
    } else if (scheme == "tropical") {
        ramp({{0, 210, 190}, {140, 255, 90}, {255, 120, 90}, {255, 220, 60}, {0, 160, 255}});
    } else if (scheme == "deepsea") {
        ramp({{0, 20, 60}, {0, 90, 160}, {0, 255, 220}, {120, 60, 255}, {0, 50, 120}});
    } else if (scheme == "toxic") {
        ramp({{120, 255, 0}, {220, 255, 40}, {60, 200, 30}, {170, 0, 255}, {40, 90, 0}});
    } else if (scheme == "miami") {
        ramp({{255, 60, 170}, {0, 220, 220}, {255, 140, 60}, {120, 80, 255}});
    } else if (scheme == "copper") {
        ramp({{140, 60, 30}, {210, 120, 80}, {255, 190, 160}, {230, 150, 140}, {170, 90, 60}});
    } else if (scheme == "cosmic") {
        ramp({{40, 10, 90}, {110, 40, 200}, {230, 80, 200}, {255, 200, 240}, {60, 80, 220}});
    } else if (scheme == "police") {
        ramp({{255, 20, 40}, {40, 20, 60}, {20, 60, 255}, {220, 230, 255}});
    } else if (scheme == "desert") {
        ramp({{230, 180, 110}, {210, 110, 60}, {150, 60, 40}, {90, 170, 230}, {255, 220, 160}});
    } else if (scheme == "electric") {
        ramp({{20, 60, 255}, {0, 180, 255}, {230, 245, 255}, {140, 60, 255}});
    } else if (scheme == "halloween") {
        ramp({{255, 110, 0}, {120, 0, 180}, {60, 220, 40}, {255, 170, 40}});
    } else if (scheme == "christmas") {
        ramp({{200, 10, 30}, {0, 130, 50}, {255, 215, 80}, {255, 250, 240}, {0, 90, 40}});
    } else {  // theme
        Rgb white{255, 255, 255};
        ramp({a1, a1 * 0.5f + a2 * 0.5f, a2, a2 * 0.6f + white * 0.4f, a1 * 0.7f + white * 0.3f});
    }
    return p;
}

}  // namespace visualtv::viz
