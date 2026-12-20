// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Song structure for the visualizations: where the music is calm, where it builds up, where the bass drops
// back in, single accents in calm parts, and how intense each moment is relative to the song.
//
// Files are analysed as a whole before playback (song_features + segment); live sources (radio, PC sound,
// phone) only have the last minutes plus the look-ahead (LiveStructure). Both fill the same Analysis fields.
#include "viz/analyzer.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace visualtv::viz {

// Per-hop audio features (dB): low end (40–160 Hz), loudness, highs (2–8 kHz).
struct StructFeatures {
    double step = 0.05;  // seconds per value
    double delay = 0;    // the analysis window ends at a value's time: an onset shows up this much later
    std::vector<float> bass, loud, high;
    void push(float bass_raw, float rms_raw, float hi_raw);
    size_t size() const { return bass.size(); }
};

struct SongMap {
    // a stretch without bass and the moment it comes back. kind: 0 short pause (fill), 1 break, 2 big drop
    struct Drop {
        double brk = 0, impact = -1, build = -1;  // build: start of the build-up (-1 none)
        int kind = 1;
        float strength = 0.7f;
    };
    double t0 = 0, step = 0.05;   // time of the first value
    std::vector<float> energy;    // 0 calm … 1 full groove, relative to this song
    std::vector<Drop> drops;      // in time order; the last one may still be open (live: impact = -1)
    std::vector<std::pair<double, float>> accents;  // single hits in calm parts: time, strength
    std::vector<std::pair<double, double>> calm;    // calm stretches (no bass ≥ 3 s): start, end (-1 = open)
    double end() const { return t0 + step * double(energy.size()); }
};

// Segments a feature series. `complete`: the whole song (an open stretch at the end is the outro).
SongMap segment(const StructFeatures& f, double t0, bool complete);

// Whole-file features: decoded once with ffmpeg and cached (seeking restarts the visualization).
std::optional<StructFeatures> song_features(const std::string& path);

// Structure fields of `a` at stream time t. The map's times are song-local: stream time = local + shift.
// `known_until`: stream time up to which the audio is analysed (live: now + look-ahead).
void apply_structure(const SongMap& m, double t, double shift, double dt, double known_until, Analysis& a);

// Live sources: keeps the last minutes of features (fed from the look-ahead analysis) and re-segments them.
class LiveStructure {
public:
    void reset() { *this = LiveStructure(); }
    void feed(double t, float bass_raw, float rms_raw, float hi_raw);  // t = time of these features
    void fill(double t, double dt, Analysis& a);

private:
    StructFeatures f_;
    double t0_ = -1, last_t_ = -1, segmented_at_ = -1;
    float acc_[3] = {0, 0, 0};
    int acc_n_ = 0;
    double hop_start_ = -1;
    SongMap map_;
};

}  // namespace visualtv::viz
