// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "firetvclient.hpp"

#include "firetv.hpp"
#include "remote.hpp"

#include <future>
#include <cmath>

#include <QMetaObject>
#include <QSettings>

using namespace lgcast;

FireTvClient::FireTvClient(QObject* parent) : QObject(parent) {
    ip_ = QSettings().value("firetv/ip").toString();
    name_ = QSettings().value("firetv/name").toString();
    th_ = std::thread([this] {
        while (true) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [this] { return quit_ || !jobs_.empty(); });
                if (quit_) return;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            job();
        }
    });
}

FireTvClient::~FireTvClient() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        quit_ = true;
    }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}

QString FireTvClient::ip() const {
    std::lock_guard<std::mutex> lk(mu_);
    return ip_;
}

void FireTvClient::post(std::function<void()> job) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        jobs_.push_back(std::move(job));
    }
    cv_.notify_one();
}

void FireTvClient::connectDevice() {
    post([this] {
        if (!firetv::adb_available()) {
            QMetaObject::invokeMethod(this, [this] { emit status("noadb", {}); });
            return;
        }
        QString ip = this->ip(), name = name_;
        std::string st = ip.isEmpty() ? "" : firetv::connect(ip.toStdString());
        bool seen = false;  // the stick answers in the network (DIAL) – also without ADB debugging
        if (st != "device" && st != "unauthorized") {  // not (any more) reachable there: search
            auto found = firetv::discover();
            if (!found.empty()) {
                seen = true;
                ip = QString::fromStdString(found.front().ip);
                name = QString::fromStdString(found.front().name);
                st = firetv::connect(ip.toStdString());
            }
        }
        QList<QPair<QString, QString>> apps;
        if (st == "device")
            for (auto& [p, n] : firetv::apps(ip.toStdString())) apps.append({QString::fromStdString(p), QString::fromStdString(n)});
        QMetaObject::invokeMethod(this, [this, ip, name, st, apps, seen] {
            {
                std::lock_guard<std::mutex> lk(mu_);
                ip_ = ip;
            }
            name_ = name.isEmpty() ? QStringLiteral("Fire TV") : name;
            if (!ip.isEmpty()) {
                QSettings().setValue("firetv/ip", ip);
                QSettings().setValue("firetv/name", name_);
            }
            if (!apps.isEmpty()) {
                apps_ = apps;
                emit appsChanged();
            }
            // nodebug: found, but ADB debugging is off at the stick
            emit status(st == "device" || st == "unauthorized" ? QString::fromStdString(st)
                        : seen                                   ? QStringLiteral("nodebug")
                                                                 : QStringLiteral("notfound"),
                        name_);
        });
    });
}

QStringList FireTvClient::knownSticks() { return QSettings().value("firetv/list").toStringList(); }

void FireTvClient::discoverAll() {
    post([this] {
        QStringList list;
        for (auto& d : firetv::discover()) {
            firetv::connect(d.ip);
            list << QString::fromStdString(d.ip + "|" + d.name);
        }
        QMetaObject::invokeMethod(this, [this, list] {
            if (!list.isEmpty()) QSettings().setValue("firetv/list", list);
            emit sticksChanged();
        });
    });
}

void FireTvClient::select(const QString& ip) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        ip_ = ip;
    }
    QSettings().setValue("firetv/ip", ip);
    for (const QString& e : knownSticks())
        if (e.section('|', 0, 0) == ip) name_ = e.section('|', 1);
    QSettings().setValue("firetv/name", name_);
    connectDevice();
}

namespace {
// 32×18 grey thumbnail, mean removed – correlation of two of them ≈ "same picture"
std::vector<float> fingerprint(const QImage& img) {
    std::vector<float> v;
    if (img.isNull()) return v;
    const QImage g = img.scaled(32, 18, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
    for (int y = 0; y < g.height(); ++y)
        for (int x = 0; x < g.width(); ++x) v.push_back(float(g.constScanLine(y)[x]));
    float m = 0;
    for (float f : v) m += f;
    m /= float(v.size());
    for (float& f : v) f -= m;
    return v;
}
double correlation(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.empty() || a.size() != b.size()) return 0;
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        ab += a[i] * b[i];
        aa += a[i] * a[i];
        bb += b[i] * b[i];
    }
    if (aa < 1e3 || bb < 1e3) return 0;  // (nearly) uniform picture, e.g. black: says nothing
    return ab / std::sqrt(aa * bb);
}
}  // namespace

void FireTvClient::detectLinks() {
    // TVs that can show us what they display (LG NetCast with pairing code)
    struct Tv { QString name, ip, code; };
    QList<Tv> tvs;
    QList<QPair<QString, QString>> allTvs;  // name, kind – for the CEC maker match
    QSettings s;
    s.beginGroup("devices");
    for (const QString& n : s.childGroups()) {
        allTvs.append({n, s.value(n + "/kind").toString()});
        if (s.value(n + "/kind").toString() == QLatin1String("LG NetCast") && !s.value(n + "/code").toString().isEmpty())
            tvs.append({n, s.value(n + "/ip").toString(), s.value(n + "/code").toString()});
    }
    s.endGroup();
    const QStringList sticks = knownSticks().isEmpty() && !ip().isEmpty() ? QStringList{ip() + "|" + name_} : knownSticks();
    post([this, tvs, allTvs, sticks] {
        for (const QString& e : sticks) {
            const std::string sip = e.section('|', 0, 0).toStdString();
            const bool manual = !manualTv(e.section('|', 0, 0)).isEmpty();
            if (firetv::connect(sip) != "device") continue;
            const int maxH = firetv::tv_max_height(sip);
            QString found;
            for (const Tv& tv : manual ? QList<Tv>{} : tvs) {
                int hits = 0;
                for (int round = 0; round < 2; ++round) {  // twice: a coincidence is unlikely
                    auto tvShot = std::async(std::launch::async, [&] { return netcast_screenshot(tv.ip.toStdString(), tv.code.toStdString()); });
                    const std::string a = firetv::screenshot_png(sip), b = tvShot.get();
                    QImage ia, ib;
                    ia.loadFromData(reinterpret_cast<const uchar*>(a.data()), int(a.size()));
                    ib.loadFromData(reinterpret_cast<const uchar*>(b.data()), int(b.size()));
                    if (correlation(fingerprint(ia), fingerprint(ib)) >= 0.8) ++hits;
                    else break;
                }
                if (hits == 2) {
                    found = tv.name;
                    break;
                }
            }
            // HDMI-CEC (SIMPLINK & Co.): maker of the TV; if exactly one known TV is of that maker, that's the one
            const firetv::Cec cec = firetv::cec_status(sip);
            const QString vendor = QString::fromStdString(cec.vendor);
            QString byCec;
            if (found.isEmpty() && !manual && cec.tv_answers && !vendor.isEmpty()) {
                QStringList cand;
                for (const auto& [name, kind] : allTvs)
                    if (kind.startsWith(vendor, Qt::CaseInsensitive) || name.contains(vendor, Qt::CaseInsensitive)) cand << name;
                if (cand.size() == 1) byCec = cand.first();
            }
            const QString key = QStringLiteral("firetv/%1/").arg(QString::fromStdString(sip));
            QMetaObject::invokeMethod(this, [key, found, byCec, maxH, cec, vendor] {
                QSettings st;
                st.setValue(key + "maxH", maxH);
                st.setValue(key + "checked", true);
                st.setValue(key + "cec", cec.tv_answers);
                st.setValue(key + "cecVendor", vendor);
                st.setValue(key + "hdmiPort", cec.hdmi_port);
                if (!found.isEmpty()) {  // only a match overrides an earlier result
                    st.setValue(key + "tv", found);
                    st.setValue(key + "by", QStringLiteral("bild"));
                } else if (!byCec.isEmpty() && (st.value(key + "tv").toString().isEmpty() || st.value(key + "by").toString() == QLatin1String("cec"))) {
                    st.setValue(key + "tv", byCec);  // a picture match is never replaced by the weaker CEC guess
                    st.setValue(key + "by", QStringLiteral("cec"));
                }
            });
        }
        QMetaObject::invokeMethod(this, [this] { emit linksChanged(); });
    });
}

void FireTvClient::setManualTv(const QString& ip, const QString& tv) {
    QSettings().setValue(QStringLiteral("firetv/%1/manual").arg(ip), tv);
}
QString FireTvClient::manualTv(const QString& ip) { return QSettings().value(QStringLiteral("firetv/%1/manual").arg(ip)).toString(); }
QString FireTvClient::linkedTv(const QString& ip) {
    const QString m = manualTv(ip);
    return m.isEmpty() ? QSettings().value(QStringLiteral("firetv/%1/tv").arg(ip)).toString() : m;
}

void FireTvClient::refreshCec() {
    const std::string sip = ip().toStdString();
    if (sip.empty()) return;
    post([this, sip] {
        const firetv::Cec cec = firetv::cec_status(sip);
        const QString key = QStringLiteral("firetv/%1/").arg(QString::fromStdString(sip));
        QMetaObject::invokeMethod(this, [this, key, cec] {
            QSettings st;
            st.setValue(key + "checked", true);
            st.setValue(key + "cec", cec.tv_answers);
            st.setValue(key + "cecVendor", QString::fromStdString(cec.vendor));
            st.setValue(key + "hdmiPort", cec.hdmi_port);
            emit linksChanged();
        });
    });
}

QString FireTvClient::cecText(const QString& ip) {
    QSettings s;
    const QString key = QStringLiteral("firetv/%1/").arg(ip);
    if (!s.value(key + "checked").toBool() || !s.contains(key + "cec")) return {};
    const QString port = s.value(key + "hdmiPort").toInt() > 0 ? QStringLiteral(", HDMI %1").arg(s.value(key + "hdmiPort").toInt()) : QString();
    if (!s.value(key + "cec").toBool()) return QStringLiteral("CEC aus") + port;
    static const QMap<QString, QString> brand = {{"LG", "SIMPLINK"}, {"Samsung", "Anynet+"}, {"Sony", "Bravia Sync"},
                                                 {"Philips", "EasyLink"}, {"Panasonic", "VIERA Link"}, {"Toshiba", "CE-Link"}};
    const QString v = s.value(key + "cecVendor").toString();
    return brand.value(v, QStringLiteral("CEC")) + QStringLiteral(" an") + (v.isEmpty() ? QString() : " (" + v + ")") + port;
}

QString FireTvClient::linkText(const QString& ip) {
    QSettings s;
    const QString key = QStringLiteral("firetv/%1/").arg(ip);
    const int h = s.value(key + "maxH").toInt();
    const QString res = h >= 2160 ? QStringLiteral("4K") : h >= 1080 ? QStringLiteral("Full HD") : h > 0 ? QStringLiteral("%1p").arg(h) : QString();
    QStringList extra;
    if (!res.isEmpty()) extra << res;
    if (const QString c = cecText(ip); !c.isEmpty()) extra << c;
    const QString tail = extra.isEmpty() ? QString() : " · " + extra.join(" · ");
    const QString manual = manualTv(ip);
    if (manual == QLatin1String("-")) return QStringLiteral("an einem Fernseher ohne Netzwerk (von Hand)") + tail;
    if (!manual.isEmpty()) return QStringLiteral("an %1 (von Hand)").arg(manual) + tail;
    const QString tv = s.value(key + "tv").toString();
    if (!tv.isEmpty())
        return QStringLiteral("an %1 (%2)").arg(tv, s.value(key + "by").toString() == QLatin1String("cec") ? QStringLiteral("per CEC vermutet")
                                                                                                      : QStringLiteral("am Bild erkannt")) + tail;
    if (s.value(key + "checked").toBool()) return QStringLiteral("an einem Fernseher ohne Netzwerk") + tail;
    return QStringLiteral("noch nicht geprüft");
}

void FireTvClient::key(const QString& keycode) {
    const std::string ip = this->ip().toStdString(), k = keycode.toStdString();
    if (!ip.empty()) post([ip, k] { firetv::key(ip, k); });
}

void FireTvClient::text(const QString& s, bool thenEnter) {
    const std::string ip = this->ip().toStdString(), t = s.toStdString();
    if (!ip.empty()) post([ip, t, thenEnter] {
        firetv::text(ip, t);
        if (thenEnter) firetv::key(ip, "KEYCODE_ENTER");
    });
}

void FireTvClient::launch(const QString& package) {
    const std::string ip = this->ip().toStdString(), p = package.toStdString();
    if (!ip.empty()) post([ip, p] { firetv::launch(ip, p); });
}

void FireTvClient::sleep() { key(QStringLiteral("KEYCODE_SLEEP")); }
void FireTvClient::wake() { key(QStringLiteral("KEYCODE_WAKEUP")); }

void FireTvClient::screenshot() {
    const std::string ip = this->ip().toStdString();
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (ip.empty() || shotPending_) return;  // one at a time (≈2 s each)
        shotPending_ = true;
    }
    post([this, ip] {
        const std::string png = firetv::screenshot_png(ip);
        QImage img;
        img.loadFromData(reinterpret_cast<const uchar*>(png.data()), int(png.size()), "PNG");
        if (!img.isNull()) img = img.scaledToWidth(640, Qt::SmoothTransformation);
        {
            std::lock_guard<std::mutex> lk(mu_);
            shotPending_ = false;
        }
        QMetaObject::invokeMethod(this, [this, img] { emit screenshotReady(img); });
    });
}
