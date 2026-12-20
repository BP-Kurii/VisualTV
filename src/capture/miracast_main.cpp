// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// visualtv-miracast – mirrors the PC screen to a Miracast (Wi-Fi Display) TV with low delay.
//
//  1. Wi-Fi Direct via NetworkManager (D-Bus): find the TV, connect as a WFD *source*.
//  2. RTSP control on port 7236 (Wi-Fi Display spec): M1–M7 capability exchange and start, keep-alive,
//     teardown. The TV connects to us.
//  3. Picture + sound: visualtv-capture sends MPEG-TS over RTP/UDP to the TV (H.264 constrained baseline, AAC).
//
//   visualtv-miracast --name "[TV][LG]55LA9659-ZA" [--audio 1] [--encoder auto]     (stops on SIGTERM/SIGINT)
// Prints status lines "STATUS: …" for the GUI. Linux only (Windows has its own Miracast API).
// Exit codes (the GUI falls back to DLNA for the "not available" ones):
//   0 ended normally · 10 no Wi-Fi Direct capable card · 11 port 7236 busy · 12 TV not found via Wi-Fi Direct
//   13 Wi-Fi Direct connection refused · 14 TV didn't connect (not confirmed on the TV?) · 15 capture ended
enum Exit { kOk = 0, kNoP2p = 10, kPortBusy = 11, kNotFound = 12, kRefused = 13, kNoAnswer = 14, kCaptureEnded = 15 };
#include "util.hpp"
#include "i18n.hpp"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QHostAddress>
#include <QProcess>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <csignal>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

using NMSettings = QMap<QString, QVariantMap>;
Q_DECLARE_METATYPE(NMSettings)

namespace {
const QString kNM = QStringLiteral("org.freedesktop.NetworkManager");
const QString kNMPath = QStringLiteral("/org/freedesktop/NetworkManager");
// WFD information element of a *source*: subelement 0 (device info), length 6: device info 0x0010 = type
// source + session available (bit 7 would mean "prefers TDLS" – not wanted), RTSP control port 7236 (0x1c44),
// max. throughput 200 Mbit/s (0x00c8)
const QByteArray kSourceIEs = QByteArray::fromHex("00000600101c4400c8");

int g_sigfd[2];

// user-visible text in the chosen language (the status keywords FEHLER/ENDE/SPIEGELT stay: the GUI parses them)
QString tx(const char* id) { return QString::fromUtf8(visualtv::i18n::tr(id)); }

void status(const QString& s) {
    std::printf("STATUS: %s\n", qPrintable(s));
    std::fflush(stdout);
}

QVariant prop(const QString& path, const QString& iface, const QString& name) {
    QDBusMessage m = QDBusMessage::createMethodCall(kNM, path, "org.freedesktop.DBus.Properties", "Get");
    m.setArguments({iface, name});
    QDBusMessage r = QDBusConnection::systemBus().call(m);
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty()) return {};
    return r.arguments().first().value<QDBusVariant>().variant();
}

QList<QDBusObjectPath> paths(const QVariant& v) {
    QList<QDBusObjectPath> out;
    const QDBusArgument a = v.value<QDBusArgument>();
    a.beginArray();
    while (!a.atEnd()) {
        QDBusObjectPath p;
        a >> p;
        out << p;
    }
    a.endArray();
    return out;
}

// --------------------------------------------------------------- RTSP ---
struct Rtsp {
    QString first;                // request line or status line
    QMap<QString, QString> hdr;   // lower-case keys
    QString body;
    int cseq() const { return hdr.value("cseq").toInt(); }
    bool isResponse() const { return first.startsWith("RTSP/"); }
    QString method() const { return first.section(' ', 0, 0); }
};

class Session : public QObject {
public:
    Session(QString name, bool audio, QString encoder, int findSeconds)
        : name_(std::move(name)), encoder_(std::move(encoder)), audio_(audio), findSeconds_(findSeconds) {}

    int start() {  // 0 = running, else an exit code
        if (!server_.listen(QHostAddress::AnyIPv4, 7236)) {
            status(QStringLiteral("FEHLER ") + tx("capture.miracast.port_busy"));
            return kPortBusy;
        }
        connect(&server_, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* s = server_.nextPendingConnection();
            if (sock_) { s->close(); return; }  // one TV at a time
            sock_ = s;
            sinkIp_ = s->peerAddress().toString();
            localIp_ = s->localAddress().toString();
            status(tx("capture.miracast.tv_connected").arg(sinkIp_));
            connect(s, &QTcpSocket::readyRead, this, &Session::onData);
            connect(s, &QTcpSocket::disconnected, this, [this] {
                status(QStringLiteral("ENDE ") + tx("capture.miracast.tv_ended_connection"));
                QCoreApplication::exit(0);
            });
            request("OPTIONS", "*", {{"Require", "org.wfa.wfd1.0"}});  // M1
        });
        return p2pConnect() ? 0 : int(kNoP2p);
    }

    void stop() {
        if (sock_ && sock_->state() == QAbstractSocket::ConnectedState) {
            request("SET_PARAMETER", "rtsp://localhost/wfd1.0", {}, "wfd_trigger_method: TEARDOWN\r\n");  // M5 teardown
            sock_->waitForBytesWritten(300);
        }
        if (capture_.state() != QProcess::NotRunning) {
            capture_.terminate();
            capture_.waitForFinished(3000);
        }
        if (!active_.isEmpty()) {
            QDBusMessage m = QDBusMessage::createMethodCall(kNM, kNMPath, kNM, "DeactivateConnection");
            m.setArguments({QVariant::fromValue(QDBusObjectPath(active_))});
            QDBusConnection::systemBus().call(m);
        }
    }

private:
    // ------------------------------------------------ Wi-Fi Direct ---
    QString p2pDevice() {
        QDBusMessage m = QDBusMessage::createMethodCall(kNM, kNMPath, kNM, "GetDevices");
        QDBusReply<QList<QDBusObjectPath>> r = QDBusConnection::systemBus().call(m);
        for (const auto& d : r.value())
            if (prop(d.path(), "org.freedesktop.NetworkManager.Device", "DeviceType").toUInt() == 30) return d.path();  // WIFI_P2P
        return {};
    }

    bool p2pConnect() {
        dev_ = p2pDevice();
        if (dev_.isEmpty()) {
            status(QStringLiteral("FEHLER ") + tx("capture.miracast.no_p2p_card"));
            return false;
        }
        QDBusMessage m = QDBusMessage::createMethodCall(kNM, dev_, "org.freedesktop.NetworkManager.Device.WifiP2P", "StartFind");
        m.setArguments({QVariantMap{{"timeout", 30}}});
        QDBusConnection::systemBus().call(m);
        status(tx("capture.miracast.searching").arg(name_));
        findTimer_.setInterval(1000);
        connect(&findTimer_, &QTimer::timeout, this, &Session::lookForPeer);
        findTimer_.start();
        return true;
    }

    void lookForPeer() {
        if (++findTries_ > findSeconds_) {
            findTimer_.stop();
            status(QStringLiteral("FEHLER ") + tx("capture.miracast.not_found").arg(name_));
            QCoreApplication::exit(kNotFound);
            return;
        }
        for (const auto& p : paths(prop(dev_, "org.freedesktop.NetworkManager.Device.WifiP2P", "Peers"))) {
            if (prop(p.path(), "org.freedesktop.NetworkManager.WifiP2PPeer", "Name").toString() != name_) continue;
            findTimer_.stop();
            const QString mac = prop(p.path(), "org.freedesktop.NetworkManager.WifiP2PPeer", "HwAddress").toString();
            // end our own search first – NetworkManager starts its own for the connection, and a search still
            // running blocks it ("Reject scan trigger since one is already pending": nothing happens)
            QDBusConnection::systemBus().call(
                QDBusMessage::createMethodCall(kNM, dev_, "org.freedesktop.NetworkManager.Device.WifiP2P", "StopFind"));
            NMSettings s;
            s["connection"] = QVariantMap{{"type", "wifi-p2p"}, {"id", "VisualTV Miracast"}, {"autoconnect", false}};
            s["wifi-p2p"] = QVariantMap{{"peer", mac}, {"wfd-ies", kSourceIEs}};
            s["ipv4"] = QVariantMap{{"method", "auto"}};
            s["ipv6"] = QVariantMap{{"method", "ignore"}};
            QDBusMessage m = QDBusMessage::createMethodCall(kNM, kNMPath, kNM, "AddAndActivateConnection2");
            m.setArguments({QVariant::fromValue(s), QVariant::fromValue(QDBusObjectPath(dev_)), QVariant::fromValue(QDBusObjectPath("/")),
                            QVariantMap{{"persist", "volatile"}}});
            QDBusMessage r = QDBusConnection::systemBus().call(m);
            if (r.type() != QDBusMessage::ReplyMessage) {
                status(QStringLiteral("FEHLER ") + tx("capture.miracast.p2p_rejected").arg(r.errorMessage()));
                QCoreApplication::exit(kRefused);
                return;
            }
            active_ = r.arguments().value(1).value<QDBusObjectPath>().path();
            status(tx("capture.miracast.connecting"));
            QTimer::singleShot(60000, this, [this] {
                if (!sock_) {
                    status(QStringLiteral("FEHLER ") + tx("capture.miracast.no_answer"));
                    QCoreApplication::exit(kNoAnswer);
                }
            });
            return;
        }
    }

    // ------------------------------------------------------- RTSP ---
    void send(const QString& first, const QList<QPair<QString, QString>>& headers, const QString& body, int cseq) {
        QString msg = first + "\r\nCSeq: " + QString::number(cseq) + "\r\n";
        for (const auto& h : headers) msg += h.first + ": " + h.second + "\r\n";
        if (!body.isEmpty()) msg += "Content-Type: text/parameters\r\nContent-Length: " + QString::number(body.toUtf8().size()) + "\r\n";
        msg += "\r\n" + body;
        sock_->write(msg.toUtf8());
        if (std::getenv("VISUALTV_RTSP_DEBUG")) std::fprintf(stderr, ">>> %s\n", qPrintable(msg));
    }
    void request(const QString& method, const QString& url, const QList<QPair<QString, QString>>& headers = {},
                 const QString& body = {}) {
        const int c = ++cseq_;
        pending_[c] = method + (body.contains("TEARDOWN") ? "-teardown" : body.contains("SETUP") ? "-setup" : "");
        send(method + " " + url + " RTSP/1.0", headers, body, c);
    }
    void reply(const Rtsp& rq, const QList<QPair<QString, QString>>& headers = {}, const QString& body = {}) {
        send("RTSP/1.0 200 OK", headers, body, rq.cseq());
    }

    void onData() {
        buf_ += sock_->readAll();
        while (true) {
            const int end = buf_.indexOf("\r\n\r\n");
            if (end < 0) return;
            Rtsp m;
            const QStringList lines = QString::fromUtf8(buf_.left(end)).split("\r\n");
            m.first = lines.value(0);
            for (int i = 1; i < lines.size(); ++i) {
                const int c = lines[i].indexOf(':');
                if (c > 0) m.hdr[lines[i].left(c).trimmed().toLower()] = lines[i].mid(c + 1).trimmed();
            }
            const int len = m.hdr.value("content-length").toInt();
            if (buf_.size() < end + 4 + len) return;  // body not complete yet
            m.body = QString::fromUtf8(buf_.mid(end + 4, len));
            buf_.remove(0, end + 4 + len);
            if (std::getenv("VISUALTV_RTSP_DEBUG")) std::fprintf(stderr, "<<< %s\n%s\n", qPrintable(m.first), qPrintable(m.body));
            handle(m);
        }
    }

    static QString param(const QString& body, const QString& key) {
        for (const QString& l : body.split("\r\n"))
            if (l.startsWith(key + ":")) return l.mid(key.size() + 1).trimmed();
        return {};
    }

    void handle(const Rtsp& m) {
        if (m.isResponse()) {
            const QString what = pending_.take(m.cseq());
            const bool ok = m.first.contains(" 200 ");
            if (what == "GET_PARAMETER" && ok && !sinkCaps_) {  // M3 answer: what the TV can do
                sinkCaps_ = true;
                chooseFormats(m.body);
                request("SET_PARAMETER", "rtsp://localhost/wfd1.0", {}, m4Body());  // M4
            } else if (what == "SET_PARAMETER" && ok && !triggered_) {  // M4 accepted → M5: please SETUP
                triggered_ = true;
                request("SET_PARAMETER", "rtsp://localhost/wfd1.0", {}, "wfd_trigger_method: SETUP\r\n");
            } else if (!ok) {
                status(QStringLiteral("FEHLER ") + tx("capture.miracast.tv_refuses").arg(m.first, what));
            }
            return;
        }
        const QString meth = m.method();
        if (meth == "OPTIONS") {  // M2
            reply(m, {{"Public", "org.wfa.wfd1.0, SETUP, TEARDOWN, PLAY, PAUSE, GET_PARAMETER, SET_PARAMETER"}});
            if (!askedCaps_) {
                askedCaps_ = true;
                request("GET_PARAMETER", "rtsp://localhost/wfd1.0", {},
                        "wfd_video_formats\r\nwfd_audio_codecs\r\nwfd_client_rtp_ports\r\n");  // M3
            }
        } else if (meth == "SETUP") {  // M6
            const QString tr = m.hdr.value("transport");
            const int cp = tr.section("client_port=", 1).section(QRegularExpression("[-;]"), 0, 0).toInt();
            if (cp > 0) rtpPort_ = cp;
            reply(m, {{"Session", session_ + ";timeout=30"},
                      {"Transport", QStringLiteral("RTP/AVP/UDP;unicast;client_port=%1;server_port=19998-19999").arg(rtpPort_)}});
        } else if (meth == "PLAY") {  // M7 → stream
            reply(m, {{"Session", session_}});
            startStream();
        } else if (meth == "TEARDOWN") {
            reply(m, {{"Session", session_}});
            status(QStringLiteral("ENDE ") + tx("capture.miracast.ended_on_tv"));
            QTimer::singleShot(200, [] { QCoreApplication::exit(0); });
        } else {  // GET/SET_PARAMETER from the TV (keep-alive, IDR request, …): just acknowledge
            reply(m);
        }
    }

    void chooseFormats(const QString& caps) {
        // wfd_video_formats: native pref profiles levels CEA VESA HH ...; CEA bit 7 = 1080p30, bit 5 = 720p30
        const QString vf = param(caps, "wfd_video_formats");
        bool okCea = false;
        const uint cea = vf.section(' ', 4, 4).toUInt(&okCea, 16);
        if (okCea && (cea & 0x80)) { w_ = 1920; h_ = 1080; ceaBit_ = 0x80; }
        else if (okCea && (cea & 0x20)) { w_ = 1280; h_ = 720; ceaBit_ = 0x20; }
        else { w_ = 1920; h_ = 1080; ceaBit_ = 0x80; }  // like GNOME Network Displays: Full HD as the fallback
        const QString ac = param(caps, "wfd_audio_codecs");
        aac_ = ac.contains("AAC");
        const QString ports = param(caps, "wfd_client_rtp_ports");
        const int p = ports.section(' ', 1, 1).toInt();
        if (p > 0) rtpPort_ = p;
        status(tx("capture.miracast.tv_caps").arg(w_).arg(h_).arg(aac_ ? "AAC" : ac.section(' ', 0, 0)));
    }

    QString m4Body() const {
        return QStringLiteral("wfd_video_formats: 00 00 01 08 %1 00000000 00000000 00 0000 0000 00 none none\r\n"
                              "wfd_audio_codecs: %2\r\n"
                              "wfd_presentation_URL: rtsp://%3/wfd1.0/streamid=0 none\r\n"
                              "wfd_client_rtp_ports: RTP/AVP/UDP;unicast %4 0 mode=play\r\n")
            .arg(QString::number(ceaBit_, 16).rightJustified(8, '0'), aac_ ? "AAC 00000001 00" : "LPCM 00000002 00", localIp_)
            .arg(rtpPort_);
    }

    void startStream() {
        if (capture_.state() != QProcess::NotRunning) return;
        QStringList args{"--rtp", QStringLiteral("rtp://%1:%2").arg(sinkIp_).arg(rtpPort_), "--width", QString::number(w_),
                         "--height", QString::number(h_), "--fps", "30", "--audio", audio_ ? "1" : "0", "--encoder", encoder_};
        capture_.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        capture_.start(QCoreApplication::applicationDirPath() + "/visualtv-capture", args);
        status(QStringLiteral("SPIEGELT ") + tx("capture.miracast.mirroring").arg(w_).arg(h_).arg(name_));
        keepAlive_.setInterval(25000);  // M16: keep the RTSP session alive (timeout 30 s)
        connect(&keepAlive_, &QTimer::timeout, this, [this] { request("GET_PARAMETER", "rtsp://localhost/wfd1.0"); });
        keepAlive_.start();
        connect(&capture_, &QProcess::finished, this, [](int code) {
            status(QStringLiteral("ENDE ") + tx("capture.miracast.capture_ended").arg(code));
            QCoreApplication::exit(kCaptureEnded);
        });
    }

    QString name_, encoder_, dev_, active_, sinkIp_, localIp_;
    QString session_ = QStringLiteral("6B8B4567");
    bool audio_;
    QTcpServer server_;
    QTcpSocket* sock_ = nullptr;
    QByteArray buf_;
    int cseq_ = 0;
    QMap<int, QString> pending_;
    bool askedCaps_ = false, sinkCaps_ = false, triggered_ = false, aac_ = true;
    int w_ = 1920, h_ = 1080, rtpPort_ = 19000;
    uint ceaBit_ = 0x80;
    QTimer findTimer_, keepAlive_;
    int findTries_ = 0, findSeconds_ = 30;
    QProcess capture_;
};
}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    visualtv::i18n::init();  // language: configured / system (language/<code>.json)
    qDBusRegisterMetaType<NMSettings>();
    QString name, encoder = "auto";
    bool audio = true;
    int findSeconds = 30;
    for (int i = 1; i < argc; ++i) {
        const QString a = argv[i];
        if (a == "--name" && i + 1 < argc) name = argv[++i];
        else if (a == "--audio" && i + 1 < argc) audio = QString(argv[++i]) != "0";
        else if (a == "--encoder" && i + 1 < argc) encoder = argv[++i];
        else if (a == "--find-seconds" && i + 1 < argc) findSeconds = std::max(3, std::atoi(argv[++i]));
    }
    if (name.isEmpty()) {
        std::fprintf(stderr, "visualtv-miracast --name <Wi-Fi Direct name of the TV> [--audio 0|1] [--encoder auto|nvenc|cpu] [--find-seconds 30]\n");
        return 1;
    }
    // SIGTERM/SIGINT → orderly teardown in the event loop
    ::socketpair(AF_UNIX, SOCK_STREAM, 0, g_sigfd);
    struct sigaction sa{};
    sa.sa_handler = [](int) {
        char c = 1;
        (void)!::write(g_sigfd[0], &c, 1);
    };
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    Session s(name, audio, encoder, findSeconds);
    QSocketNotifier sn(g_sigfd[1], QSocketNotifier::Read);
    QObject::connect(&sn, &QSocketNotifier::activated, &app, [] { QCoreApplication::exit(0); });
    if (const int rc = s.start()) return rc;
    const int rc = app.exec();
    s.stop();
    status(QStringLiteral("ENDE"));
    return rc;
}
