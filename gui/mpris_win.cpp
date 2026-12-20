// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Windows counterpart of mpris.cpp: the keyboard's media keys (play/pause, stop, next, previous) control
// VisualTV while it plays something. Registered as global hotkeys only during playback, so other players
// get their keys back as soon as VisualTV stops.
#include "mpris.hpp"

#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <windows.h>

namespace {
enum { kPlayPause = 0x4C01, kStop, kNext, kPrev };

class MediaKeyFilter : public QAbstractNativeEventFilter {
public:
    explicit MediaKeyFilter(Mpris* m) : m_(m) {}
    bool nativeEventFilter(const QByteArray& type, void* message, qintptr*) override {
        if (type != "windows_generic_MSG") return false;
        const MSG* msg = static_cast<const MSG*>(message);
        if (msg->message != WM_HOTKEY) return false;
        switch (int(msg->wParam)) {
        case kPlayPause: emit m_->playPauseRequested(); return true;
        case kStop: emit m_->stopRequested(); return true;
        case kNext: emit m_->nextRequested(); return true;
        case kPrev: emit m_->prevRequested(); return true;
        default: return false;
        }
    }

private:
    Mpris* m_;
};
}  // namespace

Mpris::Mpris(QObject* parent) : QObject(parent) {
    filter_ = new MediaKeyFilter(this);
    QCoreApplication::instance()->installNativeEventFilter(filter_);
    registered_ = true;
}

void Mpris::grabKeys(bool on) {
    if (on == grabbed_) return;
    grabbed_ = on;
    const struct { int id; UINT vk; } keys[] = {
        {kPlayPause, VK_MEDIA_PLAY_PAUSE}, {kStop, VK_MEDIA_STOP}, {kNext, VK_MEDIA_NEXT_TRACK}, {kPrev, VK_MEDIA_PREV_TRACK}};
    for (const auto& k : keys) {
        if (on) RegisterHotKey(nullptr, k.id, MOD_NOREPEAT, k.vk);  // fails quietly if another app holds the key
        else UnregisterHotKey(nullptr, k.id);
    }
}

void Mpris::setStatus(const QString& playbackStatus) {
    status_ = playbackStatus;
    grabKeys(playbackStatus != QLatin1String("Stopped"));
}

void Mpris::setTrack(const QString& title, const QString& path, double durationSec, const QString& artPath) {
    metadata_ = {{"title", title}, {"path", path}, {"length", durationSec}, {"art", artPath}};
    canSeek_ = durationSec > 0;
    ++trackNo_;
}

void Mpris::setVolume(int v) { volume_ = v / 100.0; }
void Mpris::setLoop(bool on) { loop_ = on; }
void Mpris::changed(const QVariantMap&) {}
