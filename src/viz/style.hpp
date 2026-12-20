// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Dance style of a song, for the dance-floor visualization: from the genre tag if there is one, else estimated
// from the audio – tempo (autocorrelation of onsets), how busy the hi-hats are on the 8ths, offbeat percussion,
// share of sub-bass and highs. Decoded once per file in the background and cached.
#include <optional>
#include <string>

namespace visualtv::viz {

enum class DanceStyle {
    Club = 0, Breakdance = 1, Latin = 2, Tango = 3, Headbang = 4, Slow = 5, Jumpstyle = 6, Pop = 7,
    Band = 8,       // rock band on stage: drummer, guitarist, bassist, singer at the mic stand
    Rap = 9,        // rapper(s) with the mic at the mouth, bouncing down, the free arm chopping up and down
    Classical = 10, // ballet: port de bras, arabesque, pirouette, grand jeté
    Kawaii = 11,    // kawaii metal: idols doing cute moves, switching to headbanging
    Eurodance = 12, // 90s dance: aerobic-like moves of a singer, a rapper and two backing dancers
    Bhangra = 13,   // punjabi: bouncing shoulders, arms up with twisting hands, hops on one leg
    Hakken = 14,    // gabber / happy hardcore: very fast footwork, the upper body nearly still
    RockNRoll = 15, // jive couples: kicks, rock steps, she spins under his arm, lifts on the drop
    Schunkeln = 16, // schlager / volksmusik: a row swaying arm in arm, or a polonaise snaking over the floor
    Disco = 17,     // 70s disco: the pointing finger, hustle, bump, bus stop
    Twist = 18      // early 60s: the twist (down low and up again), go-go moves – swim, monkey, pony, hitchhike, watusi
};
constexpr int kDanceStyles = 19;

struct SongStyle {
    DanceStyle style = DanceStyle::Club;
    float bpm = 0;            // estimated tempo (70 … 180)
    bool from_tag = false;    // decided by the genre (tag or online)
    int year = 0;             // first release (online lookup, 0 unknown)
    // the measured features (also for tuning): 8th-note hi-hat activity, offbeat/onbeat percussion, shares;
    // flat / jitter: spectral flatness and frame-to-frame change of the 1–5 kHz band (distorted guitars: flat, steady)
    float hat8 = 0, offbeat = 0, sub = 0, high = 0, flat = 0, jitter = 1;
};

// Analyses (or loads from the cache) the whole file; nullopt if it can't be decoded. online: a missing genre tag
// is looked up (songinfo.hpp, MusicBrainz, cached).
std::optional<SongStyle> song_style(const std::string& path, bool online = false);
// The dance style a genre name stands for (nullopt if it says nothing about dancing).
std::optional<DanceStyle> style_from_genre(const std::string& genre);
// The rules (exposed for testing): genre text may be empty.
DanceStyle classify_style(const SongStyle& features, const std::string& genre, bool* from_tag = nullptr);

}  // namespace visualtv::viz
