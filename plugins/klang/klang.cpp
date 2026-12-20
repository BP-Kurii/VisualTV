// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Klang – shipped plugin: equalizer, loudness levelling, clearer voices (ffmpeg audio filters).
// The equalizer and its preamp appear in the main window when switched on.
#include "visualtv_sdk.hpp"

using namespace lgsdk;

namespace {

constexpr uint32_t kLive = VT_PARAM_MAIN_WINDOW | VT_PARAM_RESTART;

// 10-band equalizer (ISO octave bands), each band a peaking filter one octave wide
const VtParam kEqParams[] = {
    slider("pre", "Vorverstärkung", -12, 6, 0, 0.5f, "dB", 1, kLive, "Gesamtlautstärke, z. B. etwas leiser, wenn viele Bänder angehoben sind"),
    slider("g31", "31 Hz", -12, 12, 0, 0.5f, "dB", 1, kLive),
    slider("g62", "62 Hz", -12, 12, 0, 0.5f, "dB", 1, kLive),
    slider("g125", "125 Hz", -12, 12, 0, 0.5f, "dB", 1, kLive),
    slider("g250", "250 Hz", -12, 12, 0, 0.5f, "dB", 1, kLive),
    slider("g500", "500 Hz", -12, 12, 0, 0.5f, "dB", 1, kLive),
    slider("g1k", "1 kHz", -12, 12, 0, 0.5f, "dB", 1, kLive),
    slider("g2k", "2 kHz", -12, 12, 0, 0.5f, "dB", 1, kLive),
    slider("g4k", "4 kHz", -12, 12, 0, 0.5f, "dB", 1, kLive),
    slider("g8k", "8 kHz", -12, 12, 0, 0.5f, "dB", 1, kLive),
    slider("g16k", "16 kHz", -12, 12, 0, 0.5f, "dB", 1, kLive),
};
const VtMediaFilter kEq = {
    header(sizeof(VtMediaFilter), "equalizer", "Equalizer",
           "10-Band-Equalizer für Musik und den Ton von Videos – Regler im Hauptfenster"),
    "volume={pre}dB,"
    "equalizer=f=31:t=o:w=1:g={g31},equalizer=f=62:t=o:w=1:g={g62},equalizer=f=125:t=o:w=1:g={g125},"
    "equalizer=f=250:t=o:w=1:g={g250},equalizer=f=500:t=o:w=1:g={g500},equalizer=f=1000:t=o:w=1:g={g1k},"
    "equalizer=f=2000:t=o:w=1:g={g2k},equalizer=f=4000:t=o:w=1:g={g4k},equalizer=f=8000:t=o:w=1:g={g8k},"
    "equalizer=f=16000:t=o:w=1:g={g16k},alimiter=limit=0.97",
    nullptr, VT_FILTER_MUSIC | VT_FILTER_VIDEO, nullptr};

const VtParam kLevelParams[] = {
    slider("gain", "Höchste Anhebung", 2, 30, 12, 1, "×", 0, 0, "Wie stark leise Stellen höchstens angehoben werden"),
};
const VtMediaFilter kLevel = {
    header(sizeof(VtMediaFilter), "dynaudnorm", "Lautheit angleichen",
           "Gleicht laute und leise Stellen laufend an (dynamische Normalisierung)"),
    "dynaudnorm=f=250:g=15:m={gain}", nullptr, VT_FILTER_MUSIC | VT_FILTER_VIDEO, nullptr};

const VtParam kVoiceParams[] = {
    slider("boost", "Anhebung", 1, 9, 4, 0.5f, "dB", 1, 0, "Wie stark der Sprachbereich (1–4 kHz) angehoben wird"),
};
const VtMediaFilter kVoice = {
    header(sizeof(VtMediaFilter), "voice", "Stimmen betonen", "Hebt den Sprachbereich an und nimmt Dröhnen weg – für Filme und Podcasts"),
    "highpass=f=90,equalizer=f=2500:t=o:w=1.6:g={boost},equalizer=f=200:t=o:w=1:g=-2", nullptr, VT_FILTER_MUSIC | VT_FILTER_VIDEO, nullptr};

const VtExtension kExt[] = {
    extension(VT_EXT_MEDIA_FILTER, &kEq, kEqParams, false),
    extension(VT_EXT_MEDIA_FILTER, &kLevel, kLevelParams, false),
    extension(VT_EXT_MEDIA_FILTER, &kVoice, kVoiceParams, false),
};

}  // namespace

VTSDK_PLUGIN(plugin_info("de.visualtv.klang", "Klang", kExt)
                 .version("1.0")
                 .author("Patrick Baumgartner")
                 .released("2026-11-07")
                 .about("Equalizer, Lautheit angleichen und Stimmen betonen. Eingeschaltete Filter wandeln den Ton um "
                        "(MP3-Dateien werden dann nicht mehr direkt gesendet).")
                 .license_("Apache-2.0"))
