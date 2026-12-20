// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Phone sound via Bluetooth: the PC acts as a Bluetooth speaker; the phone's stream is moved to VisualTV's own
// silent output ("VisualTV-Handy") so neither phone nor PC play it – VisualTV forwards it to the TV ("phone:").
//  - pairing window (3 min visible) with an agent that accepts pairings only inside that window
//  - watches the phone streams (PipeWire via pactl): moves them, reports playing / stopped
// Linux (BlueZ + PipeWire/PulseAudio). On Windows this would be the "Bluetooth A2DP sink" API.
// Windows (phoneaudio_win.cpp): not available yet – would use the AudioPlaybackConnection API (Windows 10 2004+).
#include <QObject>
#ifndef _WIN32
#include <QDBusAbstractAdaptor>
#include <QDBusMessage>
#include <QDBusObjectPath>
#endif
#include <QStringList>
#include <QTimer>

class PhoneAudio;

#ifndef _WIN32
class BtAgent : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")
public:
    explicit BtAgent(PhoneAudio* owner);
public slots:
    void Release() {}
    void Cancel() {}
    // outside the pairing window these answer with org.bluez.Error.Rejected (an empty reply would mean "yes")
    void RequestConfirmation(const QDBusObjectPath& device, uint passkey, const QDBusMessage& msg);
    void RequestAuthorization(const QDBusObjectPath& device, const QDBusMessage& msg);
    void AuthorizeService(const QDBusObjectPath& device, const QString& uuid);
    uint RequestPasskey(const QDBusObjectPath& device);
    QString RequestPinCode(const QDBusObjectPath& device);
    void DisplayPasskey(const QDBusObjectPath&, uint, ushort) {}
    void DisplayPinCode(const QDBusObjectPath&, const QString&) {}

private:
    bool allow(const QDBusObjectPath& device);
    PhoneAudio* owner_;
};
#endif

class PhoneAudio : public QObject {
    Q_OBJECT
public:
    explicit PhoneAudio(QObject* parent = nullptr);
    ~PhoneAudio() override;
    void setEnabled(bool on);
    bool enabled() const { return enabled_; }
    void startPairing();               // visible + pairable for 3 minutes
    bool pairingOpen() const { return pairing_; }
    static QStringList pairedPhones();  // names of paired Bluetooth devices
    QString activePhone() const { return activeName_; }
    bool active() const { return active_; }  // a phone is sending sound right now

signals:
    void playing(const QString& phoneName);  // a phone sends sound (not paused)
    void stopped();                          // no sound from a phone for a while
    void message(const QString& text, bool error);

private:
    void poll();
    bool ensureSink();
    void releaseStreams();
    void registerAgent(bool on);

    bool enabled_ = false, pairing_ = false, agent_ = false, active_ = false;
    int moduleId_ = -1;  // our null sink (if we loaded it)
    QString activeName_;
    QTimer poll_, pairingEnd_;
    qint64 lastSound_ = 0;
    friend class BtAgent;
};
