// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// All user settings in one place (keys + defaults). Whoever changes something calls
// SettingsHub::update(); the main window applies it to the controller, all views refresh.
#include <QObject>
#include <QString>

struct AppSettings {
    // playback
    int interval = 8;        // slideshow seconds (0 = manual)
    int crossfade = 5;       // music crossfade seconds (0 = off)
    bool normalize = true;   // loudness normalisation
    bool series = true;      // series mode
    bool resume = true;      // remember film positions
    bool slideVideo = true;  // slideshow as a music video (Ken Burns, beat transitions)
    int slideMusic = 0;      // 0 audio files of the playlist, 1 a folder, 2 no music
    QString slideMusicDir;
    bool photoCaptions = true;  // date + place from the photo's EXIF data
    bool placesOnline = true;   // place names via OpenStreetMap (sends the photo's GPS position)
    bool screenAudio = true;    // screen mirroring with the PC's sound
    bool pcMute = true;         // Windows: PC speakers muted while the TV plays the PC sound
    int mirrorMode = 0;         // screen mirroring: 0 Miracast if possible (else DLNA), 1 always Miracast, 2 always DLNA
    bool phoneAudio = false;    // receive phone sound via Bluetooth (PC = Bluetooth speaker, forwards to the TV)
    bool phoneAutoTv = true;    // … and start the TV as soon as the phone plays
    // video & subtitles
    int policy = 0;          // 0 automatic, 1 always convert, 2 never
    QString encoder = "auto";
    bool night = false;
    int subSize = 1, subPos = 0;
    bool subAuto = true;
    // network
    int httpPort = 52380;    // takes effect after a restart
    bool phoneRemote = true; // web page for the phone (PIN protected)

    static AppSettings load();
    void save() const;
};

class SettingsHub : public QObject {
    Q_OBJECT
public:
    static SettingsHub& instance();
    void update(const AppSettings& s);  // saves and notifies
signals:
    void changed(const AppSettings& s);
};
