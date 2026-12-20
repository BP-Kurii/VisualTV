// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <QColor>
#include <QSize>
#include <QStringList>

// User settings for the music visualization (persisted in QSettings "viz/…").
struct VizConfig {
    bool enabled = true;
    QString mode = QStringLiteral("cycle");  // fixed | random | cycle
    QString preset = QStringLiteral("tunnel");
    QStringList pool;                        // enabled effects (random/cycle)
    int cycleSeconds = 30;
    QSize resolution{1280, 720};
    int fps = 30;
    QString palette = QStringLiteral("theme");
    double sensitivity = 1.0;
    QString quality = QStringLiteral("balanced");  // fast | balanced | high
    bool title = true;
    bool cover = true;      // album cover flies in with the title
    bool karaoke = true;    // synced lyrics from .lrc files next to the songs
    bool lyricsOnline = true;  // missing lyrics from lrclib.net
    bool songInfoOnline = false;  // genre / year from MusicBrainz for songs without tags and radio titles (dance style)
    bool stereo = false;                      // 3D on/off
    QString stereoFormat = QStringLiteral("tab");  // tab | sbs
    double depth = 0.6;                       // 0.1 … 1.0
    bool drops = true;                        // detect and stage drops
    QStringList dropStyles;                   // enabled drop styles (random choice per drop)
    // live sources: how far the analysis looks ahead (s). More = drops and build-ups shown better, but the
    // picture and sound reach the TV that much later. 0 = as little as possible (internally 0.6 s).
    int lookRadio = 10, lookPc = 3, lookPhone = 3;
    // soft start: the first seconds of every stream at lower quality – the TV fills its buffer without the sound
    // stuttering (costs some blocky picture during these seconds). 0 = off.
    int rampSeconds = 10;

    static VizConfig load();
    void save() const;
    // visualtv-viz options (without --input/--ss); empty list if disabled.
    QStringList toArgs(const QColor& accent1, const QColor& accent2) const;
};

struct VizEffectEntry {
    QString id, name, description;
};
QList<VizEffectEntry> vizEffects();
QList<QPair<QString, QString>> vizPalettes();  // id, German name
struct DropStyleEntry { QString id, name, description; bool defaultOn; };
QList<DropStyleEntry> vizDropStyles();
