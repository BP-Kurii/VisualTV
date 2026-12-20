// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Audio analysis for the visualizations: spectrum bands, bass/mid/treble, beat detection.
#include <complex>
#include <deque>
#include <memory>
#include <vector>

namespace visualtv::viz {

struct Analysis {
    static constexpr int kBands = 64;
    static constexpr int kWave = 512;
    float bands[kBands] = {};   // 0..1, smoothed, log-spaced 30 Hz … 16 kHz
    float wave_l[kWave] = {};   // -1..1 (auto-gained), most recent samples
    float wave_r[kWave] = {};
    float bass = 0, mid = 0, treble = 0, level = 0;  // 0..1
    bool beat = false;          // onset in this frame
    float beat_strength = 0;    // 0..1 strength of the last beat
    float beat_env = 0;         // 1 at a beat, decays quickly
    double time = 0;            // seconds since stream start (incl. seek offset)
    float bass_raw = 0;         // un-normalised low-frequency energy (40–160 Hz) – for drop detection
    float rms_raw = 0;          // un-normalised loudness
    float hi_raw = 0;           // un-normalised energy of the highs (2–8 kHz) – for build-ups
    // beats that are coming up (from the look-ahead analysis), absolute times like `time`
    static constexpr int kUpcoming = 16;
    bool lookahead = false;     // false: no look-ahead available, effects react to `beat` only
    float lookahead_s = 0;      // how far the look-ahead reaches (2 s for files, 0.6–30 s for live sources)
    int upcoming_n = 0;
    double upcoming_t[kUpcoming] = {};
    float upcoming_s[kUpcoming] = {};
    float upcoming_len[kUpcoming] = {};   // how long the bass holds after that beat (s; grows while it lasts), ~0 = short hit
    float upcoming_tone[kUpcoming] = {};  // 0 deep (bass-heavy) … 1 bright (treble-heavy) at that beat
    // drops: the bass comes back after a break or a calm part (short pauses in the groove are not drops).
    // drop_break = when the staging starts (start of the build-up, or a few seconds before the impact)
    static constexpr int kDrops = 4;
    int drops_n = 0;
    double drop_break[kDrops] = {}, drop_impact[kDrops] = {};
    float drop_strength[kDrops] = {};
    int drop_kind[kDrops] = {};  // 1 break, 2 big drop (after a calm part / a build-up)
    // song structure (files: the whole song analysed beforehand; live: the last minutes + the look-ahead)
    float energy = 1.f;      // 0 calm … 1 full groove, relative to this song
    float tension = 0.f;     // 0 … 1 build-up towards the coming drop (1 = it hits now)
    double next_drop = -1;   // time of the coming drop (-1 = none in sight)
    int section = 0;         // 0 groove, 1 calm, 2 build-up, 3 break
    bool accent = false;     // a single hit in a calm part (in this frame)
    float accent_strength = 0;
    double pause_break = -1, pause_impact = -1;  // a short pause in the groove (fill) around now
    // the current song's dance style (viz/style.hpp, DanceStyle; -1 = not analysed yet, -2 = live source) and tempo
    int dance_style = -1;
    float song_bpm = 0;
};

class Analyzer {
public:
    static constexpr int kWindow = 2048;
    explicit Analyzer(int sample_rate = 44100, float sensitivity = 1.f);
    void set_sensitivity(float s) { sens_ = s; }
    // `stereo` = kWindow interleaved L/R frames ending at the current time.
    void process(const float* stereo, double dt, double t, Analysis& out);

private:
    int rate_;
    float sens_;
    std::vector<float> hann_;
    std::vector<std::complex<float>> fft_;
    std::vector<int> band_lo_, band_hi_;
    float smooth_[Analysis::kBands] = {};
    float peak_ = 0.5f, wave_peak_ = 0.1f, level_peak_ = 0.05f;
    std::deque<float> history_;
    float last_energy_ = 0;
    double last_beat_ = -10;
    float beat_env_ = 0, beat_strength_ = 0;
};

// Keeps the most recent Analyzer::kWindow stereo frames of a PCM stream.
class PcmWindow {
public:
    PcmWindow() : buf_(size_t(Analyzer::kWindow) * 2, 0.f) {}
    void push(const float* stereo, size_t frames) {
        buf_.insert(buf_.end(), stereo, stereo + frames * 2);
        size_t keep = size_t(Analyzer::kWindow) * 2;
        if (buf_.size() > keep * 4) buf_.erase(buf_.begin(), buf_.end() - keep);
    }
    void reset() { buf_.assign(size_t(Analyzer::kWindow) * 2, 0.f); }
    const float* window() const { return buf_.data() + buf_.size() - size_t(Analyzer::kWindow) * 2; }

private:
    std::vector<float> buf_;
};

struct SongMap;
class LiveStructure;

// Drives the analysis of one PCM stream twice: at "now" and `lookahead` seconds in the future,
// so effects can prepare for beats before they are audible (e.g. launch fireworks rockets early).
class PcmFeeder {
public:
    explicit PcmFeeder(double lookahead_s = 2.0, int rate = 44100, float sensitivity = 1.f);
    // A file analysed as a whole (see structure.hpp), playing from stream time `start` at song position
    // `offset`. Without one (live sources, or until it is ready) the structure is followed live.
    void add_song_map(double start, double offset, std::shared_ptr<const SongMap> map);
    void set_sensitivity(float s) { now_an_.set_sensitivity(s); ahead_an_.set_sensitivity(s); }
    void reset();
    void append(const float* stereo, size_t frames);  // newly decoded audio
    // frames decoded beyond "now" (how far the look-ahead can reach)
    long long buffered() const { return (long long)(q_.size() / 2); }
    long long lookahead_frames() const { return look_; }
    // Advance to `now_frames` (total frames since stream start), analyse both positions and fill
    // `out` incl. the upcoming beats. Returns false if there was no audio for "now" any more.
    bool step(long long now_frames, double dt, double t, Analysis& out);

private:
    int rate_;
    long long look_;
    std::deque<float> q_;  // decoded samples from the "now" position onwards
    long long now_pos_ = 0, ahead_pos_ = 0;
    PcmWindow now_win_, ahead_win_;
    Analyzer now_an_, ahead_an_;
    Analysis ahead_;
    struct Beat { double t; float s, bass, len, tone; bool open; };
    std::deque<Beat> beats_;  // upcoming beats
    std::unique_ptr<LiveStructure> live_;
    struct Song { double start, offset; std::shared_ptr<const SongMap> map; };
    std::vector<Song> songs_;
    double ahead_t_ = 0;
public:
    ~PcmFeeder();
};

}  // namespace visualtv::viz
