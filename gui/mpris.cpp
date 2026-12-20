// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "mpris.hpp"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QFileInfo>
#include <QUrl>
#include <unistd.h>

static const char* kPath = "/org/mpris/MediaPlayer2";

Mpris::Mpris(QObject* parent) : QObject(parent) {
    new MprisRootAdaptor(this);
    new MprisPlayerAdaptor(this);
    auto bus = QDBusConnection::sessionBus();
    registered_ = bus.registerObject(kPath, this) &&
                  bus.registerService(QStringLiteral("org.mpris.MediaPlayer2.visualtv"));
}

void Mpris::changed(const QVariantMap& props) {
    if (!registered_) return;
    QDBusMessage sig = QDBusMessage::createSignal(kPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                  QStringLiteral("PropertiesChanged"));
    sig << QStringLiteral("org.mpris.MediaPlayer2.Player") << props << QStringList();
    QDBusConnection::sessionBus().send(sig);
}

void Mpris::setStatus(const QString& s) {
    if (s == status_) return;
    status_ = s;
    changed({{QStringLiteral("PlaybackStatus"), s}});
}

void Mpris::setTrack(const QString& title, const QString& path, double durationSec, const QString& artPath) {
    QVariantMap m;
    m[QStringLiteral("mpris:trackid")] = QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/visualtv/track/%1").arg(++trackNo_)));
    m[QStringLiteral("xesam:title")] = title;
    m[QStringLiteral("xesam:url")] = QUrl::fromLocalFile(path).toString();
    if (durationSec > 0) m[QStringLiteral("mpris:length")] = qlonglong(durationSec * 1e6);
    if (!artPath.isEmpty()) m[QStringLiteral("mpris:artUrl")] = QUrl::fromLocalFile(artPath).toString();
    metadata_ = m;
    canSeek_ = durationSec > 0;
    changed({{QStringLiteral("Metadata"), metadata_}, {QStringLiteral("CanSeek"), canSeek_}});
}

void Mpris::setVolume(int v) {
    double nv = v < 0 ? 0 : v / 100.0;
    if (qFuzzyCompare(nv + 1, volume_ + 1)) return;
    volume_ = nv;
    changed({{QStringLiteral("Volume"), volume_}});
}

void Mpris::setLoop(bool on) {
    if (on == loop_) return;
    loop_ = on;
    changed({{QStringLiteral("LoopStatus"), on ? QStringLiteral("Playlist") : QStringLiteral("None")}});
}

QStringList MprisRootAdaptor::mimeTypes() const {
    return {"image/jpeg", "image/png", "image/webp", "image/avif", "video/mp4", "video/mpeg", "video/x-matroska",
            "video/x-msvideo", "video/webm", "audio/mpeg", "audio/x-wav", "audio/flac"};
}

void MprisPlayerAdaptor::OpenUri(const QString& uri) {
    QUrl u(uri);
    if (u.isLocalFile()) emit m_->openRequested({u.toLocalFile()});
}
