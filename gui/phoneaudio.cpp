// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "phoneaudio.hpp"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDateTime>
#include <QProcess>

namespace {
const char* kSink = "lgcast_phone";
const QString kAgentPath = QStringLiteral("/de/lgcast/btagent");

// pactl with English output (the German one says "Ziel-Eingabe #" instead of "Sink Input #")
QString pactl(const QStringList& args) {
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    p.setProcessEnvironment(env);
    p.start("pactl", args);
    p.waitForFinished(3000);
    return QString::fromUtf8(p.readAllStandardOutput());
}

struct PhoneStream {
    QString id, sinkId, name;
    bool corked = false;
};
// playback streams coming from Bluetooth devices
QList<PhoneStream> phoneStreams() {
    QList<PhoneStream> out;
    PhoneStream cur;
    bool bt = false;
    auto flush = [&] {
        if (bt && !cur.id.isEmpty()) out << cur;
        cur = PhoneStream{};
        bt = false;
    };
    for (const QString& raw : pactl({"list", "sink-inputs"}).split('\n')) {
        const QString l = raw.trimmed();
        if (l.startsWith("Sink Input #")) {
            flush();
            cur.id = l.mid(12);
        } else if (l.startsWith("Sink: ")) cur.sinkId = l.mid(6);
        else if (l.startsWith("Corked: ")) cur.corked = l.endsWith("yes");
        else if (l.startsWith("api.bluez5.address")) bt = true;
        else if (l.startsWith("media.name = ")) cur.name = l.mid(13).remove('"').section(" (codec", 0, 0);
    }
    flush();
    return out;
}

QString sinkIndex(const QString& name) {
    for (const QString& l : pactl({"list", "short", "sinks"}).split('\n'))
        if (l.section('\t', 1, 1) == name) return l.section('\t', 0, 0);
    return {};
}

QDBusMessage bluez(const QString& path, const QString& iface, const QString& method, const QVariantList& args = {}) {
    QDBusMessage m = QDBusMessage::createMethodCall("org.bluez", path, iface, method);
    m.setArguments(args);
    return QDBusConnection::systemBus().call(m);
}
void setAdapter(const QString& prop, const QVariant& v) {
    bluez("/org/bluez/hci0", "org.freedesktop.DBus.Properties", "Set", {"org.bluez.Adapter1", prop, QVariant::fromValue(QDBusVariant(v))});
}
}  // namespace

// ------------------------------------------------------------------ agent ---

BtAgent::BtAgent(PhoneAudio* owner) : QDBusAbstractAdaptor(owner), owner_(owner) {}

bool BtAgent::allow(const QDBusObjectPath& device) {
    // only inside the pairing window the user opened; the phone is then trusted (reconnects without asking)
    if (!owner_->pairing_) return false;
    bluez(device.path(), "org.freedesktop.DBus.Properties", "Set",
          {"org.bluez.Device1", "Trusted", QVariant::fromValue(QDBusVariant(true))});
    return true;
}

static void reject(const QDBusMessage& msg) {
    msg.setDelayedReply(true);
    QDBusConnection::systemBus().send(msg.createErrorReply(QStringLiteral("org.bluez.Error.Rejected"),
                                                           QStringLiteral("Kopplung nur über LG Cast › Handy koppeln")));
}

void BtAgent::RequestConfirmation(const QDBusObjectPath& device, uint passkey, const QDBusMessage& msg) {
    if (!allow(device)) return reject(msg);
    emit owner_->message(QStringLiteral("Handy gekoppelt (Code %1)").arg(passkey, 6, 10, QLatin1Char('0')), false);
}
void BtAgent::RequestAuthorization(const QDBusObjectPath& device, const QDBusMessage& msg) {
    if (!allow(device)) reject(msg);
}
void BtAgent::AuthorizeService(const QDBusObjectPath&, const QString&) {}
uint BtAgent::RequestPasskey(const QDBusObjectPath&) { return 0; }
QString BtAgent::RequestPinCode(const QDBusObjectPath&) { return QStringLiteral("0000"); }

// ------------------------------------------------------------- phone audio ---

PhoneAudio::PhoneAudio(QObject* parent) : QObject(parent) {
    new BtAgent(this);
    poll_.setInterval(2000);
    connect(&poll_, &QTimer::timeout, this, &PhoneAudio::poll);
    pairingEnd_.setSingleShot(true);
    connect(&pairingEnd_, &QTimer::timeout, this, [this] {
        pairing_ = false;
        setAdapter("Discoverable", false);
        registerAgent(false);
        emit message(QStringLiteral("Kopplung beendet – der PC ist für neue Handys nicht mehr sichtbar"), false);
    });
}

PhoneAudio::~PhoneAudio() { setEnabled(false); }

void PhoneAudio::setEnabled(bool on) {
    if (on == enabled_) return;
    enabled_ = on;
    if (on) {
        QProcess::execute("rfkill", {"unblock", "bluetooth"});  // Bluetooth switched off in the panel
        setAdapter("Powered", true);
        ensureSink();
        poll_.start();
        poll();
    } else {
        poll_.stop();
        releaseStreams();
        if (moduleId_ >= 0) pactl({"unload-module", QString::number(moduleId_)});
        moduleId_ = -1;
        if (active_) emit stopped();
        active_ = false;
    }
}

bool PhoneAudio::ensureSink() {
    if (!sinkIndex(kSink).isEmpty()) return true;
    const QString id = pactl({"load-module", "module-null-sink", QStringLiteral("sink_name=%1").arg(kSink),
                              "sink_properties=device.description=LG-Cast-Handy"})
                           .trimmed();
    bool ok = false;
    moduleId_ = id.toInt(&ok);
    if (!ok) moduleId_ = -1;
    return ok;
}

// phone streams back to the normal output (feature switched off)
void PhoneAudio::releaseStreams() {
    const QString def = pactl({"get-default-sink"}).trimmed();
    for (const auto& s : phoneStreams()) pactl({"move-sink-input", s.id, def});
}

void PhoneAudio::poll() {
    if (!ensureSink()) return;
    const QString ours = sinkIndex(kSink);
    bool sound = false;
    QString name;
    for (const auto& s : phoneStreams()) {
        if (s.sinkId != ours) pactl({"move-sink-input", s.id, kSink});  // "locally mute": not on the PC speakers
        if (!s.corked) {
            sound = true;
            name = s.name;
        }
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (sound) {
        lastSound_ = now;
        activeName_ = name;
        if (!active_) {
            active_ = true;
            emit playing(name);
        }
    } else if (active_ && now - lastSound_ > 15000) {  // paused / disconnected for 15 s
        active_ = false;
        emit stopped();
    }
}

void PhoneAudio::registerAgent(bool on) {
    QDBusConnection bus = QDBusConnection::systemBus();
    if (on && !agent_) {
        bus.registerObject(kAgentPath, this, QDBusConnection::ExportAdaptors);
        bluez("/org/bluez", "org.bluez.AgentManager1", "RegisterAgent", {QVariant::fromValue(QDBusObjectPath(kAgentPath)), "DisplayYesNo"});
        bluez("/org/bluez", "org.bluez.AgentManager1", "RequestDefaultAgent", {QVariant::fromValue(QDBusObjectPath(kAgentPath))});
        agent_ = true;
    } else if (!on && agent_) {
        bluez("/org/bluez", "org.bluez.AgentManager1", "UnregisterAgent", {QVariant::fromValue(QDBusObjectPath(kAgentPath))});
        bus.unregisterObject(kAgentPath);
        agent_ = false;
    }
}

void PhoneAudio::startPairing() {
    QProcess::execute("rfkill", {"unblock", "bluetooth"});
    setAdapter("Powered", true);
    registerAgent(true);
    pairing_ = true;
    setAdapter("Pairable", true);
    setAdapter("DiscoverableTimeout", 180u);
    setAdapter("Discoverable", true);
    pairingEnd_.start(180000);
    const QString name = bluez("/org/bluez/hci0", "org.freedesktop.DBus.Properties", "Get", {"org.bluez.Adapter1", "Alias"})
                             .arguments().value(0).value<QDBusVariant>().variant().toString();
    emit message(QStringLiteral("Der PC ist jetzt 3 Minuten als „%1“ sichtbar – am Handy unter Bluetooth koppeln").arg(name), false);
}

QStringList PhoneAudio::pairedPhones() {
    QStringList out;
    QProcess p;
    p.start("bluetoothctl", {"devices", "Paired"});
    p.waitForFinished(3000);
    for (const QString& l : QString::fromUtf8(p.readAllStandardOutput()).split('\n'))
        if (l.startsWith("Device ")) out << l.section(' ', 2);
    return out;
}
