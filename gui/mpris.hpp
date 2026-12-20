// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// MPRIS2 (org.mpris.MediaPlayer2) on the session bus: media keys of any keyboard,
// the COSMIC sound applet and tools like playerctl can control VisualTV.
// Windows (mpris_win.cpp): the same class, driven by the keyboard's media keys instead.
#include <QObject>
#ifndef _WIN32
#include <QDBusAbstractAdaptor>
#include <QDBusObjectPath>
#endif
#include <QStringList>
#include <QVariantMap>

class Mpris : public QObject {
    Q_OBJECT
public:
    explicit Mpris(QObject* parent = nullptr);
    bool registered() const { return registered_; }

    // state pushed from the GUI
    void setStatus(const QString& playbackStatus);  // Playing / Paused / Stopped
    void setTrack(const QString& title, const QString& path, double durationSec, const QString& artPath);
    void setPosition(double sec) { positionUs_ = qint64(qMax(0.0, sec) * 1e6); }
    void setVolume(int v);
    void setLoop(bool on);

    // read by the adaptors
    QString playbackStatus() const { return status_; }
    QVariantMap metadata() const { return metadata_; }
    qint64 positionUs() const { return positionUs_; }
    double volume() const { return volume_; }
    bool loop() const { return loop_; }
    bool canSeek() const { return canSeek_; }

signals:
    void raiseRequested();
    void quitRequested();
    void playRequested();
    void pauseRequested();
    void playPauseRequested();
    void stopRequested();
    void nextRequested();
    void prevRequested();
    void seekRelRequested(double sec);
    void seekAbsRequested(double sec);
    void volumeRequested(int v);
    void loopRequested(bool on);
    void openRequested(const QStringList& files);

private:
    void changed(const QVariantMap& props);
    QString status_ = QStringLiteral("Stopped");
    QVariantMap metadata_;
    qint64 positionUs_ = 0;
    double volume_ = 0;
    bool loop_ = false, canSeek_ = false, registered_ = false;
    int trackNo_ = 0;
#ifdef _WIN32
    void grabKeys(bool on);  // media keys only while something plays
    class QAbstractNativeEventFilter* filter_ = nullptr;
    bool grabbed_ = false;
#endif
};

#ifndef _WIN32
class MprisRootAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ canQuit)
    Q_PROPERTY(bool CanRaise READ canRaise)
    Q_PROPERTY(bool HasTrackList READ hasTrackList)
    Q_PROPERTY(QString Identity READ identity)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry)
    Q_PROPERTY(QStringList SupportedUriSchemes READ uriSchemes)
    Q_PROPERTY(QStringList SupportedMimeTypes READ mimeTypes)
public:
    explicit MprisRootAdaptor(Mpris* m) : QDBusAbstractAdaptor(m), m_(m) {}
    bool canQuit() const { return true; }
    bool canRaise() const { return true; }
    bool hasTrackList() const { return false; }
    QString identity() const { return QStringLiteral("VisualTV"); }
    QString desktopEntry() const { return QStringLiteral("visualtv-gui"); }
    QStringList uriSchemes() const { return {QStringLiteral("file")}; }
    QStringList mimeTypes() const;
public slots:
    void Raise() { emit m_->raiseRequested(); }
    void Quit() { emit m_->quitRequested(); }

private:
    Mpris* m_;
};

class MprisPlayerAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(QString LoopStatus READ loopStatus WRITE setLoopStatus)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(bool Shuffle READ shuffle WRITE setShuffle)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double MinimumRate READ rate)
    Q_PROPERTY(double MaximumRate READ rate)
    Q_PROPERTY(bool CanGoNext READ yes)
    Q_PROPERTY(bool CanGoPrevious READ yes)
    Q_PROPERTY(bool CanPlay READ yes)
    Q_PROPERTY(bool CanPause READ yes)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ yes)
public:
    explicit MprisPlayerAdaptor(Mpris* m) : QDBusAbstractAdaptor(m), m_(m) {}
    QString playbackStatus() const { return m_->playbackStatus(); }
    QString loopStatus() const { return m_->loop() ? QStringLiteral("Playlist") : QStringLiteral("None"); }
    void setLoopStatus(const QString& s) { emit m_->loopRequested(s != QLatin1String("None")); }
    double rate() const { return 1.0; }
    void setRate(double) {}
    bool shuffle() const { return false; }
    void setShuffle(bool) {}
    QVariantMap metadata() const { return m_->metadata(); }
    double volume() const { return m_->volume(); }
    void setVolume(double v) { emit m_->volumeRequested(int(qBound(0.0, v, 1.0) * 100 + 0.5)); }
    qlonglong position() const { return m_->positionUs(); }
    bool yes() const { return true; }
    bool canSeek() const { return m_->canSeek(); }
public slots:
    void Next() { emit m_->nextRequested(); }
    void Previous() { emit m_->prevRequested(); }
    void Pause() { emit m_->pauseRequested(); }
    void PlayPause() { emit m_->playPauseRequested(); }
    void Stop() { emit m_->stopRequested(); }
    void Play() { emit m_->playRequested(); }
    void Seek(qlonglong offsetUs) { emit m_->seekRelRequested(offsetUs / 1e6); }
    void SetPosition(const QDBusObjectPath&, qlonglong posUs) { emit m_->seekAbsRequested(posUs / 1e6); }
    void OpenUri(const QString& uri);
signals:
    void Seeked(qlonglong position);

private:
    Mpris* m_;
};
#endif  // !_WIN32
