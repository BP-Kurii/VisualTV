// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "settings.hpp"

#include <QSettings>

AppSettings AppSettings::load() {
    QSettings s;
    AppSettings a;
    a.interval = s.value("play/interval", a.interval).toInt();
    a.crossfade = s.value("play/crossfade", a.crossfade).toInt();
    a.normalize = s.value("play/normalize", a.normalize).toBool();
    a.series = s.value("play/series", a.series).toBool();
    a.resume = s.value("play/resume", a.resume).toBool();
    a.slideVideo = s.value("slides/video", a.slideVideo).toBool();
    a.slideMusic = s.value("slides/music", a.slideMusic).toInt();
    a.slideMusicDir = s.value("slides/musicDir").toString();
    a.photoCaptions = s.value("photos/captions", a.photoCaptions).toBool();
    a.placesOnline = s.value("photos/placesOnline", a.placesOnline).toBool();
    a.screenAudio = s.value("screen/audio", a.screenAudio).toBool();
    a.pcMute = s.value("pcsound/mute", a.pcMute).toBool();
    a.mirrorMode = s.value("screen/mode", a.mirrorMode).toInt();
    a.phoneAudio = s.value("phone/enabled", a.phoneAudio).toBool();
    a.phoneAutoTv = s.value("phone/autoTv", a.phoneAutoTv).toBool();
    a.policy = s.value("play/policy", a.policy).toInt();
    a.encoder = s.value("play/encoder", a.encoder).toString();
    a.night = s.value("play/night", a.night).toBool();
    a.subSize = s.value("subs/size", a.subSize).toInt();
    a.subPos = s.value("subs/pos", a.subPos).toInt();
    a.subAuto = s.value("subs/auto", a.subAuto).toBool();
    a.httpPort = s.value("net/port", a.httpPort).toInt();
    a.phoneRemote = s.value("net/remote", a.phoneRemote).toBool();
    return a;
}

void AppSettings::save() const {
    QSettings s;
    s.setValue("play/interval", interval);
    s.setValue("play/crossfade", crossfade);
    s.setValue("play/normalize", normalize);
    s.setValue("play/series", series);
    s.setValue("play/resume", resume);
    s.setValue("slides/video", slideVideo);
    s.setValue("slides/music", slideMusic);
    s.setValue("slides/musicDir", slideMusicDir);
    s.setValue("photos/captions", photoCaptions);
    s.setValue("photos/placesOnline", placesOnline);
    s.setValue("screen/audio", screenAudio);
    s.setValue("pcsound/mute", pcMute);
    s.setValue("screen/mode", mirrorMode);
    s.setValue("phone/enabled", phoneAudio);
    s.setValue("phone/autoTv", phoneAutoTv);
    s.setValue("play/policy", policy);
    s.setValue("play/encoder", encoder);
    s.setValue("play/night", night);
    s.setValue("subs/size", subSize);
    s.setValue("subs/pos", subPos);
    s.setValue("subs/auto", subAuto);
    s.setValue("net/port", httpPort);
    s.setValue("net/remote", phoneRemote);
}

SettingsHub& SettingsHub::instance() {
    static SettingsHub hub;
    return hub;
}

void SettingsHub::update(const AppSettings& s) {
    s.save();
    emit changed(s);
}
