// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "viz/analyzer.hpp"
#include "viz/structure.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace visualtv::viz {

static void fft(std::vector<std::complex<float>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        float ang = -2.f * float(M_PI) / float(len);
        std::complex<float> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w(1);
            for (size_t k = 0; k < len / 2; ++k) {
                auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

Analyzer::Analyzer(int sample_rate, float sensitivity) : rate_(sample_rate), sens_(sensitivity) {
    hann_.resize(kWindow);
    for (int i = 0; i < kWindow; ++i) hann_[i] = 0.5f - 0.5f * std::cos(2 * float(M_PI) * i / (kWindow - 1));
    fft_.resize(kWindow);
    const float lo = 30.f, hi = std::min(16000.f, rate_ * 0.45f);
    for (int b = 0; b < Analysis::kBands; ++b) {
        float f0 = lo * std::pow(hi / lo, float(b) / Analysis::kBands);
        float f1 = lo * std::pow(hi / lo, float(b + 1) / Analysis::kBands);
        int i0 = std::max(1, int(f0 / rate_ * kWindow));
        int i1 = std::max(i0, int(f1 / rate_ * kWindow));
        band_lo_.push_back(i0);
        band_hi_.push_back(i1);
    }
}

void Analyzer::process(const float* stereo, double dt, double t, Analysis& out) {
    // waveform (most recent kWave frames) with auto gain
    float wmax = 0;
    for (int i = 0; i < Analysis::kWave; ++i) {
        int fi = kWindow - Analysis::kWave + i;
        out.wave_l[i] = stereo[fi * 2];
        out.wave_r[i] = stereo[fi * 2 + 1];
        wmax = std::max({wmax, std::fabs(out.wave_l[i]), std::fabs(out.wave_r[i])});
    }
    wave_peak_ = std::max(wmax, wave_peak_ * float(std::pow(0.6, dt)));
    float wg = 1.f / std::max(0.05f, wave_peak_);
    for (int i = 0; i < Analysis::kWave; ++i) {
        out.wave_l[i] *= wg;
        out.wave_r[i] *= wg;
    }

    // spectrum
    double rms = 0;
    for (int i = 0; i < kWindow; ++i) {
        float m = 0.5f * (stereo[i * 2] + stereo[i * 2 + 1]);
        rms += double(m) * m;
        fft_[i] = {m * hann_[i], 0.f};
    }
    rms = std::sqrt(rms / kWindow);
    fft(fft_);
    const float scale = 4.f / kWindow;
    float raw[Analysis::kBands];
    float vmax = 0;
    for (int b = 0; b < Analysis::kBands; ++b) {
        float m = 0;
        for (int i = band_lo_[b]; i <= band_hi_[b]; ++i) m = std::max(m, std::abs(fft_[i]) * scale);
        float db = 20.f * std::log10(m + 1e-9f);
        // high bands carry less energy in music – tilt them up a bit
        db += 9.f * float(b) / Analysis::kBands;
        float v = std::clamp((db + 68.f) / 58.f, 0.f, 1.f);
        raw[b] = v;
        vmax = std::max(vmax, v);
    }
    peak_ = std::max(vmax, peak_ * float(std::pow(0.85, dt)));
    float gain = 1.f / std::max(0.3f, peak_);
    float gamma = 1.f / std::clamp(sens_, 0.3f, 3.f);
    float rel = float(std::pow(0.02, dt));  // release
    for (int b = 0; b < Analysis::kBands; ++b) {
        float v = std::pow(std::clamp(raw[b] * gain, 0.f, 1.f), 1.6f * gamma);
        smooth_[b] = v > smooth_[b] ? smooth_[b] + (v - smooth_[b]) * 0.75f : smooth_[b] * rel + v * (1 - rel);
        out.bands[b] = smooth_[b];
    }
    auto avg = [&](int b0, int b1) {
        float s = 0;
        for (int b = b0; b < b1; ++b) s += out.bands[b];
        return s / float(b1 - b0);
    };
    out.bass = avg(0, 12);
    out.mid = avg(12, 40);
    out.treble = avg(40, Analysis::kBands);
    level_peak_ = std::max(float(rms), level_peak_ * float(std::pow(0.7, dt)));
    out.level = std::clamp(float(rms) / std::max(0.02f, level_peak_), 0.f, 1.f);

    // beat detection on low-frequency energy (40–160 Hz) vs. its recent average
    int b0 = std::max(1, int(40.f / rate_ * kWindow)), b1 = int(160.f / rate_ * kWindow);
    float e = 0;
    for (int i = b0; i <= b1; ++i) e += std::norm(fft_[i]);
    size_t hist_len = size_t(std::max(8.0, 1.2 / std::max(1e-3, dt)));
    float mean = 0;
    for (float v : history_) mean += v;
    mean = history_.empty() ? e : mean / float(history_.size());
    float thresh = 1.25f + 0.55f / std::clamp(sens_, 0.3f, 3.f);
    out.beat = false;
    if (history_.size() >= hist_len / 2 && e > mean * thresh && e > last_energy_ && e > 1e-4f && t - last_beat_ > 0.22) {
        out.beat = true;
        last_beat_ = t;
        beat_strength_ = std::clamp((e / std::max(1e-9f, mean) - 1.f) / 2.5f, 0.15f, 1.f);
        beat_env_ = 1.f;
    } else {
        beat_env_ *= float(std::pow(0.0015, dt));
    }
    // highs (2–8 kHz) for the song structure (build-ups)
    {
        int h0 = int(2000.f / rate_ * kWindow), h1 = std::min(kWindow / 2 - 1, int(8000.f / rate_ * kWindow));
        float eh = 0;
        for (int i = h0; i <= h1; ++i) eh += std::norm(fft_[i]);
        out.hi_raw = eh;
    }
    history_.push_back(e);
    while (history_.size() > hist_len) history_.pop_front();
    last_energy_ = e;
    out.beat_env = beat_env_;
    out.beat_strength = beat_strength_;
    out.time = t;
    out.bass_raw = e;
    out.rms_raw = float(rms);
}

PcmFeeder::PcmFeeder(double lookahead_s, int rate, float sensitivity)
    : rate_(rate), look_((long long)(lookahead_s * rate)), now_an_(rate, sensitivity), ahead_an_(rate, sensitivity),
      live_(std::make_unique<LiveStructure>()) {}

PcmFeeder::~PcmFeeder() = default;

void PcmFeeder::add_song_map(double start, double offset, std::shared_ptr<const SongMap> map) {
    songs_.push_back({start, offset, std::move(map)});
    std::sort(songs_.begin(), songs_.end(), [](const Song& a, const Song& b) { return a.start < b.start; });
}

void PcmFeeder::reset() {
    q_.clear();
    now_pos_ = ahead_pos_ = 0;
    now_win_.reset();
    ahead_win_.reset();
    beats_.clear();
    live_->reset();
    songs_.clear();
}

void PcmFeeder::append(const float* stereo, size_t frames) { q_.insert(q_.end(), stereo, stereo + frames * 2); }

bool PcmFeeder::step(long long now_frames, double dt, double t, Analysis& out) {
    // look-ahead window: up to now + lookahead, as far as decoded audio reaches
    long long ahead_target = now_frames + look_;
    long long avail_end = now_pos_ + (long long)(q_.size() / 2);
    if (ahead_pos_ < now_pos_) ahead_pos_ = now_pos_;
    long long ahead_to = std::min(ahead_target, avail_end);
    // advance in frame-sized steps (catching up at the start), so no beat in between is missed
    const long long stepf = std::max<long long>(1, (long long)(dt * rate_));
    std::vector<float> tmp;
    while (ahead_to > ahead_pos_) {
        long long to = std::min(ahead_to, ahead_pos_ + stepf);
        size_t from = size_t(ahead_pos_ - now_pos_) * 2, n = size_t(to - ahead_pos_);
        tmp.assign(q_.begin() + long(from), q_.begin() + long(from + n * 2));
        ahead_win_.push(tmp.data(), n);
        ahead_pos_ = to;
        double ta = t + double(ahead_pos_ - now_frames) / rate_;
        ahead_an_.process(ahead_win_.window(), dt, ta, ahead_);
        // a held bass note after a beat: its length grows as long as the bass stays up
        if (!beats_.empty() && beats_.back().open) {
            Beat& b = beats_.back();
            if (ahead_.beat || b.bass < 0.3f || ahead_.bass < b.bass * 0.72f) b.open = false;
            else b.len = float(ta - b.t);
        }
        if (ahead_.beat) {
            float tone = std::clamp((0.4f * ahead_.mid + ahead_.treble) / (ahead_.bass + 0.4f * ahead_.mid + ahead_.treble + 1e-3f), 0.f, 1.f);
            beats_.push_back({ta, ahead_.beat_strength, ahead_.bass, 0.f, tone, true});
        }
        live_->feed(ta, ahead_.bass_raw, ahead_.rms_raw, ahead_.hi_raw);
        ahead_t_ = ta;
    }
    // "now" window
    long long take = std::min<long long>(now_frames - now_pos_, (long long)(q_.size() / 2));
    if (take <= 0 && now_frames > now_pos_) return false;
    if (take > 0) {
        std::vector<float> tmp(q_.begin(), q_.begin() + long(take * 2));
        now_win_.push(tmp.data(), size_t(take));
        q_.erase(q_.begin(), q_.begin() + long(take * 2));
        now_pos_ += take;
    }
    now_an_.process(now_win_.window(), dt, t, out);
    while (!beats_.empty() && beats_.front().t < t - 0.05) beats_.pop_front();
    // song structure: from the file's map (the song playing now), else followed live
    const Song* song = nullptr;
    for (const auto& s : songs_)
        if (s.map && t >= s.start) song = &s;
    if (song) apply_structure(*song->map, t, song->start - song->offset, dt, 1e18, out);
    else live_->fill(t, dt, out);
    out.lookahead = look_ > 0;
    out.lookahead_s = float(look_) / float(rate_);
    out.upcoming_n = 0;
    for (auto& b : beats_) {
        if (out.upcoming_n >= Analysis::kUpcoming) break;
        out.upcoming_t[out.upcoming_n] = b.t;
        out.upcoming_s[out.upcoming_n] = b.s;
        out.upcoming_len[out.upcoming_n] = b.len;
        out.upcoming_tone[out.upcoming_n] = b.tone;
        ++out.upcoming_n;
    }
    return true;
}

}  // namespace visualtv::viz
