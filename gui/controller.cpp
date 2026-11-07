// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "controller.hpp"

#include "plugins.hpp"
#include "group_sync.hpp"
#include "resume.hpp"
#include "remote.hpp"
#include "media.hpp"
#include "net.hpp"
#include "util.hpp"

#include <QFileInfo>
#include <QCryptographicHash>
#include <QSettings>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <csignal>
#include <chrono>
#include <future>

using namespace lgcast;

static QString qs(const std::string& s) { return QString::fromStdString(s); }

static QString seasonKey(const Episode& e) {
    return QStringLiteral("season/") +
           QString::fromLatin1(QCryptographicHash::hash(QString::fromStdString(e.show + "|" + std::to_string(e.season)).toUtf8(),
                                                        QCryptographicHash::Md5).toHex());
}


static std::vector<std::string> toStd(const QStringList& l) {
    std::vector<std::string> v;
    for (const auto& x : l) v.push_back(x.toStdString());
    return v;
}


Controller::Controller(QObject* parent) : QObject(parent) {}

Controller::~Controller() {
    stopSync();
    server_.stop();
}

// ---------------------------------------------------------- several TVs ---

template <class Fn> void Controller::forExtras(Fn fn) {
    std::vector<std::thread> th;
    for (auto& e : extra_)
        if (joined_.count(e->device().location)) th.emplace_back([&fn, r = e.get()] { fn(*r); });
    for (auto& t : th) t.join();
}

void Controller::setGroup(const QStringList& names) {
    groupNames_ = names;
    if (tv_) groupNames_.removeAll(qs(tv_->device().friendly_name));
    QStringList saved = groupNames_;
    saved.removeAll(pcName_);  // this PC only plays along while its renderer runs
    QSettings().setValue(QStringLiteral("device/group"), saved);
    // TVs that are no longer part of it stop playing our stream
    std::vector<std::unique_ptr<Renderer>> keep;
    for (auto& e : extra_) {
        if (groupNames_.contains(qs(e->device().friendly_name))) keep.push_back(std::move(e));
        else if (active_ && joined_.erase(e->device().location)) e->stop();
    }
    extra_ = std::move(keep);
    if (!groupNames_.isEmpty() && found_.empty()) discover(true);
    refreshGroup();
    if (active_ && !extra_.empty() && cur_ >= 0)
        emit message(QStringLiteral("Mehrere Fernseher: gilt ab dem nächsten Titel (oder ▶ erneut drücken)"), false);
}

void Controller::joinPcRenderer(const QString& ip, int port, const QString& name) {
    std::optional<DeviceInfo> d;
    for (int i = 0; i < 30 && !d; ++i) {  // the renderer needs a moment to come up
        for (int p = port; p <= port + 5 && !d; ++p) {
            auto dev = load_device("http://" + ip.toStdString() + ":" + std::to_string(p) + "/description.xml", 500);
            if (dev && qs(dev->friendly_name) == name) d = dev;
        }
        if (!d) std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    if (!d) {
        emit message(QStringLiteral("Der PC-Player (gmediarender) meldet sich nicht"), true);
        emit pcRendererFailed();
        return;
    }
    pcName_ = name;
    found_.erase(std::remove_if(found_.begin(), found_.end(), [&](const DeviceInfo& f) { return qs(f.friendly_name) == name; }),
                 found_.end());
    found_.push_back(*d);
    if (!groupNames_.contains(name)) groupNames_ << name;
    refreshGroup();
    if (active_ && cur_ >= 0 && plan_.kind != Kind::Image && !inSession()) {
        emit message(QStringLiteral("%1 spielt mit – starte neu und synchronisiere …").arg(name), false);
        startCurrent(std::max(0.0, lastPos_));
    } else {
        emit message(QStringLiteral("%1 spielt ab dem nächsten Titel mit").arg(name), false);
    }
}

void Controller::leavePcRenderer() {
    if (pcName_.isEmpty()) return;
    groupNames_.removeAll(pcName_);
    std::vector<std::unique_ptr<Renderer>> keep;
    for (auto& e : extra_) {
        if (qs(e->device().friendly_name) != pcName_) keep.push_back(std::move(e));
        else if (joined_.erase(e->device().location)) e->stop();
    }
    extra_ = std::move(keep);
    found_.erase(std::remove_if(found_.begin(), found_.end(), [&](const DeviceInfo& f) { return qs(f.friendly_name) == pcName_; }),
                 found_.end());
    pcName_.clear();
    refreshGroup();
}

void Controller::refreshGroup() {
    QStringList active, missing;
    for (const QString& name : groupNames_) {
        if (tv_ && qs(tv_->device().friendly_name) == name) continue;
        bool have = false;
        for (auto& e : extra_)
            if (qs(e->device().friendly_name) == name) have = true;
        if (!have)
            for (auto& d : found_)
                if (qs(d.friendly_name) == name) {
                    extra_.push_back(std::make_unique<Renderer>(d));
                    have = true;
                    break;
                }
        (have ? active : missing) << name;
    }
    // drop extras that became the main TV
    if (tv_)
        extra_.erase(std::remove_if(extra_.begin(), extra_.end(),
                                    [&](auto& e) { return e->device().location == tv_->device().location; }),
                     extra_.end());
    // formats: what every TV of the group plays
    opts_.caps = mainCaps_;
    for (auto& e : extra_) {
        QSettings s;
        const QString key = QStringLiteral("devices/%1/protocols").arg(qs(e->device().friendly_name));
        std::string sink;
        auto r = e->action(Renderer::Service::ConnectionManager, "GetProtocolInfo", {});
        if (r.ok) sink = xml_unescape(xml_tag(r.body, "Sink").value_or(""));
        if (sink.empty()) sink = s.value(key).toString().toStdString();
        else s.setValue(key, qs(sink));
        opts_.caps = common_caps(opts_.caps, parse_protocol_info(sink, e->device().model));
    }
    // learned start offsets (so even the first item starts in step)
    std::vector<std::string> names;
    if (tv_) names.push_back(tv_->device().friendly_name);
    for (auto& e : extra_) names.push_back(e->device().friendly_name);
    QSettings s;
    for (auto& n : names)
        for (bool live : {true, false}) {
            const QVariant v = s.value(QStringLiteral("devices/%1/startOffset%2").arg(qs(n), live ? "Live" : "File"));
            if (v.isValid() && !start_offset(n, live)) set_start_offset(n, live, v.toDouble());
        }
    emit groupChanged(active, missing);
}

void Controller::stopSync() {
    syncCancel_ = true;
    if (syncThread_.joinable()) syncThread_.join();
    syncCancel_ = false;
}

void Controller::startSync() {
    if (!tv_ || extra_.empty() || syncRunning_) return;
    if (syncThread_.joinable()) syncThread_.join();
    std::vector<DeviceInfo> devs{tv_->device()};
    for (auto& e : extra_)
        if (joined_.count(e->device().location)) devs.push_back(e->device());
    if (devs.size() < 2) return;
    syncDone_ = true;
    syncRunning_ = true;
    syncThread_ = std::thread([this, devs] {
        SyncReport rep = sync_group(devs, 0.12, 4, &syncCancel_);
        syncRunning_ = false;
        if (syncCancel_) return;
        QString detail;
        for (size_t i = 0; i < devs.size(); ++i)
            if (rep.lag[i] > 0.005) detail += QStringLiteral(" · %1 +%2 s").arg(qs(devs[i].friendly_name)).arg(rep.lag[i], 0, 'f', 2);
        const QString text = qs(rep.note) + detail;
        const bool bad = !rep.ok;
        QMetaObject::invokeMethod(this, [this, text, bad, devs] {
            QSettings s;  // remember what was learned about each device's start
            for (auto& d : devs)
                for (bool live : {true, false})
                    if (auto o = start_offset(d.friendly_name, live))
                        s.setValue(QStringLiteral("devices/%1/startOffset%2").arg(qs(d.friendly_name), live ? "Live" : "File"), *o);
            emit message(text, bad);
        }, Qt::QueuedConnection);
    });
}

void Controller::resync() {
    if (!active_ || joined_.empty() || plan_.kind == Kind::Image) {
        emit message(QStringLiteral("Synchronisieren: es spielt gerade nichts auf mehreren Fernsehern"), false);
        return;
    }
    emit message(QStringLiteral("Synchronisiere die Fernseher …"), false);
    startSync();
}

void Controller::init(int port, const QString& savedLocation, const QString& savedName) {
#ifdef SIGPIPE
    std::signal(SIGPIPE, SIG_IGN);
#endif
    savedName_ = savedName;
    timer_ = new QTimer(this);
    timer_->setInterval(1000);
    connect(timer_, &QTimer::timeout, this, &Controller::tick);
    timer_->start();

    std::string err;
    if (!server_.start(port, &err)) {
        emit message(QStringLiteral("Port %1 ist belegt – nutze einen freien Port").arg(port), false);
        if (!server_.start(0, &err)) emit message(QStringLiteral("Medienserver startet nicht: ") + qs(err), true);
    }
    if (!savedLocation.isEmpty()) {
        if (auto d = load_device(savedLocation.toStdString())) {
            setDevice(*d);
            return;
        }
    }
    discover();
}

void Controller::shutdown() {
    if (timer_) timer_->stop();
    if (active_ && lastPos_ >= 0) rememberPosition(lastPos_, plan_.duration, true);
    stopSync();
    if (tv_ && active_) tv_->stop();
    if (active_) forExtras([](Renderer& r) { r.stop(); });
    active_ = false;
    server_.stop();
}

void Controller::setDevice(const DeviceInfo& d) {
    if (tv_ && active_ && tv_->device().location != d.location) tv_->stop();
    tv_ = std::make_unique<Renderer>(d);
    host_ = local_ip_for(d.ip);
    savedName_ = qs(d.friendly_name);
    maxVizHeight_ = QSettings().value(QStringLiteral("tvlimits/%1/maxVizHeight").arg(savedName_), 0).toInt();
    {  // what the device plays (its DLNA protocol list) – remembered for when it is switched off
        QSettings s;
        const QString key = QStringLiteral("devices/%1/protocols").arg(savedName_);
        std::string sink;
        auto r = tv_->action(Renderer::Service::ConnectionManager, "GetProtocolInfo", {});
        if (r.ok) sink = xml_unescape(xml_tag(r.body, "Sink").value_or(""));
        if (sink.empty()) sink = s.value(key).toString().toStdString();
        else s.setValue(key, qs(sink));
        mainCaps_ = parse_protocol_info(sink, d.model);
        s.setValue(QStringLiteral("devices/%1/formats").arg(savedName_), qs(mainCaps_.summary()));
    }
    if (groupNames_.isEmpty()) groupNames_ = QSettings().value(QStringLiteral("device/group")).toStringList();
    groupNames_.removeAll(savedName_);
    if (!groupNames_.isEmpty() && found_.empty()) found_ = lgcast::discover(2500);  // find the TVs playing along
    refreshGroup();
    emit deviceChanged(qs(d.friendly_name), qs(d.location));
    emit message(QStringLiteral("Verbunden mit %1 (%2)").arg(qs(d.friendly_name), qs(d.ip)), false);
    online_ = true;
    updateRemote(true);
}

// ---------------------------------------------------------- remote / power ---
// Per device (by name – the port changes with every TV restart): devices/<name>/{ip,mac,kind,code}

static QString devKey(const QString& name, const char* what) { return QStringLiteral("devices/%1/%2").arg(name, QLatin1String(what)); }

void Controller::updateRemote(bool online) {
    if (savedName_.isEmpty()) return;
    QSettings s;
    QString ip = s.value(devKey(savedName_, "ip")).toString();
    QString kind = s.value(devKey(savedName_, "kind")).toString();
    if (online && tv_) {
        ip = qs(tv_->device().ip);
        s.setValue(devKey(savedName_, "ip"), ip);
        const std::string mac = mac_for_ip(ip.toStdString());  // known after talking to it (ARP)
        if (!mac.empty()) s.setValue(devKey(savedName_, "mac"), qs(mac));
        kind = qs(remote_kind_name(detect_remote(ip.toStdString()).kind));
        s.setValue(devKey(savedName_, "kind"), kind);
    }
    const RemoteKind k = remote_kind_from_name(kind.toStdString());
    const bool implemented = k == RemoteKind::LgNetcast || k == RemoteKind::Panasonic;
    const bool paired = k != RemoteKind::LgNetcast || !s.value(devKey(savedName_, "code")).toString().isEmpty();
    emit remoteStatus(savedName_, kind, paired, implemented, !s.value(devKey(savedName_, "mac")).toString().isEmpty(), online);
}

void Controller::pairStart(const QString& name, const QString& ip) {
    if (netcast_show_key(ip.toStdString())) emit pairCodeShown(name, ip);
    else emit message(QStringLiteral("%1 antwortet nicht auf die Kopplungsanfrage").arg(name), true);
}

void Controller::pairFinish(const QString& name, const QString& ip, const QString& code) {
    if (netcast_pair(ip.toStdString(), code.toStdString())) {
        QSettings().setValue(devKey(name, "code"), code.trimmed());
        emit message(QStringLiteral("Gekoppelt mit %1").arg(name), false);
    } else {
        emit message(QStringLiteral("Der Code wurde nicht angenommen – bitte erneut koppeln"), true);
    }
    if (name == savedName_) updateRemote(online_);
}

void Controller::unpair(const QString& name, const QString& ip) {
    netcast_unpair(ip.toStdString());
    QSettings().remove(devKey(name, "code"));
    emit message(QStringLiteral("Kopplung mit %1 aufgehoben").arg(name), false);
    if (name == savedName_) updateRemote(online_);
}

void Controller::powerToggle() {
    if (savedName_.isEmpty()) {
        emit message(QStringLiteral("Kein Fernseher bekannt"), true);
        return;
    }
    QSettings s;
    const QString ip = s.value(devKey(savedName_, "ip")).toString();
    const RemoteKind kind = remote_kind_from_name(s.value(devKey(savedName_, "kind")).toString().toStdString());
    const QString code = s.value(devKey(savedName_, "code")).toString();
    online_ = tv_ && !tv_->transport_state().empty();
    // a TV control from a plugin (HDMI-CEC, vendor interface, …) that knows this TV goes first
    const std::string sIp = ip.toStdString(), sName = savedName_.toStdString(), sModel = tv_ ? tv_->device().model : "",
                      sMac = s.value(devKey(savedName_, "mac")).toString().toStdString();
    const LgDeviceInfo dev{sizeof(LgDeviceInfo), sIp.c_str(), sName.c_str(), "", sModel.c_str(), sMac.c_str()};
    const LgTvControl* ctl = nullptr;
    for (const lgcast::plugins::Extension* x : lgcast::plugins::active(LG_EXT_TV_CONTROL)) {
        const auto* d = static_cast<const LgTvControl*>(x->desc);
        if (d->matches && d->matches(&dev)) { ctl = d; break; }
    }
    if (ctl && online_ && ctl->power_off) {
        if (active_) {
            if (lastPos_ >= 0) rememberPosition(lastPos_, plan_.duration, true);
            tv_->stop();
            active_ = false;
        }
        if (ctl->power_off(&dev)) {
            emit message(QStringLiteral("%1 wird ausgeschaltet (%2)").arg(savedName_, QString::fromUtf8(ctl->h.name)), false);
            online_ = false;
            updateRemote(false);
            return;
        }
    }
    if (ctl && !online_ && ctl->power_on && ctl->power_on(&dev)) {
        emit message(QStringLiteral("Einschaltsignal gesendet (%1) – warte auf %2 …").arg(QString::fromUtf8(ctl->h.name), savedName_), false);
        waitForWake(10);
        return;
    }
    if (online_) {
        if (kind == RemoteKind::LgNetcast && code.isEmpty()) {  // first time: pair, then switch off
            emit message(QStringLiteral("Zum Ausschalten bitte einmalig koppeln – der Fernseher zeigt gleich einen Code"), false);
            pairStart(savedName_, ip);
            return;
        }
        if (active_) {  // end our stream cleanly first
            if (lastPos_ >= 0) rememberPosition(lastPos_, plan_.duration, true);
            tv_->stop();
            active_ = false;
        }
        if (power_off(ip.toStdString(), kind, code.toStdString())) {
            emit message(QStringLiteral("%1 wird ausgeschaltet").arg(savedName_), false);
            online_ = false;
            updateRemote(false);
        } else {
            emit message(QStringLiteral("Ausschalten hat nicht geklappt (Kopplung abgelaufen? → Optionen › Geräte › Koppeln)"), true);
        }
        return;
    }
    const QString mac = s.value(devKey(savedName_, "mac")).toString();
    if (mac.isEmpty() || !wake_on_lan(mac.toStdString())) {
        emit message(QStringLiteral("Einschalten nicht möglich: MAC-Adresse unbekannt"), true);
        return;
    }
    emit message(QStringLiteral("Einschaltsignal (Wake-on-LAN) gesendet – warte auf %1 …").arg(savedName_), false);
    waitForWake(10);
}

void Controller::waitForWake(int attemptsLeft) {
    discover(true);
    if (tv_ && !tv_->transport_state().empty()) {
        emit message(QStringLiteral("%1 ist eingeschaltet").arg(savedName_), false);
        return;
    }
    if (attemptsLeft <= 0) {
        emit message(QStringLiteral("%1 reagiert nicht auf Wake-on-LAN – manche Fernseher schalten im Standby das Netzwerk ab "
                                    "(im TV-Menü nach „Einschalten über LAN/WLAN“ o. ä. suchen)").arg(savedName_), true);
        return;
    }
    QTimer::singleShot(4000, this, [this, attemptsLeft] { waitForWake(attemptsLeft - 1); });
}

void Controller::discover(bool quiet) {
    if (!quiet) emit message(QStringLiteral("Suche Fernseher im Netzwerk …"), false);
    // devices entered by IP are asked directly, at the same time as the network search
    QStringList manual;
    {
        QSettings s;
        s.beginGroup(QStringLiteral("devices"));
        for (const QString& n : s.childGroups())
            if (auto a = s.value(n + QStringLiteral("/address")).toString(); !a.isEmpty()) manual << a;
    }
    std::vector<std::future<ProbeResult>> probes;
    for (const auto& a : manual) probes.push_back(std::async(std::launch::async, [a] { return probe_device(a.toStdString()); }));
    auto devs = lgcast::discover(2500);
    for (auto& f : probes)
        if (auto pr = f.get(); pr.device &&
            std::none_of(devs.begin(), devs.end(), [&](const DeviceInfo& d) { return d.ip == pr.device->ip && d.friendly_name == pr.device->friendly_name; }))
            devs.push_back(*pr.device);
    if (!devs.empty()) found_ = devs;
    QStringList names, locs;
    for (auto& d : devs) {
        names << qs(d.friendly_name);
        locs << qs(d.location);
    }
    if (!tv_ && !devs.empty()) {
        const DeviceInfo* pick = &devs.front();
        for (auto& d : devs) if (qs(d.friendly_name).contains("LG", Qt::CaseInsensitive)) { pick = &d; break; }
        for (auto& d : devs) if (qs(d.friendly_name) == savedName_) { pick = &d; break; }
        setDevice(*pick);
    } else if (tv_) {
        // TV may have moved to a new port after a reboot: refresh by name
        for (auto& d : devs)
            if (qs(d.friendly_name) == savedName_ && d.location != tv_->device().location) setDevice(d);
    }
    if (!groupNames_.isEmpty()) refreshGroup();
    if (quiet && devs.empty()) return;  // nothing new
    emit devicesFound(names, locs, tv_ ? qs(tv_->device().location) : QString());
    if (devs.empty()) {
        if (!quiet) emit message(QStringLiteral("Kein Fernseher gefunden – ist der TV eingeschaltet und im selben Netz? "
                                                "Anderes Netz/VPN: Optionen → Geräte → „IP-Gerät hinzufügen“"), true);
        online_ = false;
        updateRemote(false);  // the last known TV may still be switched on (Wake-on-LAN)
    }
}

void Controller::selectDevice(const QString& location) {
    if (tv_ && qs(tv_->device().location) == location) return;
    if (auto d = load_device(location.toStdString())) setDevice(*d);
    else emit message(QStringLiteral("Gerät antwortet nicht"), true);
}

void Controller::addManualDevice(const QString& address) {
    emit message(QStringLiteral("Frage %1 direkt an …").arg(address), false);
    auto pr = probe_device(address.toStdString());
    if (!pr.device) {
        emit message(qs(pr.error), true);
        return;
    }
    const DeviceInfo d = *pr.device;
    QSettings().setValue(QStringLiteral("devices/%1/address").arg(qs(d.friendly_name)), address.trimmed());
    if (std::none_of(found_.begin(), found_.end(), [&](const DeviceInfo& f) { return f.location == d.location; }))
        found_.push_back(d);
    setDevice(d);
    QStringList names, locs;
    for (auto& f : found_) {
        names << qs(f.friendly_name);
        locs << qs(f.location);
    }
    emit devicesFound(names, locs, qs(d.location));
    emit message(QStringLiteral("%1 (%2) hinzugefügt – wird ab jetzt immer direkt angefragt").arg(qs(d.friendly_name), qs(d.ip)), false);
}

void Controller::removeManualDevice(const QString& name) {
    QSettings().remove(QStringLiteral("devices/%1/address").arg(name));
    emit message(QStringLiteral("%1 wird nicht mehr direkt per IP angefragt").arg(name), false);
}

void Controller::emitPlaylist() { emit playlistChanged(files_, cur_); }

static QStringList expand(const QStringList& in) {
    std::vector<std::string> v;
    for (auto& f : in) v.push_back(is_live_source(f.toStdString()) ? f.toStdString() : QFileInfo(f).absoluteFilePath().toStdString());
    QStringList out;
    for (auto& f : expand_media_paths(v)) out << qs(f);
    return out;
}

void Controller::setFiles(const QStringList& files, bool playNow) {
    QStringList list = expand(files);
    if (list.isEmpty()) {
        emit message(QStringLiteral("Keine abspielbaren Dateien"), true);
        return;
    }
    files_ = list;
    cur_ = -1;
    emitPlaylist();
    if (opts_.normalize) prefetch_loudness(toStd(list));
    if (playNow) playIndex(0);
}

void Controller::addFiles(const QStringList& files) {
    QStringList list = expand(files);
    files_ << list;
    if (opts_.normalize) prefetch_loudness(toStd(list));
    emitPlaylist();
    emit message(QStringLiteral("%1 Datei(en) hinzugefügt").arg(list.size()), false);
}

void Controller::removeAt(int index) {
    if (index < 0 || index >= files_.size()) return;
    files_.removeAt(index);
    if (index < cur_) --cur_;
    else if (index == cur_) cur_ = -1;
    emitPlaylist();
}

void Controller::clearList() {
    files_.clear();
    cur_ = -1;
    emitPlaylist();
}

void Controller::reorder(const QStringList& files) {
    QString current = cur_ >= 0 && cur_ < files_.size() ? files_[cur_] : QString();
    files_ = files;
    cur_ = current.isEmpty() ? -1 : int(files_.indexOf(current));
    emitPlaylist();
}

void Controller::setPolicy(int policy) {
    opts_.policy = policy == 1 ? TranscodePolicy::Always : policy == 2 ? TranscodePolicy::Never : TranscodePolicy::Auto;
}

void Controller::setNormalize(bool on) {
    opts_.normalize = on;
    if (on) prefetch_loudness(toStd(files_));  // measure the playlist in the background
}

void Controller::setVizArgs(const QStringList& args) {
    opts_.viz_args.clear();
    for (const auto& a : args) opts_.viz_args.push_back(a.toStdString());
}

void Controller::setTracks(int audio, int subtitle) {
    if (!tv_ || !active_ || plan_.kind != Kind::Video) return;
    const QString path = qs(plan_.source);
    trackChoice_[path] = qMakePair(audio, subtitle);
    if (seriesMode_)
        if (auto ep = parse_episode(plan_.source)) {  // remember for the whole season (by track name, not number)
            auto lbl = [](const std::vector<Track>& v, int i) {
                return i >= 0 && size_t(i) < v.size() ? qs(v[size_t(i)].label) : QString();
            };
            QSettings().setValue(seasonKey(*ep), QStringList{lbl(plan_.audio_tracks, audio), lbl(plan_.subtitle_tracks, subtitle)});
        }
    opts_.audio_track = audio;
    opts_.subtitle_track = subtitle;
    std::string err;
    auto plan = plan_media(plan_.source, opts_, &err);
    if (!plan) {
        emit message(qs(err), true);
        return;
    }
    double at = qMax(0.0, lastPos_);
    plan_ = *plan;
    emit message(QStringLiteral("Wechsle Ton/Untertitel bei %1 …").arg(qs(fmt_time(at))), false);
    startCurrent(at);
}

void Controller::playIndex(int index) { playAt(index, 0, true); }
void Controller::playFrom(int index, double position) { playAt(index, position, false); }

void Controller::rememberPosition(double pos, double dur, bool final) {
    if (!resumeOn_ || !plan_.slides.empty()) return;  // a slideshow is no film
    if (!active_ || plan_.kind != Kind::Video || plan_.live || cur_ < 0 || cur_ >= files_.size()) return;
    const QString path = qs(plan_.source);
    if (dur <= 0 || pos < 0) return;
    if (resume::worth(pos, dur)) {
        if (final || std::fabs(pos - resumeSaved_) >= 10) {  // every ~10 s and when stopping
            resume::set(path, pos, dur);
            resumeSaved_ = pos;
        }
    } else if (pos >= dur - std::max(180.0, dur * 0.05)) {  // watched to the end (credits): forget
        if (resumeSaved_ >= 0 || final) resume::clear(path);
        resumeSaved_ = -1;
    }
}

void Controller::clearSession() {
    sessFiles_.clear();
    sessDurs_.clear();
    sessStarts_.clear();
    sessSs_ = 0;
    sessTrack_ = 0;
}

void Controller::playAt(int index, double offset, bool askResume) {
    if (index < 0 || index >= files_.size()) return;
    if (!tv_) {
        emit message(QStringLiteral("Kein Fernseher ausgewählt"), true);
        return;
    }
    if (active_ && lastPos_ >= 0) rememberPosition(lastPos_, plan_.duration, true);  // switching away from a film
    if (resumeOn_ && askResume && offset <= 0 && guess_kind(files_[index].toStdString()) == Kind::Video) {
        auto [rpos, rdur] = resume::get(files_[index]);
        if (rpos > 0) {
            emit resumeOffer(index, files_[index], rpos, rdur);
            return;
        }
    }
    resumeSaved_ = offset > 0 ? offset : -1;
    cur_ = index;
    emitPlaylist();
    QString name = qs(display_name(files_[index].toStdString()));
    emit message(QStringLiteral("Bereite vor: ") + name, false);
    emit status(QStringLiteral("LOADING"), -1, -1, -1, false);

    std::string err;
    slideRunEnd_ = -1;
    if (guess_kind(files_[index].toStdString()) == Kind::Image && buildSlideshow(index)) {
        startCurrent(offset);
        return;
    }
    auto choice = trackChoice_.value(files_[index], qMakePair(-1, autoSubs_ ? -2 : -1));
    opts_.audio_track = choice.first;
    opts_.subtitle_track = choice.second;
    auto plan = plan_media(files_[index].toStdString(), opts_, &err);
    if (!plan) {
        emit message(name + ": " + qs(err), true);
        active_ = false;
        clearSession();
        if (++failStreak_ < files_.size() && hasNext()) advance();
        else failStreak_ = 0;
        return;
    }
    // series: no own choice for this episode → the season's audio/subtitles (matched by name, then language)
    if (seriesMode_ && plan->kind == Kind::Video && !trackChoice_.contains(files_[index]))
        if (auto ep = parse_episode(plan->source)) {
            const QStringList want = QSettings().value(seasonKey(*ep)).toStringList();
            if (want.size() == 2) {
                auto find = [](const std::vector<Track>& v, const QString& label) {
                    if (label.isEmpty()) return -1;
                    for (size_t i = 0; i < v.size(); ++i)
                        if (qs(v[i].label) == label) return int(i);
                    const QString lang = label.section(QStringLiteral(" · "), 0, 0);
                    for (size_t i = 0; i < v.size(); ++i)
                        if (qs(v[i].label).section(QStringLiteral(" · "), 0, 0) == lang) return int(i);
                    return -1;
                };
                int a = find(plan->audio_tracks, want[0]), s = find(plan->subtitle_tracks, want[1]);
                if ((a >= 0 && a != plan->audio_sel) || s != plan->subtitle_sel) {
                    opts_.audio_track = a;
                    opts_.subtitle_track = s;
                    if (auto p2 = plan_media(files_[index].toStdString(), opts_, &err)) plan = p2;
                    trackChoice_[files_[index]] = qMakePair(a, s);
                }
            }
        }
    plan_ = *plan;
    clearSession();

    // Crossfade: following audio files become one continuous stream with overlapping transitions.
    if (crossfade_ > 0 && plan_.kind == Kind::Audio && !plan_.live) {
        QStringList files{files_[index]};
        QList<double> durs{plan_.duration};
        for (int j = index + 1; j < files_.size() && files.size() < 50; ++j) {
            if (guess_kind(files_[j].toStdString()) != Kind::Audio) break;
            auto pj = plan_media(files_[j].toStdString(), opts_, &err);
            if (!pj || pj->kind != Kind::Audio || pj->duration <= 1) break;
            files << files_[j];
            durs << pj->duration;
        }
        if (files.size() > 1) {
            sessFiles_ = files;
            sessDurs_ = durs;
            plan_.session_files.clear();
            plan_.session_durations.clear();
            for (const auto& f : files) plan_.session_files.push_back(f.toStdString());
            for (double d : durs) plan_.session_durations.push_back(d);
            plan_.crossfade = crossfade_;
            plan_.gains.clear();
            if (opts_.normalize)  // per song; songs not measured yet play unchanged (0 dB)
                for (const auto& f : files) {
                    auto l = cached_loudness(f.toStdString());
                    plan_.gains.push_back(l ? loudness_gain(*l) : 0.0);
                }
            plan_.duration = session_starts(plan_.session_durations, crossfade_, 0).back();
            if (plan_.mode != Mode::Visualize) {  // plain music: one crossfaded MP3 stream
                plan_.mode = Mode::Transcode;
                plan_.mime = "audio/mpeg";
                plan_.dlna_pn = "MP3";
            }
            plan_.reason = "Überblenden " + std::to_string(int(crossfade_)) + " s · " + std::to_string(files.size()) + " Titel";
        }
    }
    startCurrent(offset);
}

bool Controller::clampVizArgs(std::vector<std::string>& args) const {
    if (maxVizHeight_ <= 0) return false;
    int w = 0, h = 0;
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == "--width") w = std::atoi(args[i + 1].c_str());
        if (args[i] == "--height") h = std::atoi(args[i + 1].c_str());
    }
    if (h <= maxVizHeight_ || w <= 0) return false;
    int nw = (w * maxVizHeight_ / h) & ~1;
    for (size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == "--width") args[i + 1] = std::to_string(nw);
        if (args[i] == "--height") args[i + 1] = std::to_string(maxVizHeight_);
    }
    return true;
}

void Controller::startCurrent(double offset) {
    stopSync();
    bool clamped = plan_.mode == Mode::Visualize && clampVizArgs(plan_.stream_args);
    std::string url;
    // several TVs: one shared stream, all load it first and then start together
    auto cast = [&]() -> Renderer::Result {
        joined_.clear();
        if (extra_.empty()) return cast_plan(*tv_, server_, host_, plan_, offset, &url);
        std::vector<Renderer*> all{tv_.get()};
        for (auto& e : extra_) all.push_back(e.get());
        auto rs = cast_group(all, server_, plan_, offset, &url);
        for (size_t i = 1; i < rs.size(); ++i) {
            if (rs[i].ok) joined_.insert(all[i]->device().location);
            else emit message(QStringLiteral("%1: %2").arg(qs(all[i]->device().friendly_name), qs(rs[i].error)), true);
        }
        return rs[0];
    };
    fetchBase_.clear();
    fetchBase_[tv_->device().ip] = server_.media_requests_from(tv_->device().ip);
    for (auto& e : extra_) fetchBase_[e->device().ip] = server_.media_requests_from(e->device().ip);
    auto r = cast();
    if (!r.ok && plan_.mode == Mode::Visualize && maxVizHeight_ != 1080) {
        // the TV refused the resolution (e.g. 4K on a Full-HD set): remember it and retry in 1080p
        int maxH = maxVizHeight_;
        maxVizHeight_ = 1080;
        if (clampVizArgs(plan_.stream_args)) {
            QSettings().setValue(QStringLiteral("tvlimits/%1/maxVizHeight").arg(savedName_), 1080);
            clamped = true;
            r = cast();
        } else {
            maxVizHeight_ = maxH;
        }
    }
    if (!r.ok) {
        active_ = false;
        emit message(QStringLiteral("TV lehnt ab: ") + qs(r.error), true);
        return;
    }
    failStreak_ = 0;
    currentUrl_ = url;
    offset_ = is_streamed(plan_) ? offset : 0;
    pendingSeek_ = is_streamed(plan_) ? 0 : offset;
    active_ = true;
    started_ = false;
    slidePaused_ = false;
    lastPos_ = offset;
    streamPos_ = -1;
    stallRel_ = -1;
    syncDone_ = joined_.empty() || plan_.kind == Kind::Image;  // align the TVs once they all run
    playingTicks_ = 0;
    fetchChecked_ = false;
    since_.restart();
    slide_.restart();
    if (inSession()) {
        sessSs_ = offset;
        sessStarts_ = session_starts(plan_.session_durations, plan_.crossfade, offset);
        sessTrack_ = 0;
    }
    if (plan_.mode == Mode::Visualize && !plan_.slides.empty()) {  // slideshow: photos + its music for the mirror
        QStringList imgs, mf;
        QList<double> md;
        for (const auto& s : plan_.slides) imgs << qs(s);
        for (const auto& f : plan_.session_files) mf << qs(f);
        for (double d : plan_.session_durations) md << d;
        if (mf.isEmpty()) mf << QStringLiteral("silence");
        emit slidesChanged(imgs, plan_.slide_seconds, plan_.slide_captions, plan_.places_online);
        emit vizSession(mf, md, mf.size() > 1 ? plan_.crossfade : 0.0, offset);
    } else if (plan_.mode == Mode::Visualize) {
        emit slidesChanged({}, 0, false, false);
        QStringList vf = inSession() ? sessFiles_ : QStringList{qs(plan_.source)};
        QList<double> vd = inSession() ? sessDurs_ : QList<double>{plan_.duration};
        emit vizSession(vf, vd, inSession() ? plan_.crossfade : 0.0, offset);
    }

    QString info = qs(plan_.summary) + QStringLiteral("  ·  ") + qs(mode_name(plan_.mode));
    if (!plan_.reason.empty()) info += QStringLiteral(" (") + qs(plan_.reason) + ")";
    if (clamped) info += QStringLiteral("  ·  1080p – der Fernseher kann keine höhere Auflösung");
    int kind = plan_.kind == Kind::Image ? 0 : plan_.kind == Kind::Audio ? 2 : 1;
    emit nowPlaying(qs(plan_.source), info, kind, int(plan_.mode), inSession() ? sessDurs_.value(0) : plan_.duration);
    {
        QList<double> starts;
        QStringList titles;
        for (const auto& c : plan_.chapters) {
            starts << c.start;
            titles << qs(c.title);
        }
        emit chaptersChanged(starts, titles);
    }
    QStringList al, sl;
    for (const auto& t : plan_.audio_tracks) al << qs(t.label);
    for (const auto& t : plan_.subtitle_tracks) sl << qs(t.label);
    emit tracksChanged(al, plan_.audio_sel, sl, plan_.subtitle_sel);
    if (offset <= 0) emit message(QStringLiteral("Spiele: ") + qs(display_name(plan_.source)), false);
}

bool Controller::isCurrentUri(const std::string& uri) const {
    if (uri.empty() || currentUrl_.empty()) return true;  // TV doesn't report it: trust the state
    if (uri == currentUrl_) return true;
    // some renderers drop the query or rewrite the host: compare the path
    auto path = [](const std::string& u) {
        size_t s = u.find("/media/");
        return s == std::string::npos ? u : u.substr(s);
    };
    return path(uri) == path(currentUrl_);
}

bool Controller::hasNext() const { return repeat_ ? !files_.isEmpty() : cur_ + 1 < files_.size(); }

void Controller::restartVisualization() {
    if (!tv_ || !active_ || plan_.mode != Mode::Visualize || opts_.viz_args.empty()) return;
    plan_.stream_args = opts_.viz_args;
    if (!plan_.afilter.empty()) plan_.stream_args.insert(plan_.stream_args.end(), {"--af", plan_.afilter});  // plugin sound filters
    if (plan_.live) startCurrent(0);
    else seekTo(qMax(0.0, lastPos_));
}

void Controller::setSlideshow(bool video, int music, const QString& dir, const QStringList& vizArgs) {
    slideVideo_ = video;
    slideMusic_ = music;
    slideMusicDir_ = dir;
    slideArgs_.clear();
    for (const auto& a : vizArgs) slideArgs_.push_back(a.toStdString());
}

// Photos from `index` on (as long as they are photos) + background music → one music video stream.
bool Controller::buildSlideshow(int index) {
    if (!slideVideo_ || slideArgs_.empty()) return false;
    QStringList images;
    int last = index;
    for (int j = index; j < files_.size() && guess_kind(files_[j].toStdString()) == Kind::Image; ++j) {
        images << files_[j];
        last = j;
    }
    if (images.size() < 2) return false;  // a single photo: show it as a photo
    QStringList music;
    if (slideMusic_ == 0) {
        for (const auto& f : files_)
            if (guess_kind(f.toStdString()) == Kind::Audio && !is_live_source(f.toStdString())) music << f;
    } else if (slideMusic_ == 1 && !slideMusicDir_.isEmpty()) {
        for (auto& f : expand_media_paths({slideMusicDir_.toStdString()}))
            if (guess_kind(f) == Kind::Audio) music << qs(f);
    }
    const double interval = interval_ > 0 ? interval_ : 8;
    const double total = images.size() * interval;
    Plan p;
    p.kind = Kind::Video;
    p.mode = Mode::Visualize;
    p.source = images.front().toStdString();
    p.mime = "video/mpeg";
    p.upnp_class = "object.item.videoItem";
    p.duration = total;
    p.slide_seconds = interval;
    p.slide_captions = opts_.photo_captions;
    p.places_online = opts_.places_online;
    for (const auto& i : images) p.slides.push_back(i.toStdString());
    // background music: repeated until the show is covered (crossfaded), at most 60 songs
    std::vector<std::pair<std::string, double>> songs;
    for (const auto& m : music.mid(0, 30)) {
        std::string err;
        if (auto pm = plan_media(m.toStdString(), opts_, &err); pm && pm->duration > 5) songs.push_back({m.toStdString(), pm->duration});
    }
    double covered = 0;
    for (size_t k = 0; !songs.empty() && covered < total && p.session_files.size() < 60; ++k) {
        const auto& s = songs[k % songs.size()];
        p.session_files.push_back(s.first);
        p.session_durations.push_back(s.second);
        covered += s.second - (p.session_files.size() > 1 ? crossfade_ : 0);
    }
    p.crossfade = crossfade_ > 0 ? crossfade_ : 2;
    p.stream_args = slideArgs_;
    p.reason = "Diashow · " + std::to_string(images.size()) + " Bilder" +
               (songs.empty() ? std::string(" · ohne Musik") : " · Musik: " + std::to_string(songs.size()) + " Titel");
    p.summary = p.reason;
    plan_ = p;
    clearSession();
    // music from the playlist was the show's soundtrack: don't play the songs right after it again
    if (slideMusic_ == 0 && !songs.empty())
        while (last + 1 < files_.size() && guess_kind(files_[last + 1].toStdString()) == Kind::Audio &&
               !is_live_source(files_[last + 1].toStdString()))
            ++last;
    slideRunEnd_ = last;
    return true;
}

void Controller::forgetLimits(const QString& deviceName) {
    if (deviceName == savedName_) maxVizHeight_ = 0;
}

void Controller::setNightMode(bool on) {
    if (opts_.night == on) return;
    opts_.night = on;
    if (tv_ && active_ && plan_.kind == Kind::Video && plan_.audio_stream >= 0 && lastPos_ >= 0) {
        emit message(on ? QStringLiteral("Nachtmodus an – Film läuft an derselben Stelle weiter …")
                        : QStringLiteral("Nachtmodus aus – Film läuft an derselben Stelle weiter …"), false);
        setTracks(plan_.audio_sel, plan_.subtitle_sel);
    }
}

void Controller::setSubtitleStyle(int size, int pos, bool autoExternal) {
    const bool changed = size != opts_.sub_size || pos != opts_.sub_pos;
    opts_.sub_size = size;
    opts_.sub_pos = pos;
    autoSubs_ = autoExternal;
    // a running video with burned-in plain subtitles: restart it at the same spot with the new style
    if (changed && tv_ && active_ && plan_.kind == Kind::Video && plan_.subtitle_sel >= 0 && lastPos_ >= 0) {
        const auto& t = plan_.subtitle_tracks[size_t(plan_.subtitle_sel)];
        if (t.codec == "subrip" || t.codec == "webvtt" || t.codec == "mov_text") setTracks(plan_.audio_sel, plan_.subtitle_sel);
    }
}

bool Controller::queueNextEpisode() {
    if (!seriesMode_ || cur_ < 0 || cur_ >= files_.size()) return false;
    const QString nxt = qs(next_episode(files_[cur_].toStdString()));
    if (nxt.isEmpty()) return false;
    if (files_.value(cur_ + 1) == nxt) return true;
    for (int i = files_.size() - 1; i > cur_; --i)  // already further down the list: move it up
        if (files_[i] == nxt) files_.removeAt(i);
    files_.insert(cur_ + 1, nxt);
    emitPlaylist();
    emit message(QStringLiteral("Serienmodus: nächste Folge ") + QFileInfo(nxt).fileName(), false);
    return true;
}

void Controller::advance() {
    if (plan_.kind == Kind::Video) queueNextEpisode();
    int n = cur_ + 1;
    if (n >= files_.size()) {
        if (repeat_ && !files_.isEmpty()) n = 0;
        else {
            active_ = false;
            emit message(QStringLiteral("Ende der Wiedergabeliste"), false);
            return;
        }
    }
    playIndex(n);
}

void Controller::next() {
    if (files_.isEmpty()) return;
    if (cur_ + 1 >= files_.size() && !repeat_ && !(guess_kind(files_.value(cur_).toStdString()) == Kind::Video && queueNextEpisode())) {
        emit message(QStringLiteral("Das ist schon der letzte Eintrag"), false);
        return;
    }
    advance();
}

void Controller::prev() {
    if (files_.isEmpty()) return;
    if (active_ && plan_.kind != Kind::Image && lastPos_ > 5) {
        seekTo(0);
        return;
    }
    int n = cur_ - 1;
    if (n < 0) n = repeat_ ? files_.size() - 1 : 0;
    playIndex(n);
}

void Controller::togglePause() {
    if (!tv_) return;
    if (!active_) {
        if (cur_ >= 0) playIndex(cur_);
        else if (!files_.isEmpty()) playIndex(0);
        return;
    }
    if (plan_.kind == Kind::Image) {
        slidePaused_ = !slidePaused_;
        slide_.restart();
        emit message(slidePaused_ ? QStringLiteral("Diashow angehalten") : QStringLiteral("Diashow läuft weiter"), false);
        return;
    }
    std::string st = tv_->transport_state();
    const bool pausing = st == "PLAYING";
    if (!joined_.empty()) {
        stopSync();
        forget_play_times();  // the next measurement is no fresh start
        forExtras([pausing](Renderer& x) { pausing ? x.pause() : x.play(); });
        if (!pausing) { syncDone_ = false; playingTicks_ = 0; }  // re-align after the pause
    }
    auto r = pausing ? tv_->pause() : tv_->play();
    if (!r.ok) emit message(qs(r.error), true);
    tick();
}

void Controller::stopPlayback() {
    if (!tv_) return;
    if (active_ && lastPos_ >= 0) rememberPosition(lastPos_, plan_.duration, true);
    stopSync();
    tv_->stop();
    forExtras([](Renderer& x) { x.stop(); });
    active_ = false;
    emit message(QStringLiteral("Gestoppt"), false);
    tick();
}

void Controller::replanAtPosition() {
    if (!tv_ || !active_ || plan_.kind == Kind::Image) return;
    if (plan_.live) {  // radio / PC sound: there is no position – just start the stream again with the filters
        if (starts_with(plan_.source, "screen:")) return;  // screen mirroring has no plugin filters
        emit message(QStringLiteral("Plugin-Einstellung geändert – Live-Strom startet neu …"), false);
        playAt(cur_, 0, false);
        return;
    }
    const double pos = std::max(0.0, lastPos_);
    emit message(QStringLiteral("Plugin-Einstellung geändert – starte neu bei %1 …").arg(qs(fmt_time(pos))), false);
    if (inSession()) {
        const int idx = int(files_.indexOf(sessFiles_.value(sessTrack_)));
        if (idx >= 0) playAt(idx, pos, false);
        return;
    }
    playAt(cur_, pos, false);
}

void Controller::seekTo(double seconds) {
    if (!tv_ || !active_ || plan_.kind == Kind::Image) return;
    if (plan_.live) {
        emit message(QStringLiteral("Live-Quelle – Spulen nicht möglich"), false);
        return;
    }
    if (inSession()) {
        double d = sessDurs_.value(sessTrack_, -1);
        if (d > 0) seconds = qBound(0.0, seconds, d - 1);
        int idx = int(files_.indexOf(sessFiles_.value(sessTrack_)));
        if (idx < 0) return;
        emit message(QStringLiteral("Springe zu %1 (Stream wird neu gestartet) …").arg(qs(fmt_time(seconds))), false);
        playAt(idx, seconds);
        lastPos_ = seconds;
        return;
    }
    if (plan_.duration > 0) seconds = qBound(0.0, seconds, plan_.duration - 1);
    if (is_streamed(plan_)) {
        emit message(QStringLiteral("Springe zu %1 (Stream wird neu gestartet) …").arg(qs(fmt_time(seconds))), false);
        startCurrent(seconds);
    } else {
        stopSync();
        forExtras([seconds](Renderer& x) { x.seek(seconds); });
        auto r = tv_->seek(seconds);
        if (!r.ok) emit message(qs(r.error), true);
        if (!joined_.empty()) { syncDone_ = false; playingTicks_ = 0; forget_play_times(); }
    }
    lastPos_ = seconds;
}

void Controller::seekRelative(double delta) {
    if (active_ && plan_.kind == Kind::Image) {
        delta > 0 ? next() : prev();
        return;
    }
    seekTo(qMax(0.0, lastPos_) + delta);
}

void Controller::setVolume(int v) {
    if (tv_) tv_->set_volume(v);
}

void Controller::toggleMute() {
    if (!tv_) return;
    if (auto m = tv_->mute()) {
        tv_->set_mute(!*m);
        forExtras([on = !*m](Renderer& x) { x.set_mute(on); });
    }
    tick();
}

void Controller::tick() {
    if (!tv_) {
        emit status(QStringLiteral("OFFLINE"), -1, -1, -1, false);
        if (!offlineSearch_.isValid() || offlineSearch_.elapsed() > 20000) {  // TV switched on meanwhile?
            offlineSearch_.restart();
            discover(true);
        }
        return;
    }
    std::string st = tv_->transport_state();
    if (st.empty()) {
        if (lastState_ != "OFFLINE") {
            emit message(QStringLiteral("Fernseher nicht erreichbar"), true);
            online_ = false;
            updateRemote(false);
            offlineSearch_.restart();
        } else if (offlineSearch_.elapsed() > 20000) {  // back on (new port after a restart)? find it again
            offlineSearch_.restart();
            discover(true);
        }
        lastState_ = "OFFLINE";
        emit status(lastState_, -1, -1, -1, false);
        return;
    }
    int vol = tv_->volume().value_or(-1);
    bool muted = tv_->mute().value_or(false);
    double pos = -1, dur = -1;
    QString state = qs(st);

    if (active_ && !fetchChecked_ && since_.elapsed() > 8000) {
        // accepted, but never fetched from us: the TV can't reach the PC (firewall, VPN, other subnet)
        fetchChecked_ = true;
        auto check = [&](const DeviceInfo& d) {
            if (server_.media_requests_from(d.ip) == fetchBase_[d.ip])
                emit message(qs(fetch_problem_hint(d.friendly_name, local_ip_for(d.ip), server_.port())), true);
        };
        check(tv_->device());
        for (auto& e : extra_)
            if (joined_.count(e->device().location)) check(e->device());
    }
    if (active_) {
        if (st == "PLAYING" || st == "PAUSED_PLAYBACK") started_ = true;
        if (plan_.kind == Kind::Image) {
            state = slidePaused_ ? QStringLiteral("PAUSED_PLAYBACK") : QStringLiteral("PLAYING");
            if (interval_ > 0 && !slidePaused_ && hasNext() && slide_.elapsed() >= interval_ * 1000LL) {
                advance();
                return;
            }
        } else {
            auto p = tv_->position();
            const bool ours = p && isCurrentUri(p->uri);
            const bool running = st == "PLAYING" || st == "PAUSED_PLAYBACK";
            // only a state that belongs to *our* stream counts (after a switch the TV briefly reports the old one)
            if (running && ours && since_.elapsed() > 300) started_ = true;
            if (started_ && running && ours && p->rel >= 0) streamPos_ = p->rel;

            double total = -1;  // length of the running stream
            if (inSession()) {
                total = sessStarts_.empty() ? -1 : sessStarts_.back();
                if (streamPos_ >= 0) {
                    const double mixPos = streamPos_ * plan_.speed;  // speed plugin: position in the mix
                    int k = 0;
                    for (int i = 0; i + 1 < int(sessStarts_.size()) - 1 && sessStarts_[size_t(i + 1)] <= mixPos; ++i) k = i + 1;
                    if (k != sessTrack_ && k < sessFiles_.size()) {
                        // the next song of the crossfade session is now playing
                        sessTrack_ = k;
                        int idx = int(files_.indexOf(sessFiles_[k]));
                        if (idx >= 0) cur_ = idx;
                        emitPlaylist();
                        QString info = QStringLiteral("Titel %1 von %2  ·  %3 (Überblenden %4 s)")
                                           .arg(k + 1).arg(sessFiles_.size()).arg(qs(mode_name(plan_.mode))).arg(int(plan_.crossfade));
                        emit nowPlaying(sessFiles_[k], info, 2, int(plan_.mode), sessDurs_[k]);
                        emit message(QStringLiteral("Spiele: ") + qs(display_name(sessFiles_[k].toStdString())), false);
                    }
                    pos = mixPos - sessStarts_[size_t(sessTrack_)] + (sessTrack_ == 0 ? sessSs_ : 0.0);
                }
                dur = sessDurs_.value(sessTrack_, -1);
            } else if (is_streamed(plan_)) {
                if (streamPos_ >= 0) pos = streamPos_ * plan_.speed + offset_;  // speed plugin: stream runs faster/slower
                dur = plan_.duration;
                total = plan_.duration > 0 ? plan_.duration - offset_ : -1;
            } else {
                if (streamPos_ >= 0) pos = streamPos_;
                dur = p && p->duration > 0 ? p->duration : plan_.duration;
                total = dur;
            }
            // several TVs: once everything has been running for a few seconds, align them (in the background)
            playingTicks_ = st == "PLAYING" && ours ? playingTicks_ + 1 : 0;
            if (!syncDone_ && playingTicks_ >= 3 && pendingSeek_ <= 0) startSync();
            if (pos >= 0) lastPos_ = pos;
            if (pos >= 0 && started_) rememberPosition(pos, dur, false);
            if (plan_.mode == Mode::Visualize && started_ && streamPos_ >= 0)
                emit vizClock((inSession() ? sessSs_ : offset_) + streamPos_ * plan_.speed);
            if (started_ && pendingSeek_ > 0 && st == "PLAYING") {
                forExtras([s = pendingSeek_](Renderer& x) { x.seek(s); });
                playingTicks_ = 0;
                forget_play_times();
                tv_->seek(pendingSeek_);
                lastPos_ = pendingSeek_;
                pendingSeek_ = 0;
            }

            // safety net: some streams end without a STOPPED – position frozen right before the end
            bool frozenAtEnd = false;
            if (started_ && st == "PLAYING" && ours && p->rel >= 0 && total > 0 && total - p->rel < 15) {
                if (std::fabs(p->rel - stallRel_) < 0.01) frozenAtEnd = stallTimer_.elapsed() > 6000;
                else { stallRel_ = p->rel; stallTimer_.restart(); }
            }

            const bool stopped = st == "STOPPED" || st == "NO_MEDIA_PRESENT";
            if ((started_ && stopped && since_.elapsed() > 2500) || frozenAtEnd) {
                bool nearEnd = frozenAtEnd || total <= 0 || streamPos_ < 0 || total - streamPos_ * plan_.speed < 20 * plan_.speed;  // total: media time
                // Weiterschauen: finished → forget; stopped on the TV in the middle → remember
                if (plan_.kind == Kind::Video && plan_.duration > 0)
                    rememberPosition(nearEnd && streamPos_ >= 0 ? plan_.duration : lastPos_, plan_.duration, true);
                active_ = false;
                if (slideRunEnd_ >= 0 && nearEnd) cur_ = slideRunEnd_;  // continue after the last photo of the show
                if (inSession() && nearEnd) {  // continue after the last song of the session
                    int idx = int(files_.indexOf(sessFiles_.last()));
                    if (idx >= 0) cur_ = idx;
                }
                if (nearEnd && (hasNext() || (plan_.kind == Kind::Video && queueNextEpisode()))) {
                    advance();
                    return;
                }
                emit message(nearEnd ? QStringLiteral("Wiedergabe beendet") : QStringLiteral("Am Fernseher gestoppt"), false);
            } else if (!started_ && since_.elapsed() > 45000) {
                active_ = false;
                emit message(QStringLiteral("Der Fernseher hat die Wiedergabe nicht gestartet (Format/Firewall?)"), true);
            } else if (!started_) {
                state = QStringLiteral("LOADING");
            }
        }
    } else if (st == "PLAYING" || st == "PAUSED_PLAYBACK" || st == "TRANSITIONING") {
        state = QStringLiteral("FOREIGN");  // something else plays on the TV
    } else {
        state = QStringLiteral("IDLE");
    }
    lastState_ = state;
    emit status(state, pos, dur, vol, muted);
}
