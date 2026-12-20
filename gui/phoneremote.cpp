// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "phoneremote.hpp"

#include "controller.hpp"
#include "i18n_qt.hpp"
#include "media.hpp"
#include "phone_page.hpp"
#include "settings.hpp"
#include "vizconfig.hpp"

#include <QBuffer>
#include <QDateTime>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QUrlQuery>

using visualtv::AppRequest;
using visualtv::AppResponse;

namespace {
// kPhonePage with the texts of the chosen language filled in (see phone_page.hpp). The language only changes at
// the next start, so it is built once (thread-safe static init – the HTTP threads call this).
const std::string& phonePage() {
    static const std::string page = [] {
        QString p = QString::fromUtf8(kPhonePage);
        QJsonObject js;  // texts used by the page's JavaScript: tr("id")
        static const QRegularExpression jsIds(QStringLiteral(R"re(\btr\("([a-z0-9_.]+)"\))re"));
        for (auto it = jsIds.globalMatch(p); it.hasNext();) {
            const QString id = it.next().captured(1);
            js[id] = T(id.toUtf8().constData());
        }
        QString table = QString::fromUtf8(QJsonDocument(js).toJson(QJsonDocument::Compact));
        table.replace(QLatin1String("</"), QLatin1String("<\\/"));  // never end the <script> early
        p.replace(QLatin1String("/*L10N*/{}"), table);
        p.replace(QLatin1String("{{lang}}"), QString::fromStdString(visualtv::i18n::current()).toHtmlEscaped());
        static const QRegularExpression ids(QStringLiteral(R"re(\{\{(html:)?([a-z0-9_.]+)\}\})re"));
        QString out;
        qsizetype last = 0;
        for (auto it = ids.globalMatch(p); it.hasNext();) {
            const auto m = it.next();
            const QString text = T(m.captured(2).toUtf8().constData());
            out += p.mid(last, m.capturedStart() - last);
            out += !m.captured(1).isEmpty() ? text : text.toHtmlEscaped();  // html: = trusted markup from the language file
            last = m.capturedEnd();
        }
        out += p.mid(last);
        return out.toStdString();
    }();
    return page;
}
}  // namespace

PhoneRemote::PhoneRemote(Controller* ctrl, QObject* parent) : QObject(parent), ctrl_(ctrl) {
    pin_ = pin();
    connect(ctrl, &Controller::status, this, [this](const QString& st, double pos, double dur, int vol, bool muted) {
        QMutexLocker l(&mu_);
        state_ = st;
        pos_ = pos;
        dur_ = dur;
        if (vol >= 0) volume_ = vol;
        muted_ = muted;
    });
    connect(ctrl, &Controller::nowPlaying, this, [this](const QString& path, const QString& info, int kind, int mode, double) {
        QMutexLocker l(&mu_);
        title_ = QString::fromStdString(visualtv::display_name(path.toStdString()));
        info_ = info;
        kind_ = kind;
        mode_ = mode;
    });
    connect(ctrl, &Controller::playlistChanged, this, [this](const QStringList& files, int cur) {
        QMutexLocker l(&mu_);
        files_ = files;
        current_ = cur;
    });
    connect(ctrl, &Controller::remoteStatus, this, [this](const QString& name, const QString&, bool, bool canOff, bool, bool online) {
        QMutexLocker l(&mu_);
        tvName_ = name;
        tvOnline_ = online;
        canOff_ = canOff;
    });
    connect(ctrl, &Controller::deviceChanged, this, [this](const QString& name, const QString&) {
        QMutexLocker l(&mu_);
        tvName_ = name;
        tvOnline_ = true;
    });
}

PhoneRemote::~PhoneRemote() { setEnabled(false); }

void PhoneRemote::setEnabled(bool on) {
    if (on) ctrl_->setAppHandler([this](const AppRequest& rq) { return handle(rq); });
    else ctrl_->setAppHandler(nullptr);
}

void PhoneRemote::setPreview(const QImage& img) {
    QMutexLocker l(&mu_);
    preview_ = img;
}

void PhoneRemote::setFireTv(const QString& name, const QVariantList& apps) {
    QMutexLocker l(&mu_);
    ftvName_ = name;
    ftvApps_ = apps;
}

QString PhoneRemote::pin() {
    QSettings s;
    QString p = s.value("net/remotePin").toString();
    return p.isEmpty() ? newPin() : p;
}

QString PhoneRemote::newPin() {
    const QString p = QStringLiteral("%1").arg(QRandomGenerator::system()->bounded(10000), 4, 10, QLatin1Char('0'));
    QSettings().setValue("net/remotePin", p);
    return p;
}

QStringList PhoneRemote::urls(int port) {
    QStringList out;
    for (const QHostAddress& a : QNetworkInterface::allAddresses())
        if (a.protocol() == QAbstractSocket::IPv4Protocol && !a.isLoopback() && !a.toString().startsWith(QLatin1String("172.17.")))
            out << QStringLiteral("http://%1:%2/").arg(a.toString()).arg(port);
    return out;
}

// ------------------------------------------------------------- HTTP (any thread) ---

bool PhoneRemote::authorized(const AppRequest& rq, int& status) {
    QString given;
    if (auto it = rq.headers.find("x-pin"); it != rq.headers.end()) given = QString::fromStdString(it->second).trimmed();
    QMutexLocker l(&mu_);
    pin_ = QSettings().value("net/remotePin", pin_).toString();  // a new PIN from the options takes effect at once
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto& f = failures_[rq.peer];
    if (now - f.second > 60000) f = {0, now};
    if (f.first >= 5) {  // brute-force brake: 5 wrong PINs per minute and device
        status = 429;
        return false;
    }
    if (!given.isEmpty() && given == pin_) {
        f = {0, now};
        return true;
    }
    if (!given.isEmpty()) {
        if (f.first == 0) f.second = now;
        ++f.first;
    }
    status = 401;
    return false;
}

std::optional<AppResponse> PhoneRemote::handle(const AppRequest& rq) {
    AppResponse r;
    if (rq.method == "GET" && (rq.path == "/" || rq.path == "/remote")) {
        r.type = "text/html; charset=utf-8";
        r.body = phonePage();
        return r;
    }
    if (rq.path == "/manifest.json") {
        r.type = "application/manifest+json";
        r.body = R"({"name":"VisualTV","short_name":"VisualTV","display":"standalone","background_color":"#120a1e","theme_color":"#120a1e","start_url":"/"})";
        return r;
    }
    if (rq.path.rfind("/api/", 0) != 0) return std::nullopt;
    int status = 401;
    if (!authorized(rq, status)) {
        r.status = status;
        r.body = status == 429 ? QJsonDocument(QJsonObject{{"error", T("phone.err.too_many")}}).toJson(QJsonDocument::Compact).toStdString()
                               : std::string(R"({"error":"PIN"})");
        return r;
    }
    if (rq.path == "/api/state") {
        r.body = stateJson().toStdString();
        return r;
    }
    if (rq.path == "/api/screen.jpg") {
        QImage img;
        {
            QMutexLocker l(&mu_);
            img = preview_;
        }
        if (img.isNull()) { r.status = 404; return r; }
        QByteArray jpg;
        QBuffer buf(&jpg);
        buf.open(QIODevice::WriteOnly);
        img.scaled(480, 270, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(&buf, "JPG", 75);
        r.type = "image/jpeg";
        r.body = jpg.toStdString();
        return r;
    }
    if (rq.path == "/api/cmd" && rq.method == "POST") {
        command(QByteArray::fromStdString(rq.body));
        r.body = R"({"ok":true})";
        return r;
    }
    r.status = 404;
    return r;
}

QByteArray PhoneRemote::stateJson() {
    QJsonObject o;
    {
        QMutexLocker l(&mu_);
        o["state"] = state_;
        o["title"] = title_;
        o["info"] = info_;
        o["kind"] = kind_;
        o["pos"] = pos_;
        o["dur"] = dur_;
        o["volume"] = volume_;
        o["muted"] = muted_;
        o["hasPreview"] = !preview_.isNull();
        QJsonArray pl;
        for (int i = 0; i < files_.size(); ++i) {
            const std::string f = files_[i].toStdString();
            pl.append(QJsonObject{{"name", QString::fromStdString(visualtv::display_name(f))},
                                  {"kind", int(visualtv::guess_kind(f))},
                                  {"live", visualtv::is_live_source(f)}});
        }
        o["playlist"] = pl;
        o["current"] = current_;
        o["tv"] = QJsonObject{{"name", tvName_}, {"online", tvOnline_}, {"canOff", canOff_}};
        o["ftv"] = QJsonObject{{"name", ftvName_}, {"apps", QJsonArray::fromVariantList(ftvApps_)}};
    }
    const AppSettings st = AppSettings::load();
    o["night"] = st.night;
    const VizConfig vc = VizConfig::load();
    QJsonArray fx;
    for (const auto& e : vizEffects()) fx.append(QJsonObject{{"id", e.id}, {"name", e.name}});
    o["viz"] = QJsonObject{{"enabled", vc.enabled}, {"mode", vc.mode}, {"preset", vc.preset}, {"effects", fx}};
    QJsonArray radio;
    for (const QString& e : QSettings().value("radio/favorites").toStringList())
        radio.append(QJsonObject{{"name", QString::fromStdString(visualtv::display_name(e.toStdString()))}, {"entry", e}});
    o["radio"] = radio;
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

void PhoneRemote::command(const QByteArray& json) {
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QString cmd = o.value("cmd").toString();
    const QJsonValue v = o.value("value");
    Controller* c = ctrl_;
    auto ctl = [c](auto f) { QMetaObject::invokeMethod(c, f, Qt::QueuedConnection); };
    auto gui = [this](auto f) { QMetaObject::invokeMethod(this, f, Qt::QueuedConnection); };
    if (cmd == "toggle") ctl([c] { c->togglePause(); });
    else if (cmd == "stop") gui([this] { emit stopRequested(); });  // also ends Miracast
    else if (cmd == "next") ctl([c] { c->next(); });
    else if (cmd == "prev") ctl([c] { c->prev(); });
    else if (cmd == "seek") { double s = v.toDouble(); ctl([c, s] { c->seekTo(s); }); }
    else if (cmd == "volume") { int vol = qBound(0, v.toInt(), 100); ctl([c, vol] { c->setVolume(vol); }); }
    else if (cmd == "mute") ctl([c] { c->toggleMute(); });
    else if (cmd == "play") { int i = v.toInt(); ctl([c, i] { c->playIndex(i); }); }
    else if (cmd == "radio") { QString e = v.toString(); if (visualtv::is_live_source(e.toStdString())) ctl([c, e] { c->setFiles({e}, true); }); }
    else if (cmd == "pcsound") ctl([c] { c->setFiles({QStringLiteral("pulse:default")}, true); });
    else if (cmd == "screen") gui([this] { emit screenRequested(); });
    else if (cmd == "ftv") {  // Fire TV: {"kind": key|text|search|app, "value": …}
        const QJsonObject f = v.toObject();
        const QString kind = f.value("kind").toString(), val = f.value("value").toString().left(200);
        static const QStringList kinds{"key", "text", "search", "app"};
        if (kinds.contains(kind) && (kind != "key" || val.startsWith("KEYCODE_")))
            gui([this, kind, val] { emit fireTvCommand(kind, val); });
    }
    else if (cmd == "power") gui([this] { emit powerRequested(); });
    else if (cmd == "night") {
        bool on = v.toBool();
        gui([on] {
            AppSettings st = AppSettings::load();
            st.night = on;
            SettingsHub::instance().update(st);
        });
    } else if (cmd == "viz") {  // "cycle" = changing effects, else a fixed effect
        QString id = v.toString();
        gui([this, id] {
            VizConfig vc = VizConfig::load();
            if (id == QLatin1String("cycle")) vc.mode = QStringLiteral("cycle");
            else {
                bool known = false;
                for (const auto& e : vizEffects()) known |= e.id == id;
                if (!known) return;
                vc.mode = QStringLiteral("fixed");
                vc.preset = id;
            }
            vc.save();
            emit vizChanged();
        });
    }
}
