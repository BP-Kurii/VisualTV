// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "mainwindow.hpp"
#include "songinfo.hpp"

#include "pluginui.hpp"
#include "optionsdialog.hpp"
#include "firetvclient.hpp"
#include "firetvdialog.hpp"
#include "firetvwizard.hpp"
#include "pcsound.hpp"
#include "phoneaudio.hpp"
#include "phoneremote.hpp"
#include "radiodialog.hpp"
#include "settings.hpp"
#include "resume.hpp"
#include "appicon.hpp"
#include "controller.hpp"
#include "net.hpp"
#include "mpris.hpp"
#include "theme.hpp"
#include "util.hpp"
#include "vizconfig.hpp"
#include "viz/effects.hpp"

#include <algorithm>
#include "vizdialog.hpp"
#include "vizrunner.hpp"
#include "media.hpp"
#include "widgets.hpp"
#include "i18n_qt.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QMenu>
#include <QProcess>
#include <QLineEdit>
#include <QInputDialog>
#include <QMessageBox>
#include <QNetworkInterface>
#include <QSysInfo>
#include <QUrl>
#include <QUuid>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSpinBox>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <thread>

namespace {

QFrame* panel(QWidget* parent) {
    auto* f = new QFrame(parent);
    f->setObjectName(QStringLiteral("panel"));
    return f;
}

QLabel* label(const QString& text, const char* objName, QWidget* parent) {
    auto* l = new QLabel(text, parent);
    l->setObjectName(QString::fromLatin1(objName));
    return l;
}

// One frame of `path` at `t` seconds as an image (ffmpeg, fast keyframe seek).
QImage grabFrame(const QString& path, double t, int width) {
    std::vector<std::string> args = {"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error"};
    if (t > 0) args.insert(args.end(), {"-ss", std::to_string(t)});
    args.insert(args.end(), {"-i", path.toStdString(), "-frames:v", "1", "-an", "-vf",
                             "scale=" + std::to_string(width) + ":-2", "-f", "image2pipe", "-c:v", "mjpeg", "-q:v", "4",
                             "pipe:1"});
    std::string out;
    visualtv::run_capture(args, out);
    return QImage::fromData(reinterpret_cast<const uchar*>(out.data()), int(out.size()));
}

const QStringList kMediaFilter = {"*.jpg", "*.jpeg", "*.png", "*.webp", "*.avif", "*.heic", "*.heif", "*.gif", "*.bmp",
                                  "*.tif", "*.tiff", "*.mp4", "*.m4v", "*.mkv", "*.avi", "*.mov", "*.webm", "*.mpg",
                                  "*.mpeg", "*.ts", "*.m2ts", "*.mts", "*.wmv", "*.flv", "*.3gp", "*.mp3", "*.wav",
                                  "*.flac", "*.ogg", "*.opus", "*.m4a", "*.aac"};

}  // namespace

template <typename F>
void MainWindow::call(F f) {
    QMetaObject::invokeMethod(ctrl_, f, Qt::QueuedConnection);
}

MainWindow::MainWindow(Controller* controller, bool startHidden) : ctrl_(controller), startHidden_(startHidden) {
    setWindowTitle(QStringLiteral("VisualTV"));
    setWindowIcon(makeAppIcon());
    setAcceptDrops(true);
    resize(1180, 760);
    buildUi();
    buildShortcuts();

    connect(ctrl_, &Controller::devicesFound, this, [this](const QStringList& names, const QStringList& locs, const QString& cur) {
        QSignalBlocker b(tvBox_);
        tvBox_->clear();
        for (int i = 0; i < names.size(); ++i) tvBox_->addItem(names[i], locs[i]);
        int idx = tvBox_->findData(cur);
        if (idx >= 0) tvBox_->setCurrentIndex(idx);
        if (optionsDlg_) optionsDlg_->setDevices(names, locs, cur);
    });
    connect(ctrl_, &Controller::deviceChanged, this, [this](const QString& name, const QString& loc) {
        QSignalBlocker b(tvBox_);
        int idx = tvBox_->findData(loc);
        if (idx < 0) { tvBox_->addItem(name, loc); idx = tvBox_->count() - 1; }
        tvBox_->setCurrentIndex(idx);
        if (optionsDlg_) {
            QStringList ns, ls;
            for (int i = 0; i < tvBox_->count(); ++i) { ns << tvBox_->itemText(i); ls << tvBox_->itemData(i).toString(); }
            optionsDlg_->setDevices(ns, ls, loc);
        }
        QSettings s;
        s.setValue("device/location", loc);
        s.setValue("device/name", name);
    });
    connect(ctrl_, &Controller::pcRendererFailed, this, [this] {
        if (pcBtn_) pcBtn_->setChecked(false);
    });
    connect(ctrl_, &Controller::groupChanged, this, [this](const QStringList& active, const QStringList& missing) {
        groupActive_ = active;
        groupMissing_ = missing;
        QStringList parts;
        for (const auto& n : active) parts << QStringLiteral("+ ") + n;
        for (const auto& n : missing) parts << T("main.group.member_off").arg(n);
        groupLbl_->setText(parts.join(QStringLiteral("  ")));
        groupLbl_->setVisible(!parts.isEmpty());
        groupLbl_->setToolTip(T("main.group.label_tip"));
    });
    connect(ctrl_, &Controller::remoteStatus, this,
            [this](const QString& name, const QString& kind, bool paired, bool canOff, bool canWake, bool online) {
                tvOnline_ = online;
                const bool usable = online ? canOff : canWake;
                powerBtn_->setVisible(canOff || canWake);
                powerBtn_->setEnabled(usable);
                powerBtn_->setToolTip(online ? (canOff ? (paired ? T("main.power.off_tip").arg(name)
                                                                 : T("main.power.off_pair_tip").arg(name))
                                                       : T("main.power.cannot_off_tip").arg(name))
                                             : (canWake ? T("main.power.wake_tip").arg(name)
                                                        : T("main.power.is_off_tip").arg(name)));
                if (!online && tvBox_->count() == 0) tvBox_->setPlaceholderText(T("main.tv.placeholder_off").arg(name));
                if (optionsDlg_) optionsDlg_->refreshDevicesView();
                Q_UNUSED(kind);
            });
    connect(ctrl_, &Controller::pairCodeShown, this, &MainWindow::askPairCode);
    connect(ctrl_, &Controller::playlistChanged, this, &MainWindow::onPlaylist);
    connect(ctrl_, &Controller::nowPlaying, this, &MainWindow::onNowPlaying);
    connect(ctrl_, &Controller::resumeOffer, this, &MainWindow::onResumeOffer);
    connect(ctrl_, &Controller::status, this, &MainWindow::onStatus);
    connect(ctrl_, &Controller::message, this, &MainWindow::onMessage);
    connect(ctrl_, &Controller::slidesChanged, this, [this](const QStringList& imgs, double interval, bool cap, bool online) {
        if (mirror_) mirror_->setSlides(imgs, interval, cap, online);
    });
    connect(ctrl_, &Controller::vizSession, this,
            [this](const QStringList& files, const QList<double>& durs, double xf, double ss) {
                vizFiles_ = files;
                vizDurs_ = durs;
                vizXf_ = xf;
                vizSs_ = ss;
                mirror_->configure(VizConfig::load(), theme().accent, theme().accent2, QSize(512, 288));
                mirror_->startSession(files, durs, xf, ss, files.value(0), ss);
                vizPlaying_ = true;
            });
    connect(ctrl_, &Controller::vizClock, this, [this](double t) {
        if (!vizPlaying_ || vizFiles_.isEmpty()) return;
        if (mirror_->running() && qAbs(mirror_->position() - t) < 2.0) return;
        // drifted (or restarted): continue the mirror where the TV is – find the song at stream time t
        std::vector<double> d(vizDurs_.begin(), vizDurs_.end());
        double T = t - vizSs_;
        int k = 0;
        double local = t;
        if (vizFiles_.size() > 1 && d.size() == size_t(vizFiles_.size())) {
            auto st = visualtv::session_starts(d, vizXf_, vizSs_);
            for (int i = 1; i < vizFiles_.size(); ++i)
                if (st[size_t(i)] <= T) k = i;
            local = T - st[size_t(k)] + (k == 0 ? vizSs_ : 0.0);
        }
        mirror_->startSession(vizFiles_.mid(k), vizDurs_.mid(k), vizXf_, local, vizFiles_.value(0), t);
    });
    connect(ctrl_, &Controller::tracksChanged, this, [this](const QStringList& al, int as, const QStringList& sl, int ss) {
        QSignalBlocker b1(audioBox_), b2(subBox_);
        audioBox_->clear();
        for (int i = 0; i < al.size(); ++i) audioBox_->addItem(al[i], i);
        audioBox_->setCurrentIndex(qMax(0, as));
        subBox_->clear();
        subBox_->addItem(T("main.track.subtitle_off"), -1);
        for (int i = 0; i < sl.size(); ++i) subBox_->addItem(sl[i], i);
        subBox_->setCurrentIndex(ss + 1);
        audioBox_->setEnabled(al.size() > 1);
        trackRow_->setVisible(al.size() > 1 || !sl.isEmpty());
    });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &MainWindow::applyTheme);

    loadSettings();
    applyTheme();
    buildTray();
    mpris_ = new Mpris(this);
    connectMpris();

    mirror_ = new VizRunner(this);
    connect(mirror_, &VizRunner::frame, tv_, &TvScreen::setThumbnail);
    phone_ = new PhoneRemote(ctrl_, this);
    connect(mirror_, &VizRunner::frame, phone_, &PhoneRemote::setPreview);
    connect(phone_, &PhoneRemote::vizChanged, this, [this] {
        pushVizConfig();
        call([c = ctrl_] { c->restartVisualization(); });
    });
    connect(phone_, &PhoneRemote::powerRequested, this, [this] { call([c = ctrl_] { c->powerToggle(); }); });
    connect(phone_, &PhoneRemote::screenRequested, this, [this] { mirrorScreen(); });
    connect(phone_, &PhoneRemote::stopRequested, this, &MainWindow::stopAll);
    if (visualtv::pc_sound_mute_supported()) std::thread(visualtv::pc_sound_restore).detach();  // muted by a crash?
    // Fire TV stick (ADB) – also for the phone remote
    ftv_ = new FireTvClient(this);
    auto pushFtv = [this] { updateFireTvForTv(false); };
    connect(ftv_, &FireTvClient::appsChanged, this, pushFtv);
    connect(ftv_, &FireTvClient::status, this, pushFtv);
    connect(ftv_, &FireTvClient::linksChanged, this, [this] { updateFireTvForTv(true); });
    connect(ftv_, &FireTvClient::sticksChanged, this, [this] { updateFireTvForTv(true); });
    connect(tvBox_, &QComboBox::currentIndexChanged, this, [this] { updateFireTvForTv(true); });
    // on start: find the sticks and which TV each one is plugged into (quietly, screenshots only)
    if (!FireTvClient::knownSticks().isEmpty() || !QSettings().value("firetv/ip").toString().isEmpty())
        QTimer::singleShot(8000, this, [this] {
            connect(ftv_, &FireTvClient::sticksChanged, ftv_, &FireTvClient::detectLinks, Qt::SingleShotConnection);
            ftv_->discoverAll();
        });
    connect(phone_, &PhoneRemote::fireTvCommand, this, [this](const QString& kind, const QString& value) {
        if (kind == QLatin1String("key")) ftv_->key(value);
        else if (kind == QLatin1String("text")) ftv_->text(value, false);
        else if (kind == QLatin1String("search")) ftv_->text(value, true);
        else if (kind == QLatin1String("app")) ftv_->launch(value);
    });
    if (!QSettings().value("firetv/ip").toString().isEmpty()) ftv_->connectDevice();  // known stick: connect quietly
    // phone sound via Bluetooth
    phoneAudio_ = new PhoneAudio(this);
    connect(phoneAudio_, &PhoneAudio::message, this, &MainWindow::onMessage);
    // automatic start: when the phone plays (also retried – e.g. the TV wasn't found yet at program start),
    // unless the user stopped it or something else from VisualTV is playing
    auto autoStart = [this] {
        if (!phoneAudio_->active() || phoneSuppressed_ || !AppSettings::load().phoneAutoTv) return;
        if (currentPath_ == QLatin1String("phone:") && (state_ == QLatin1String("PLAYING") || state_ == QLatin1String("LOADING"))) return;
        if (currentPath_ != QLatin1String("phone:") && (state_ == QLatin1String("PLAYING") || state_ == QLatin1String("PAUSED_PLAYBACK"))) return;
        if (state_ == QLatin1String("OFFLINE") || state_.isEmpty()) return;  // no TV yet – the retry comes back
        if (state_ == QLatin1String("FOREIGN")) return;  // another DLNA source plays on the TV
        onMessage(T("main.phone.autostart").arg(phoneAudio_->activePhone()), false);
        playPhoneSound();
    };
    connect(phoneAudio_, &PhoneAudio::playing, this, autoStart);
    phoneRetry_ = new QTimer(this);
    phoneRetry_->setInterval(5000);
    connect(phoneRetry_, &QTimer::timeout, this, autoStart);
    phoneRetry_->start();
    connect(phoneAudio_, &PhoneAudio::stopped, this, [this] {
        phoneSuppressed_ = false;  // next time the phone plays, it may start again
        if (currentPath_ != QLatin1String("phone:") || !AppSettings::load().phoneAutoTv) return;
        if (state_ != QLatin1String("PLAYING") && state_ != QLatin1String("LOADING")) return;
        onMessage(T("main.phone.stopped"), false);
        call([c = ctrl_] { c->stopPlayback(); });
    });
    applySettings(AppSettings::load());
    connect(&SettingsHub::instance(), &SettingsHub::changed, this, &MainWindow::applySettings);

    if (!startHidden_) show();
}

// ------------------------------------------------------------------ several TVs ---

void MainWindow::setPcRenderer(bool on) {
    const QString name = T("main.pc_renderer.name").arg(QSysInfo::machineHostName());
    if (!on) {
        call([c = ctrl_] { c->leavePcRenderer(); });
        if (pcRenderer_) {
            pcRenderer_->disconnect(this);
            pcRenderer_->terminate();
            if (!pcRenderer_->waitForFinished(2000)) pcRenderer_->kill();
            pcRenderer_->deleteLater();
            pcRenderer_ = nullptr;
        }
        return;
    }
    // on the network interface that leads to the TV (the stream's address is chosen per device anyway)
    const QString tvIp = QUrl(tvBox_->currentData().toString()).host();
    QString ip = QString::fromStdString(visualtv::local_ip_for(tvIp.isEmpty() ? std::string("192.168.0.1") : tvIp.toStdString()));
    QString iface;
    for (const QNetworkInterface& ni : QNetworkInterface::allInterfaces())
        for (const QNetworkAddressEntry& e : ni.addressEntries())
            if (e.ip().toString() == ip) iface = ni.name();
    if (ip.isEmpty() || iface.isEmpty()) {
        onMessage(T("main.pc_renderer.no_network"), true);
        QSignalBlocker b(pcBtn_);
        pcBtn_->setChecked(false);
        return;
    }
    const int port = 49495;
    pcRenderer_ = new QProcess(this);
    pcRenderer_->setProcessChannelMode(QProcess::ForwardedChannels);
    const QString uuid = QUuid::createUuidV5(QUuid(), QStringLiteral("visualtv-pc-") + QSysInfo::machineHostName()).toString(QUuid::WithoutBraces);
    connect(pcRenderer_, &QProcess::finished, this, [this] {
        if (quitting_ || !pcBtn_) return;
        onMessage(T("main.pc_renderer.ended"), true);
        pcBtn_->setChecked(false);  // → leaves the group
    });
    pcRenderer_->start(QStringLiteral("gmediarender"), {QStringLiteral("-f"), name, QStringLiteral("-I"), iface,
                                                         QStringLiteral("-p"), QString::number(port), QStringLiteral("-u"), uuid});
    onMessage(T("main.pc_renderer.starting"), false);
    call([c = ctrl_, ip, port, name] { c->joinPcRenderer(ip, port, name); });
}

void MainWindow::showGroupMenu() {
    QMenu menu(this);
    auto* head = menu.addAction(T("main.group.menu_head"));
    head->setEnabled(false);
    const QString main = tvBox_->currentText();
    QStringList chosen = groupActive_ + groupMissing_;
    QStringList names;
    for (int i = 0; i < tvBox_->count(); ++i)
        if (tvBox_->itemText(i) != main) names << tvBox_->itemText(i);
    for (const auto& n : groupMissing_)
        if (!names.contains(n)) names << n;  // chosen earlier, currently switched off
    if (names.isEmpty()) {
        auto* none = menu.addAction(T("main.group.none_found"));
        none->setEnabled(false);
    }
    for (const auto& n : names) {
        auto* a = menu.addAction(groupMissing_.contains(n) ? T("main.group.unreachable").arg(n) : n);
        a->setCheckable(true);
        a->setChecked(chosen.contains(n));
        connect(a, &QAction::toggled, this, [this, n](bool on) {
            QStringList g = groupActive_ + groupMissing_;
            if (on && !g.contains(n)) g << n;
            if (!on) g.removeAll(n);
            call([c = ctrl_, g] { c->setGroup(g); });
        });
    }
    if (!chosen.isEmpty()) {
        menu.addSeparator();
        connect(menu.addAction(T("main.group.sync_now")), &QAction::triggered, this,
                [this] { call([c = ctrl_] { c->resync(); }); });
        connect(menu.addAction(T("main.group.only").arg(main)), &QAction::triggered, this,
                [this] { call([c = ctrl_] { c->setGroup({}); }); });
    }
    menu.exec(groupBtn_->mapToGlobal(QPoint(0, groupBtn_->height())));
}

// ------------------------------------------------------------------ UI ---

void MainWindow::buildUi() {
    auto* root = new Backdrop(this);
    setCentralWidget(root);
    auto* outer = new QVBoxLayout(root);
    outer->setContentsMargins(22, 16, 22, 12);
    outer->setSpacing(14);

    // header
    auto* header = new QHBoxLayout;
    header->addWidget(new GradientTitle(QStringLiteral("VisualTV"), root));
    header->addStretch();
    header->addWidget(label(T("main.header.tv"), "dim", root));
    tvBox_ = new QComboBox(root);
    tvBox_->setMinimumWidth(230);
    tvBox_->setPlaceholderText(T("main.header.searching"));
    header->addWidget(tvBox_);
    groupBtn_ = new GlowButton(Glyph::Add, 34, false, root);
    groupBtn_->setToolTip(T("main.header.group_tip"));
    header->addWidget(groupBtn_);
    if (!QStandardPaths::findExecutable(QStringLiteral("gmediarender")).isEmpty()) {
        pcBtn_ = new GlowButton(Glyph::Pc, 34, false, root);
        pcBtn_->setCheckable(true);
        pcBtn_->setToolTip(T("main.header.pc_renderer_tip"));
        header->addWidget(pcBtn_);
        connect(pcBtn_, &QAbstractButton::toggled, this, &MainWindow::setPcRenderer);
    }
    groupLbl_ = label(QString(), "dim", root);
    groupLbl_->setVisible(false);
    header->addWidget(groupLbl_);
    auto* scanBtn = new GlowButton(Glyph::Radar, 34, false, root);
    scanBtn->setToolTip(T("main.header.scan_tip"));
    header->addWidget(scanBtn);
    powerBtn_ = new GlowButton(Glyph::Power, 34, false, root);
    powerBtn_->setVisible(false);  // shown once the TV's remote control / Wake-on-LAN is known
    header->addWidget(powerBtn_);
    header->addSpacing(16);
    header->addWidget(label(T("main.header.theme"), "dim", root));
    themeBox_ = new QComboBox(root);
    for (const Theme& t : ThemeManager::instance().themes()) themeBox_->addItem(t.name, t.id);
    connect(&ThemeManager::instance(), &ThemeManager::listChanged, this, [this] {
        QSignalBlocker b(themeBox_);
        themeBox_->clear();
        for (const Theme& t : ThemeManager::instance().themes()) themeBox_->addItem(t.name, t.id);
        themeBox_->setCurrentIndex(qMax(0, themeBox_->findData(ThemeManager::instance().current().id)));
    });
    header->addWidget(themeBox_);
    outer->addLayout(header);

    connect(scanBtn, &QAbstractButton::clicked, this, [this] { call([c = ctrl_] { c->discover(); }); });
    connect(groupBtn_, &QAbstractButton::clicked, this, &MainWindow::showGroupMenu);
    connect(powerBtn_, &QAbstractButton::clicked, this, [this] {
        if (tvOnline_ && (state_ == QLatin1String("PLAYING") || state_ == QLatin1String("PAUSED_PLAYBACK")) &&
            QMessageBox::question(this, T("main.power.confirm_title"),
                                  T("main.power.confirm_text")) != QMessageBox::Yes)
            return;
        call([c = ctrl_] { c->powerToggle(); });
    });
    connect(tvBox_, &QComboBox::activated, this, [this](int i) {
        QString loc = tvBox_->itemData(i).toString();
        call([c = ctrl_, loc] { c->selectDevice(loc); });
    });
    connect(themeBox_, &QComboBox::activated, this, [this](int i) {
        QString id = themeBox_->itemData(i).toString();
        ThemeManager::instance().setCurrent(id);
        QSettings().setValue("ui/theme", id);
    });

    auto* body = new QHBoxLayout;
    body->setSpacing(16);
    outer->addLayout(body, 1);

    // left: stage
    auto* stage = panel(root);
    auto* sl = new QVBoxLayout(stage);
    sl->setContentsMargins(20, 14, 20, 16);
    sl->setSpacing(8);
    tv_ = new TvScreen(stage);
    sl->addWidget(tv_, 1);
    nowTitle_ = label(T("main.now.nothing"), "nowTitle", stage);
    nowTitle_->setAlignment(Qt::AlignCenter);
    nowTitle_->setTextInteractionFlags(Qt::NoTextInteraction);
    sl->addWidget(nowTitle_);
    nowInfo_ = label(T("main.now.hint"), "dim", stage);
    nowInfo_->setAlignment(Qt::AlignCenter);
    nowInfo_->setWordWrap(true);
    sl->addWidget(nowInfo_);

    // audio / subtitle selection (only shown for videos with a choice)
    trackRow_ = new QWidget(stage);
    auto* tr = new QHBoxLayout(trackRow_);
    tr->setContentsMargins(0, 2, 0, 2);
    tr->addStretch();
    tr->addWidget(label(T("main.track.audio"), "dim", trackRow_));
    audioBox_ = new QComboBox(trackRow_);
    audioBox_->setMinimumWidth(200);
    tr->addWidget(audioBox_);
    tr->addSpacing(14);
    tr->addWidget(label(T("main.track.subtitles"), "dim", trackRow_));
    subBox_ = new QComboBox(trackRow_);
    subBox_->setMinimumWidth(220);
    tr->addWidget(subBox_);
    tr->addStretch();
    trackRow_->hide();
    sl->addWidget(trackRow_);
    auto applyTracks = [this] {
        int a = audioBox_->currentData().toInt(), sub = subBox_->currentData().toInt();
        call([c = ctrl_, a, sub] { c->setTracks(a, sub); });
    };
    connect(audioBox_, &QComboBox::activated, this, applyTracks);
    connect(subBox_, &QComboBox::activated, this, applyTracks);

    timeline_ = new FilmTimeline(stage);
    sl->addWidget(timeline_);

    auto* controls = new QHBoxLayout;
    controls->setSpacing(10);
    repeatBtn_ = new GlowButton(Glyph::Repeat, 36, false, stage);
    repeatBtn_->setCheckable(true);
    repeatBtn_->setToolTip(T("main.btn.repeat_tip"));
    auto* prevBtn = new GlowButton(Glyph::Prev, 46, false, stage);
    auto* stopBtn = new GlowButton(Glyph::Stop, 46, false, stage);
    playBtn_ = new GlowButton(Glyph::Play, 70, true, stage);
    auto* nextBtn = new GlowButton(Glyph::Next, 46, false, stage);
    prevBtn->setToolTip(T("main.btn.prev_tip"));
    stopBtn->setToolTip(T("main.btn.stop_tip"));
    playBtn_->setToolTip(T("main.btn.play_tip"));
    nextBtn->setToolTip(T("main.btn.next_tip"));
    volume_ = new VolumeDial(stage);
    controls->addWidget(repeatBtn_);
    controls->addStretch();
    controls->addWidget(prevBtn);
    controls->addWidget(stopBtn);
    controls->addWidget(playBtn_);
    controls->addWidget(nextBtn);
    controls->addStretch();
    controls->addWidget(volume_);
    sl->addLayout(controls);
    // plugin controls (equalizer, playback speed, …): shown when such a plugin part is switched on
    pluginBar_ = new PluginBar(stage);
    sl->addWidget(pluginBar_);
    pluginRestart_ = new QTimer(this);
    pluginRestart_->setSingleShot(true);
    pluginRestart_->setInterval(900);  // a slider being dragged: restart once it rests
    connect(pluginRestart_, &QTimer::timeout, this, [this] { call([c = ctrl_] { c->replanAtPosition(); }); });
    connect(pluginBar_, &PluginBar::changed, this, [this](bool restart) {
        if (optionsDlg_) optionsDlg_->refreshPlugins();
        if (restart) pluginRestart_->start();
    });
    body->addWidget(stage, 3);

    connect(playBtn_, &QAbstractButton::clicked, this, [this] { call([c = ctrl_] { c->togglePause(); }); });
    connect(stopBtn, &QAbstractButton::clicked, this, [this] { stopAll(); });
    connect(nextBtn, &QAbstractButton::clicked, this, [this] { call([c = ctrl_] { c->next(); }); });
    connect(prevBtn, &QAbstractButton::clicked, this, [this] { call([c = ctrl_] { c->prev(); }); });
    connect(repeatBtn_, &QAbstractButton::toggled, this, [this](bool on) {
        QSettings().setValue("play/repeat", on);
        if (mpris_) mpris_->setLoop(on);
        call([c = ctrl_, on] { c->setRepeat(on); });
    });
    connect(timeline_, &FilmTimeline::seekRequested, this, [this](double s) { call([c = ctrl_, s] { c->seekTo(s); }); });
    connect(ctrl_, &Controller::chaptersChanged, timeline_, &FilmTimeline::setChapters);
    connect(volume_, &VolumeDial::volumeRequested, this, [this](int v) { call([c = ctrl_, v] { c->setVolume(v); }); });
    connect(volume_, &VolumeDial::muteToggled, this, [this] { call([c = ctrl_] { c->toggleMute(); }); });

    // right: playlist + settings
    auto* side = panel(root);
    side->setMinimumWidth(330);
    auto* rl = new QVBoxLayout(side);
    rl->setContentsMargins(16, 14, 16, 14);
    rl->setSpacing(10);
    rl->addWidget(label(T("main.section.playlist"), "sectionTitle", side));
    auto* plHead = new QHBoxLayout;  // own row: the title would be cut off next to all buttons
    plHead->setSpacing(2);
    auto* addBtn = new GlowButton(Glyph::Add, 30, false, side);
    auto* folderBtn = new GlowButton(Glyph::Folder, 30, false, side);
    auto* removeBtn = new GlowButton(Glyph::Remove, 30, false, side);
    auto* clearBtn = new GlowButton(Glyph::Clear, 30, false, side);
    auto* loadBtn = new GlowButton(Glyph::Playlist, 30, false, side);
    auto* saveBtn = new GlowButton(Glyph::Save, 30, false, side);
    auto* radioBtn = new GlowButton(Glyph::Radio, 30, false, side);
    auto* pcBtn = new GlowButton(Glyph::Pc, 30, false, side);
    auto* screenBtn = new GlowButton(Glyph::Screen, 30, false, side);
    screenBtn->setToolTip(T("main.btn.screen_tip"));
    radioBtn->setToolTip(T("main.radio"));
    pcBtn->setToolTip(T("main.btn.pc_sound_tip"));
    addBtn->setToolTip(T("main.btn.add_files_tip"));
    folderBtn->setToolTip(T("main.add_folder"));
    removeBtn->setToolTip(T("main.btn.remove_tip"));
    clearBtn->setToolTip(T("main.btn.clear_tip"));
    loadBtn->setToolTip(T("main.btn.load_tip"));
    saveBtn->setToolTip(T("main.save_playlist"));
    for (auto* b : {radioBtn, pcBtn, screenBtn, addBtn, folderBtn, removeBtn, clearBtn, loadBtn, saveBtn}) plHead->addWidget(b);
    plHead->addStretch();
    rl->addLayout(plHead);

    list_ = new PlaylistView(side);
    list_->setItemDelegate(new PlaylistDelegate(list_));
    rl->addWidget(list_, 1);

    connect(addBtn, &QAbstractButton::clicked, this, &MainWindow::addFilesDialog);
    connect(folderBtn, &QAbstractButton::clicked, this, &MainWindow::addFolderDialog);
    connect(loadBtn, &QAbstractButton::clicked, this, &MainWindow::loadPlaylist);
    connect(radioBtn, &QAbstractButton::clicked, this, &MainWindow::openRadioDialog);
    connect(pcBtn, &QAbstractButton::clicked, this, &MainWindow::playPcSound);
    connect(screenBtn, &QAbstractButton::clicked, this, [this] { mirrorScreen(); });
    connect(saveBtn, &QAbstractButton::clicked, this, &MainWindow::savePlaylist);
    connect(clearBtn, &QAbstractButton::clicked, this, [this] { call([c = ctrl_] { c->clearList(); }); });
    auto removeSelected = [this] {
        QList<int> rows;
        for (auto* it : list_->selectedItems()) rows << list_->row(it);
        std::sort(rows.begin(), rows.end(), std::greater<int>());
        for (int r : rows) call([c = ctrl_, r] { c->removeAt(r); });
    };
    connect(removeBtn, &QAbstractButton::clicked, this, removeSelected);
    auto* del = new QShortcut(QKeySequence::Delete, list_, nullptr, nullptr, Qt::WidgetShortcut);
    connect(del, &QShortcut::activated, this, removeSelected);
    connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        int row = list_->row(it);
        call([c = ctrl_, row] { c->playIndex(row); });
    });
    connect(list_, &PlaylistView::filesDropped, this, [this](const QStringList& f) { call([c = ctrl_, f] { c->addFiles(f); }); });
    connect(list_, &PlaylistView::reordered, this, [this](const QStringList& f) { call([c = ctrl_, f] { c->reorder(f); }); });

    // quick access – everything else lives in the options window
    auto* opts = new QFrame(side);
    auto* ol = new QVBoxLayout(opts);
    ol->setContentsMargins(0, 6, 0, 0);
    ol->setSpacing(8);
    ol->addWidget(label(T("main.section.quick"), "sectionTitle", opts));
    nightBox_ = new QCheckBox(T("main.quick.night"), opts);
    normalizeBox_ = new QCheckBox(T("main.quick.normalize"), opts);
    seriesBox_ = new QCheckBox(T("main.quick.series"), opts);
    for (auto* c : {nightBox_, normalizeBox_, seriesBox_}) {
        ol->addWidget(c);
        connect(c, &QCheckBox::toggled, this, [this] {
            AppSettings st = AppSettings::load();
            st.night = nightBox_->isChecked();
            st.normalize = normalizeBox_->isChecked();
            st.series = seriesBox_->isChecked();
            SettingsHub::instance().update(st);
        });
    }
    auto* btnRow = new QHBoxLayout;
    auto* optBtn = new QPushButton(T("main.btn.options"), opts);
    optBtn->setToolTip(T("main.btn.options_tip"));
    auto* vizBtn = new QPushButton(T("main.btn.viz"), opts);
    vizBtn->setToolTip(T("main.btn.viz_tip"));
    ftvBtn_ = new QPushButton(T("main.btn.firetv"), opts);
    ftvBtn_->setToolTip(T("main.btn.firetv_tip"));
    ftvBtn_->setVisible(false);  // shown when the selected TV has a stick (see updateFireTvForTv)
    btnRow->addWidget(optBtn, 1);
    btnRow->addWidget(vizBtn, 1);
    btnRow->addWidget(ftvBtn_, 1);
    connect(ftvBtn_, &QPushButton::clicked, this, [this] { openFireTv(); });
    ol->addLayout(btnRow);
    connect(optBtn, &QPushButton::clicked, this, [this] { openOptions(); });
    connect(vizBtn, &QPushButton::clicked, this, &MainWindow::openVizDialog);
    rl->addWidget(opts);
    body->addWidget(side, 2);

    statusLine_ = label(QString(), "dim", root);
    outer->addWidget(statusLine_);
}

void MainWindow::buildShortcuts() {
    auto add = [this](const QKeySequence& k, auto fn) {
        auto* s = new QShortcut(k, this);
        connect(s, &QShortcut::activated, this, fn);
    };
    add(Qt::Key_Space, [this] { call([c = ctrl_] { c->togglePause(); }); });
    add(Qt::Key_MediaTogglePlayPause, [this] { call([c = ctrl_] { c->togglePause(); }); });
    add(Qt::Key_MediaPlay, [this] { call([c = ctrl_] { c->togglePause(); }); });
    add(Qt::Key_S, [this] { stopAll(); });
    add(Qt::Key_MediaStop, [this] { stopAll(); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Right), [this] { call([c = ctrl_] { c->next(); }); });
    add(Qt::Key_MediaNext, [this] { call([c = ctrl_] { c->next(); }); });
    add(QKeySequence(Qt::CTRL | Qt::Key_Left), [this] { call([c = ctrl_] { c->prev(); }); });
    add(Qt::Key_MediaPrevious, [this] { call([c = ctrl_] { c->prev(); }); });
    add(Qt::Key_Right, [this] { call([c = ctrl_] { c->seekRelative(10); }); });
    add(Qt::Key_Left, [this] { call([c = ctrl_] { c->seekRelative(-10); }); });
    add(QKeySequence(Qt::SHIFT | Qt::Key_Right), [this] { call([c = ctrl_] { c->seekRelative(60); }); });
    add(QKeySequence(Qt::SHIFT | Qt::Key_Left), [this] { call([c = ctrl_] { c->seekRelative(-60); }); });
    add(Qt::Key_M, [this] { call([c = ctrl_] { c->toggleMute(); }); });
    add(QKeySequence::Quit, [this] { quitApp(); });
}

// ---------------------------------------------------------------- tray ---

void MainWindow::buildTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        // at login the panel may not be up yet – retry for a while
        if (trayRetries_++ < 30) {
            QTimer::singleShot(2000, this, &MainWindow::buildTray);
            return;
        }
        if (startHidden_ && !isVisible()) showMinimized();
        return;
    }
    tray_ = new QSystemTrayIcon(makeAppIcon(), this);
    tray_->setToolTip(QStringLiteral("VisualTV"));
    trayMenu_ = new QMenu(this);
    trayMenu_->addAction(T("main.tray.open"), this, &MainWindow::showAndRaise);
    trayMenu_->addSeparator();
    actPlay_ = trayMenu_->addAction(T("main.tray.play_pause"), this, [this] { call([c = ctrl_] { c->togglePause(); }); });
    trayMenu_->addAction(T("main.tray.stop"), this, [this] { stopAll(); });
    trayMenu_->addAction(T("main.tray.next"), this, [this] { call([c = ctrl_] { c->next(); }); });
    trayMenu_->addAction(T("main.tray.prev"), this, [this] { call([c = ctrl_] { c->prev(); }); });
    trayMenu_->addSeparator();
    actNight_ = trayMenu_->addAction(T("main.tray.night"));
    actNight_->setCheckable(true);
    trayMenu_->addAction(T("main.radio"), this, &MainWindow::openRadioDialog);
    trayMenu_->addAction(T("main.tray.pc_sound"), this, &MainWindow::playPcSound);
    trayMenu_->addAction(T("main.tray.phone_sound"), this, &MainWindow::playPhoneSound);
    trayMenu_->addAction(T("main.tray.firetv_remote"), this, [this] { openFireTv(); });
    trayMenu_->addAction(T("main.tray.firetv_setup"), this, [this] { openFireTvSetup(0); });
    trayMenu_->addAction(T("main.tray.pair_phone"), this, [this] {
        if (phoneAudio_) phoneAudio_->startPairing();
    });
    {
        QMenu* sm = trayMenu_->addMenu(T("main.mirror"));
        sm->addAction(T("main.tray.mirror_sound"), this, [this] { mirrorScreen(1); });
        sm->addAction(T("main.tray.mirror_nosound"), this, [this] { mirrorScreen(0); });
    }
    trayMenu_->addAction(T("main.tray.viz"), this, &MainWindow::openVizDialog);
    trayMenu_->addAction(T("main.tray.options"), this, [this] { openOptions(); });
    trayMenu_->addAction(T("main.tray.quit"), this, &MainWindow::quitApp);
    tray_->setContextMenu(trayMenu_);
    connect(actNight_, &QAction::toggled, this, [](bool on) {
        AppSettings st = AppSettings::load();
        st.night = on;
        SettingsHub::instance().update(st);
    });
    connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) toggleVisible();
        else if (r == QSystemTrayIcon::MiddleClick) call([c = ctrl_] { c->togglePause(); });
    });
    tray_->show();
}

void MainWindow::connectMpris() {
    connect(mpris_, &Mpris::raiseRequested, this, &MainWindow::showAndRaise);
    connect(mpris_, &Mpris::quitRequested, this, &MainWindow::quitApp);
    connect(mpris_, &Mpris::playPauseRequested, this, [this] { call([c = ctrl_] { c->togglePause(); }); });
    connect(mpris_, &Mpris::playRequested, this, [this] {
        if (state_ != QLatin1String("PLAYING")) call([c = ctrl_] { c->togglePause(); });
    });
    connect(mpris_, &Mpris::pauseRequested, this, [this] {
        if (state_ == QLatin1String("PLAYING")) call([c = ctrl_] { c->togglePause(); });
    });
    connect(mpris_, &Mpris::stopRequested, this, [this] { stopAll(); });
    connect(mpris_, &Mpris::nextRequested, this, [this] { call([c = ctrl_] { c->next(); }); });
    connect(mpris_, &Mpris::prevRequested, this, [this] { call([c = ctrl_] { c->prev(); }); });
    connect(mpris_, &Mpris::seekRelRequested, this, [this](double d) { call([c = ctrl_, d] { c->seekRelative(d); }); });
    connect(mpris_, &Mpris::seekAbsRequested, this, [this](double s) { call([c = ctrl_, s] { c->seekTo(s); }); });
    connect(mpris_, &Mpris::volumeRequested, this, [this](int v) { call([c = ctrl_, v] { c->setVolume(v); }); });
    connect(mpris_, &Mpris::loopRequested, repeatBtn_, &QAbstractButton::setChecked);
    connect(mpris_, &Mpris::openRequested, this, [this](const QStringList& f) { call([c = ctrl_, f] { c->setFiles(f, true); }); });
    mpris_->setLoop(repeatBtn_->isChecked());
}

void MainWindow::showAndRaise() {
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::toggleVisible() {
    if (isVisible() && !isMinimized()) hide();
    else showAndRaise();
}

void MainWindow::closeEvent(QCloseEvent* e) {
    QSettings().setValue("ui/geometry", saveGeometry());
    if (!quitting_ && tray_ && tray_->isVisible()) {
        hide();  // keep running in the tray
        e->ignore();
        return;
    }
    e->accept();
    quitApp();
}

void MainWindow::quitApp() {
    if (quitting_) return;
    quitting_ = true;
    if (pcRenderer_) {
        pcRenderer_->disconnect(this);
        pcRenderer_->terminate();
        pcRenderer_->waitForFinished(2000);
    }
    if (miracast_ && miracast_->state() != QProcess::NotRunning) {  // tear the Miracast session down properly
        miracast_->terminate();
        miracast_->waitForFinished(4000);
    }
    QSettings().setValue("ui/geometry", saveGeometry());
    QMetaObject::invokeMethod(ctrl_, [c = ctrl_] { c->shutdown(); }, Qt::BlockingQueuedConnection);
    visualtv::pc_sound_restore();  // Windows: PC sound back on, in case it is still muted
    qApp->quit();
}

// ------------------------------------------------------------ settings ---

void MainWindow::loadSettings() {
    QSettings s;
    ThemeManager::instance().setCurrent(s.value("ui/theme", "neon").toString());
    themeBox_->setCurrentIndex(qMax(0, themeBox_->findData(ThemeManager::instance().current().id)));
    repeatBtn_->setChecked(s.value("play/repeat", false).toBool());
    if (s.contains("ui/geometry")) restoreGeometry(s.value("ui/geometry").toByteArray());
    bool repeat = repeatBtn_->isChecked();
    call([c = ctrl_, repeat] { c->setRepeat(repeat); });
    QStringList session = s.value("session/files").toStringList();
    if (!session.isEmpty()) call([c = ctrl_, session] { c->setFiles(session, false); });
}

// All settings → controller and the quick toggles (also called after every change).
void MainWindow::applySettings(const AppSettings& st) {
    call([c = ctrl_, st] {
        c->setInterval(st.interval);
        c->setCrossfade(st.crossfade);
        c->setPolicy(st.policy);
        c->setEncoder(st.encoder);
        c->setNormalize(st.normalize);
        c->setSeriesMode(st.series);
        c->setResumeEnabled(st.resume);
        c->setPhotoCaptions(st.photoCaptions, st.placesOnline);
        c->setScreenAudio(st.screenAudio);
        visualtv::set_pc_sound_mute(st.pcMute);
        c->setSubtitleStyle(st.subSize, st.subPos, st.subAuto);
        c->setNightMode(st.night);
    });
    {
        QSignalBlocker b1(nightBox_), b2(normalizeBox_), b3(seriesBox_);
        nightBox_->setChecked(st.night);
        normalizeBox_->setChecked(st.normalize);
        seriesBox_->setChecked(st.series);
    }
    if (actNight_) {
        QSignalBlocker b(actNight_);
        actNight_->setChecked(st.night);
    }
    if (mirror_) pushVizConfig();  // the encoder choice goes into the visualization arguments
    if (phone_) phone_->setEnabled(st.phoneRemote);
    if (phoneAudio_) phoneAudio_->setEnabled(st.phoneAudio);
}

void MainWindow::askPairCode(const QString& name, const QString& ip) {
    showAndRaise();
    bool ok = false;
    const QString code = QInputDialog::getText(this, T("main.pair.title").arg(name),
                                               T("main.pair.prompt"),
                                               QLineEdit::Normal, QString(), &ok)
                             .trimmed();
    if (!ok || code.isEmpty()) return;
    call([c = ctrl_, name, ip, code] { c->pairFinish(name, ip, code); });
}

// plugin visualizations / themes switched on or off: take them over right away
bool MainWindow::applyPluginLists() {
    QStringList before;
    for (const auto& e : vizEffects()) before << e.id;
    visualtv::viz::reload_effects();
    ThemeManager::instance().reloadPlugins();
    QStringList after, added;
    for (const auto& e : vizEffects()) after << e.id;
    for (const QString& id : after)
        if (!before.contains(id)) added << id;
    const bool removed = std::any_of(before.begin(), before.end(), [&](const QString& id) { return !after.contains(id); });
    if (added.isEmpty() && !removed) return false;
    VizConfig c = VizConfig::load();  // a newly available effect joins the selection
    for (const QString& id : added)
        if (!c.pool.contains(id)) c.pool << id;
    c.save();
    if (vizDialog_) {  // its effect list was built for the old set: build it again
        const bool open = vizDialog_->isVisible();
        vizDialog_->hide();
        vizDialog_->deleteLater();
        vizDialog_ = nullptr;
        if (open) openVizDialog();
    }
    pushVizConfig();
    return true;
}

void MainWindow::openPluginPanel(int index) {
    if (pluginBar_) pluginBar_->openPanelAt(index);
}

void MainWindow::openOptions(int tab) {
    if (!optionsDlg_) {
        optionsDlg_ = new OptionsDialog(this);
        connect(optionsDlg_, &OptionsDialog::openVizSettings, this, &MainWindow::openVizDialog);
        connect(optionsDlg_, &OptionsDialog::vizConfigChanged, this, [this] { pushVizConfig(); });
        connect(optionsDlg_, &OptionsDialog::pluginsChanged, this, [this](bool restart) {
            pluginBar_->rebuild();
            // new/removed visualizations: a visualization on the TV restarts at its position (after the new
            // effect selection has reached the controller – calls run in order on its thread)
            if (applyPluginLists()) call([c = ctrl_] { c->restartVisualization(); });
            if (restart) pluginRestart_->start();
        });
        // one search for everything: TVs (DLNA) and Fire TV sticks (+ which TV each one is plugged into)
        connect(optionsDlg_, &OptionsDialog::rediscover, this, [this] {
            call([c = ctrl_] { c->discover(); });
            connect(ftv_, &FireTvClient::sticksChanged, ftv_, &FireTvClient::detectLinks, Qt::SingleShotConnection);
            ftv_->discoverAll();
        });
        connect(optionsDlg_, &OptionsDialog::selectDevice, this, [this](const QString& loc) {
            call([c = ctrl_, loc] { c->selectDevice(loc); });
        });
        connect(optionsDlg_, &OptionsDialog::addManualDevice, this, [this](const QString& a) {
            call([c = ctrl_, a] { c->addManualDevice(a); });
        });
        connect(optionsDlg_, &OptionsDialog::removeManualDevice, this, [this](const QString& name) {
            call([c = ctrl_, name] { c->removeManualDevice(name); });
        });
        connect(ctrl_, &Controller::message, optionsDlg_, &OptionsDialog::deviceMessage);
        connect(optionsDlg_, &OptionsDialog::forgetDevice, this, [this](const QString& name) {
            call([c = ctrl_, name] { c->forgetLimits(name); });
        });
        connect(optionsDlg_, &OptionsDialog::pairDevice, this, [this](const QString& name, const QString& ip) {
            call([c = ctrl_, name, ip] { c->pairStart(name, ip); });
        });
        connect(optionsDlg_, &OptionsDialog::checkFireTv, this, [this] {
            connect(ftv_, &FireTvClient::sticksChanged, ftv_, &FireTvClient::detectLinks, Qt::SingleShotConnection);
            ftv_->discoverAll();
        });
        connect(ftv_, &FireTvClient::linksChanged, optionsDlg_, &OptionsDialog::refreshDevicesView);
        connect(optionsDlg_, &OptionsDialog::fireTvAssigned, this, [this] { updateFireTvForTv(true); });
        connect(optionsDlg_, &OptionsDialog::fireTvSetup, this, [this] { openFireTvSetup(0); });
        connect(ftv_, &FireTvClient::sticksChanged, optionsDlg_, &OptionsDialog::refreshDevicesView);
        connect(optionsDlg_, &OptionsDialog::pairPhone, this, [this] {
            if (!AppSettings::load().phoneAudio) {
                AppSettings st = AppSettings::load();
                st.phoneAudio = true;
                SettingsHub::instance().update(st);
            }
            phoneAudio_->startPairing();
        });
        connect(optionsDlg_, &OptionsDialog::unpairDevice, this, [this](const QString& name, const QString& ip) {
            call([c = ctrl_, name, ip] { c->unpair(name, ip); });
        });
    }
    QStringList names, locs;
    for (int i = 0; i < tvBox_->count(); ++i) {
        if (tvBox_->itemData(i).toString().isEmpty()) continue;
        names << tvBox_->itemText(i);
        locs << tvBox_->itemData(i).toString();
    }
    optionsDlg_->setDevices(names, locs, tvBox_->currentData().toString());
    if (tab >= 0) optionsDlg_->showTab(tab);
    if (!isVisible()) showAndRaise();
    optionsDlg_->show();
    optionsDlg_->raise();
    optionsDlg_->activateWindow();
}

void MainWindow::applyTheme() {
    qApp->setStyleSheet(ThemeManager::instance().styleSheet());
    if (mirror_) pushVizConfig();
    QIcon icon = makeAppIcon(state_ == QLatin1String("PLAYING"));
    setWindowIcon(icon);
    if (tray_) tray_->setIcon(icon);
    update();
}

// ------------------------------------------------------- controller → UI ---

void MainWindow::onPlaylist(const QStringList& files, int current) {
    files_ = files;
    QSettings().setValue("session/files", files);
    QSignalBlocker b(list_);
    int scroll = list_->verticalScrollBar() ? list_->verticalScrollBar()->value() : 0;
    list_->clear();
    for (int i = 0; i < files.size(); ++i) {
        auto* it = new QListWidgetItem(QString::fromStdString(visualtv::display_name(files[i].toStdString())));
        it->setData(PlaylistDelegate::PathRole, files[i]);
        it->setData(PlaylistDelegate::KindRole, int(visualtv::guess_kind(files[i].toStdString())));
        it->setData(PlaylistDelegate::CurrentRole, i == current);
        if (auto [rp, rd] = resume::get(files[i]); rp > 0 && rd > 0)  // Weiterschauen: how far it was watched
            it->setData(PlaylistDelegate::ResumeRole, rp / rd);
        it->setToolTip(files[i]);
        list_->addItem(it);
    }
    list_->verticalScrollBar()->setValue(scroll);
    if (current >= 0) list_->scrollToItem(list_->item(current));
}

void MainWindow::onResumeOffer(int index, const QString& path, double position, double duration) {
    if (resumeBox_) resumeBox_->close();
    const QString name = QString::fromStdString(visualtv::display_name(path.toStdString()));
    const QString at = QString::fromStdString(visualtv::fmt_time(position));
    auto* box = new QMessageBox(this);
    resumeBox_ = box;
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setIcon(QMessageBox::Question);
    box->setWindowTitle(T("main.resume.title"));
    box->setText(QStringLiteral("<b>%1</b>").arg(name.toHtmlEscaped()));
    box->setInformativeText(duration > 0 ? T("main.resume.at_of")
                                               .arg(at, QString::fromStdString(visualtv::fmt_time(duration)))
                                               .arg(int(position / duration * 100))
                                         : T("main.resume.at").arg(at));
    auto* cont = box->addButton(QString(), QMessageBox::AcceptRole);
    auto* fresh = box->addButton(T("main.resume.restart"), QMessageBox::RejectRole);
    box->setDefaultButton(cont);
    box->setEscapeButton(fresh);
    // nobody at the PC (sofa, remote): continue automatically after the countdown
    auto* countdown = new QTimer(box);
    auto left = std::make_shared<int>(15);
    auto label = [cont, at, left] { cont->setText(T("main.resume.continue").arg(at).arg(*left)); };
    label();
    connect(countdown, &QTimer::timeout, box, [cont, left, label] {
        if (--*left <= 0) cont->click();
        else label();
    });
    countdown->start(1000);
    connect(box, &QMessageBox::buttonClicked, this, [this, box, cont, index, position](QAbstractButton* b) {
        // a few seconds back, to get back into the scene
        const double from = b == cont ? std::max(0.0, position - 5) : 0.0;
        call([c = ctrl_, index, from] { c->playFrom(index, from); });
        box->close();
    });
    box->open();
    if (tray_ && !isVisible())
        tray_->showMessage(T("main.resume.tray_title"), T("main.resume.tray_text").arg(name, at),
                           QSystemTrayIcon::Information, 5000);
}

void MainWindow::onNowPlaying(const QString& path, const QString& info, int kind, int mode, double duration) {
    if (miracast_ && miracast_->state() != QProcess::NotRunning) miracast_->terminate();  // something else plays now
    QString title = QString::fromStdString(visualtv::display_name(path.toStdString()));
    const bool live = mode >= int(visualtv::Mode::Remux);
    const bool viz = mode == int(visualtv::Mode::Visualize);
    nowTitle_->setText(title);
    nowInfo_->setText(info);
    tv_->setBadge(viz ? T("main.badge.viz") : live ? T("main.badge.live") : T("main.badge.direct"), live);
    tv_->setEqualizer(!viz);
    if (!viz) {
        mirror_->stop();
        vizPlaying_ = false;
    }
    tv_->setKindGlyph(kind == 0 ? Glyph::Photo : kind == 2 ? Glyph::Music : Glyph::Film);
    timeline_->setLive(live);
    if (tray_) tray_->setToolTip(T("main.tray.tip_playing").arg(title));
    // internet radio: follow the stream's titles
    if (visualtv::is_live_source(path.toStdString()) && path.startsWith(QLatin1String("http"), Qt::CaseInsensitive)) {
        if (!icy_ || icyPath_ != path) {
            station_ = title;
            icyPath_ = path;
            icy_ = std::make_unique<visualtv::IcyWatcher>();
            icy_->start(path.toStdString(), [this](const std::string& t) {
                const QString q = QString::fromStdString(t);
                QMetaObject::invokeMethod(this, [this, q] { onStreamTitle(q); });
            });
        }
    } else {
        icy_.reset();
        icyPath_.clear();
    }
    bool samePath = path == currentPath_;
    currentPath_ = path;
    currentKind_ = kind;
    if (!samePath) {  // seeking in a live stream re-announces the same file
        tv_->setThumbnail(QImage());
        if (phone_) phone_->setPreview(QImage());
        timeline_->clearFrames();
        mpris_->setTrack(title, path, kind == 0 ? -1 : duration, QString());
        if (!viz && !visualtv::is_live_source(path.toStdString())) startPreviews(path, kind, duration);
    }
}

void MainWindow::onStreamTitle(const QString& streamTitle) {
    if (!icy_) return;
    const auto [artist, song] = visualtv::split_artist_title(streamTitle.toStdString());
    const QString shown = artist.empty() ? QString::fromStdString(song)
                                         : QString::fromStdString(artist) + QStringLiteral(" – ") + QString::fromStdString(song);
    nowTitle_->setText(shown);
    nowInfo_->setText(station_);
    if (tray_) tray_->setToolTip(T("main.tray.tip_playing").arg(shown));
    mpris_->setTrack(shown, icyPath_, -1, QString());
    if (artist.empty()) return;
    // album, year, genre: from the cache, or online if allowed (Visualization options)
    const bool online = VizConfig::load().songInfoOnline;
    const QString path = icyPath_;
    std::thread([this, artist = artist, song = song, online, shown, path, station = station_] {
        const auto info = visualtv::song_info(artist, song, online);
        if (!info) return;
        QStringList parts{station};
        if (!info->album.empty()) parts << QString::fromStdString(info->album) + (info->year ? QStringLiteral(" (%1)").arg(info->year) : QString());
        else if (info->year) parts << QString::number(info->year);
        if (!info->genre.empty()) parts << QString::fromStdString(info->genre);
        const QString line = parts.join(QStringLiteral(" · "));
        QMetaObject::invokeMethod(this, [this, line, shown, path] {
            if (icyPath_ == path && nowTitle_->text() == shown) nowInfo_->setText(line);  // still this song
        });
    }).detach();
}

void MainWindow::startPreviews(const QString& path, int kind, double duration) {
    int gen = ++previewGen_;
    QString artDir = QString::fromStdString(visualtv::cache_dir()) + QStringLiteral("/thumbs");
    QDir().mkpath(artDir);
    QString art = artDir + "/" + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Md5).toHex()) + ".jpg";
    std::thread([this, gen, path, kind, duration, art] {
        double t = (kind == 1 && duration > 0) ? qMin(duration * 0.15, 120.0) : 0;
        QImage thumb = grabFrame(path, t, 640);
        if (thumb.isNull() && t > 0) thumb = grabFrame(path, 0, 640);
        if (!thumb.isNull()) thumb.save(art, "JPG", 85);
        QMetaObject::invokeMethod(this, [this, gen, thumb, art, path, kind, duration] {
            if (gen != previewGen_) return;
            tv_->setThumbnail(thumb);
            if (phone_) phone_->setPreview(thumb);
            if (!thumb.isNull()) mpris_->setTrack(QString::fromStdString(visualtv::display_name(path.toStdString())), path, kind == 0 ? -1 : duration, art);
        }, Qt::QueuedConnection);
        if (kind != 1 || duration <= 0) return;
        for (int i = 0; i < FilmTimeline::kFrames && gen == previewGen_; ++i) {
            double at = (i + 0.5) * duration / FilmTimeline::kFrames;
            QImage f = grabFrame(path, at, 192);
            QMetaObject::invokeMethod(this, [this, gen, i, f] {
                if (gen == previewGen_) timeline_->setFrame(i, f);
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void MainWindow::onStatus(const QString& state, double pos, double dur, int volume, bool muted) {
    state_ = state;
    bool playing = state == QLatin1String("PLAYING");
    playBtn_->setGlyph(playing ? Glyph::Pause : Glyph::Play);
    TvScreen::State ts = state == "OFFLINE" ? TvScreen::State::Offline
                       : state == "LOADING" ? TvScreen::State::Loading
                       : playing ? TvScreen::State::Playing
                       : state == "PAUSED_PLAYBACK" ? TvScreen::State::Paused
                                                    : TvScreen::State::Idle;
    tv_->setState(ts);
    if (icy_ && (state == QLatin1String("STOPPED") || state == QLatin1String("OFFLINE") || state == QLatin1String("NO_MEDIA_PRESENT"))) {
        icy_.reset();  // the radio is off: no more listening to its titles
        icyPath_.clear();
    }
    if (!timeline_->dragging()) timeline_->setTimes(currentKind_ == 0 ? -1 : pos, currentKind_ == 0 ? -1 : dur);
    if (vizPlaying_) {
        bool active = playing || state == QLatin1String("PAUSED_PLAYBACK") || state == QLatin1String("LOADING");
        if (!active) {
            mirror_->stop();
            vizPlaying_ = false;
        } else {
            mirror_->setPaused(!playing);  // re-sync happens via Controller::vizClock
        }
    }
    if (volume >= 0) volume_->setVolume(volume);
    volume_->setMuted(muted);

    static bool wasPlaying = false;
    if (playing != wasPlaying) {
        wasPlaying = playing;
        QIcon icon = makeAppIcon(playing);
        if (tray_) tray_->setIcon(icon);
    }
    mpris_->setStatus(playing ? QStringLiteral("Playing")
                      : state == "PAUSED_PLAYBACK" || state == "LOADING" ? QStringLiteral("Paused")
                                                                          : QStringLiteral("Stopped"));
    if (pos >= 0) mpris_->setPosition(pos);
    if (volume >= 0) mpris_->setVolume(volume);
}

void MainWindow::onMessage(const QString& text, bool error) {
    statusLine_->setText((error ? QStringLiteral("⚠  ") : QStringLiteral("●  ")) + text);
    statusLine_->setStyleSheet(error ? QStringLiteral("color:#ff5c7a;") : QString());
    if (error && tray_ && !isVisible()) tray_->showMessage(QStringLiteral("VisualTV"), text, QSystemTrayIcon::Warning, 5000);
}

// -------------------------------------------------------- visualizations ---

QStringList MainWindow::audioFiles() const {
    QStringList out;
    for (const QString& f : files_)
        if (visualtv::guess_kind(f.toStdString()) == visualtv::Kind::Audio) out << f;
    return out;
}

void MainWindow::openVizDialog() {
    if (!vizDialog_) {
        vizDialog_ = new VizDialog(audioFiles(), this);
        connect(vizDialog_, &VizDialog::configChanged, this, [this] { pushVizConfig(); });
    } else {
        vizDialog_->setAudioFiles(audioFiles());
    }
    if (!isVisible()) showAndRaise();
    vizDialog_->show();
    vizDialog_->raise();
    vizDialog_->activateWindow();
}

void MainWindow::pushVizConfig() {
    QStringList args = VizConfig::load().toArgs(theme().accent, theme().accent2);
    const AppSettings st = AppSettings::load();
    if (!args.isEmpty()) args << "--encoder" << st.encoder;
    call([c = ctrl_, args] { c->setVizArgs(args); });
    // slideshow music videos use the visualization settings (resolution, titles, drops …) even when
    // visualizations for music are switched off
    VizConfig sc = VizConfig::load();
    sc.enabled = true;
    QStringList slideArgs = sc.toArgs(theme().accent, theme().accent2);
    slideArgs << "--encoder" << st.encoder;
    call([c = ctrl_, st, slideArgs] { c->setSlideshow(st.slideVideo, st.slideMusic, st.slideMusicDir, slideArgs); });
}

// ---------------------------------------------------------- playlist I/O ---

void MainWindow::addFilesDialog() {
    QStringList f = QFileDialog::getOpenFileNames(this, T("main.dialog.add_media"), QSettings().value("ui/lastDir").toString(),
                                                  T("main.dialog.media_filter").arg(kMediaFilter.join(' ')));
    if (f.isEmpty()) return;
    QSettings().setValue("ui/lastDir", QFileInfo(f.first()).absolutePath());
    call([c = ctrl_, f] { c->addFiles(f); });
}

void MainWindow::addFolderDialog() {
    QString d = QFileDialog::getExistingDirectory(this, T("main.add_folder"), QSettings().value("ui/lastDir").toString());
    if (d.isEmpty()) return;
    QSettings().setValue("ui/lastDir", d);
    call([c = ctrl_, d] { c->addFiles({d}); });
}

void MainWindow::savePlaylist() {
    if (files_.isEmpty()) {
        onMessage(T("main.msg.list_empty"), true);
        return;
    }
    QString path = QFileDialog::getSaveFileName(this, T("main.save_playlist"),
                                                QSettings().value("ui/lastDir").toString() + "/playlist.m3u8",
                                                T("main.dialog.playlist_filter"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        onMessage(T("main.msg.cannot_save").arg(path), true);
        return;
    }
    QTextStream ts(&f);
    ts << "#EXTM3U\n";
    for (const QString& file : files_) {
        const std::string e = file.toStdString();
        const bool live = visualtv::is_live_source(e);
        ts << "#EXTINF:-1," << (live ? QString::fromStdString(visualtv::display_name(e)) : QFileInfo(file).completeBaseName()) << "\n"
           << (live ? QString::fromStdString(visualtv::live_url(e)) : file) << "\n";
    }
    onMessage(T("main.msg.saved").arg(QFileInfo(path).fileName()), false);
}

void MainWindow::openRadioDialog() {
    if (!radioDlg_) {
        radioDlg_ = new RadioDialog(this);
        connect(radioDlg_, &RadioDialog::playEntry, this, [this](const QString& e) {
            call([c = ctrl_, e] { c->setFiles({e}, true); });
        });
        connect(radioDlg_, &RadioDialog::addEntry, this, [this](const QString& e) {
            call([c = ctrl_, e] { c->addFiles({e}); });
        });
    }
    showAndRaise();
    radioDlg_->show();
    radioDlg_->raise();
    radioDlg_->activateWindow();
}

void MainWindow::updateFireTvForTv(bool selectStick) {
    if (!ftv_ || !ftvBtn_) return;
    const QString tv = tvBox_->currentText().isEmpty() ? QSettings().value("device/name").toString() : tvBox_->currentText();
    QString linked, unknown;
    for (const QString& e : FireTvClient::knownSticks()) {
        const QString ip = e.section('|', 0, 0);
        const QString at = FireTvClient::linkedTv(ip);  // manual choice or picture match; "-" = TV without network
        if (!tv.isEmpty() && at == tv) linked = ip;
        else if (at.isEmpty() && unknown.isEmpty()) unknown = ip;  // not assigned (yet): could be at this TV
    }
    const QString use = !linked.isEmpty() ? linked : unknown;
    ftvForTv_ = use;
    ftvBtn_->setVisible(!use.isEmpty());
    ftvBtn_->setToolTip(linked.isEmpty() ? T("main.btn.firetv_unassigned_tip")
                                         : T("main.btn.firetv_at_tip").arg(tv));
    if (selectStick && !use.isEmpty() && use != ftv_->ip()) ftv_->select(use);  // TV 1 → stick 1, TV 2 → stick 2
    // the phone remote shows the Fire TV tab only for a stick at this TV (or an unassigned one)
    QVariantList apps;
    if (!use.isEmpty())
        for (const auto& [pkg, name] : ftv_->apps()) apps.append(QVariantMap{{"pkg", pkg}, {"name", name}});
    if (phone_) phone_->setFireTv(use.isEmpty() ? QString() : ftv_->name(), apps);
}

void MainWindow::openFireTvSetup(int page) {
    if (!ftvWizard_) {
        ftvWizard_ = new FireTvWizard(ftv_, this);
        connect(ftvWizard_, &FireTvWizard::finishedSetup, this, [this] {
            connect(ftv_, &FireTvClient::sticksChanged, ftv_, &FireTvClient::detectLinks, Qt::SingleShotConnection);
            ftv_->discoverAll();
        });
    }
    if (!isVisible()) showAndRaise();
    ftvWizard_->setPage(page);
    ftvWizard_->show();
    ftvWizard_->raise();
    ftvWizard_->activateWindow();
}

void MainWindow::openFireTv() {
    if (!ftvDlg_) {
        ftvDlg_ = new FireTvDialog(ftv_, this);
        connect(ftvDlg_, &FireTvDialog::setupRequested, this, [this](bool automatic) {
            if (automatic && (ftvWizardOffered_ || (ftvWizard_ && ftvWizard_->isVisible()))) return;  // offer once per session
            ftvWizardOffered_ = true;
            openFireTvSetup(0);
        });
    }
    if (!isVisible()) showAndRaise();
    ftvDlg_->show();
    ftvDlg_->raise();
    ftvDlg_->activateWindow();
}

void MainWindow::playPhoneSound() {
    if (!AppSettings::load().phoneAudio) {  // the feature has to be on: switch it on now
        AppSettings st = AppSettings::load();
        st.phoneAudio = true;
        SettingsHub::instance().update(st);
    }
    call([c = ctrl_] { c->setFiles({QStringLiteral("phone:")}, true); });
}

void MainWindow::playPcSound() {
    // everything the PC plays, captured from the default output (PulseAudio/PipeWire monitor)
    call([c = ctrl_] { c->setFiles({QStringLiteral("pulse:default")}, true); });
    onMessage(T("main.msg.pc_sound"), false);
}

void MainWindow::stopAll() {
    if (currentPath_ == QLatin1String("phone:") && phoneAudio_ && phoneAudio_->active()) phoneSuppressed_ = true;
    if (miracast_ && miracast_->state() != QProcess::NotRunning) {
        miracast_->terminate();  // the helper ends the Miracast session properly (teardown, Wi-Fi Direct off)
        onMessage(T("main.msg.miracast_stopping"), false);
    }
    call([c = ctrl_] { c->stopPlayback(); });
}

// The desktop asks once which screen may be shared; afterwards the permission is remembered.
void MainWindow::withScreenPermission(const std::function<void()>& then) {
    const QString token = QString::fromStdString(visualtv::config_dir()) + QStringLiteral("/screencast.token");
    if (QFile::exists(token)) {
        then();
        return;
    }
    onMessage(T("main.msg.choose_screen"), false);
    auto* proc = new QProcess(this);
    connect(proc, &QProcess::finished, this, [this, proc, then](int code) {
        proc->deleteLater();
        if (code == 0) then();
        else onMessage(T("main.msg.no_screen_permission"), true);
    });
    proc->start(QCoreApplication::applicationDirPath() + QStringLiteral("/visualtv-capture"), {QStringLiteral("--setup")});
}

void MainWindow::mirrorScreen(int audio) {
    const AppSettings st = AppSettings::load();
    const bool withSound = audio < 0 ? st.screenAudio : audio == 1;
    if (miracast_ && miracast_->state() != QProcess::NotRunning) {
        onMessage(T("main.msg.already_mirroring"), false);
        return;
    }
    withScreenPermission([this, st, withSound] {
        if (st.mirrorMode == 2) mirrorViaDlna(withSound);
        else startMiracast(withSound, st.mirrorMode == 0);
    });
}

void MainWindow::mirrorViaDlna(bool withSound) {
    call([c = ctrl_, withSound] {
        c->setScreenAudio(withSound);
        c->setFiles({QStringLiteral("screen:")}, true);
    });
    onMessage(withSound ? T("main.msg.dlna_mirror_sound")
                        : T("main.msg.dlna_mirror_nosound"), false);
}

void MainWindow::startMiracast(bool withSound, bool fallbackToDlna) {
    // the TV's Wi-Fi Direct name: LG (and most others) use their DLNA name
    QString tvName = tvBox_->currentText();
    if (tvName.isEmpty()) tvName = QSettings().value("device/name").toString();
    if (tvName.isEmpty()) {
        if (fallbackToDlna) mirrorViaDlna(withSound);
        else onMessage(T("main.msg.no_tv"), true);
        return;
    }
    call([c = ctrl_] { c->stopPlayback(); });  // the TV switches over to Miracast
    miracast_ = new QProcess(this);
    miracastOut_.clear();
    connect(miracast_, &QProcess::readyReadStandardOutput, this, [this, tvName] {
        miracastOut_ += miracast_->readAllStandardOutput();
        int nl;
        while ((nl = miracastOut_.indexOf('\n')) >= 0) {
            const QString line = QString::fromUtf8(miracastOut_.left(nl)).trimmed();
            miracastOut_.remove(0, nl + 1);
            if (!line.startsWith(QLatin1String("STATUS: "))) continue;
            const QString st = line.mid(8);
            if (st.startsWith(QLatin1String("FEHLER "))) onMessage(T("main.miracast.status").arg(st.mid(7)), true);
            else if (st.startsWith(QLatin1String("ENDE"))) continue;
            else if (st.startsWith(QLatin1String("SPIEGELT"))) {
                nowTitle_->setText(T("main.miracast.title"));
                nowInfo_->setText(T("main.miracast.info").arg(st.mid(9)));
                tv_->setBadge(QStringLiteral("MIRACAST"), true);
                if (tray_) tray_->setToolTip(T("main.miracast.tray_tip"));
                onMessage(T("main.miracast.mirroring"), false);
            } else {
                onMessage(T("main.miracast.status").arg(st), false);
                if (st.contains(T("capture.miracast.connecting"))  /* visualtv-miracast uses the same language */ && tray_ && !isVisible())
                    tray_->showMessage(T("main.mirror"), T("main.miracast.confirm_on_tv"),
                                       QSystemTrayIcon::Information, 8000);
            }
        }
    });
    connect(miracast_, &QProcess::finished, this, [this, withSound, fallbackToDlna](int code) {
        miracast_->deleteLater();
        miracast_ = nullptr;
        tv_->setBadge(QString(), false);
        // 10 = no Wi-Fi Direct card, 12 = TV not found via Wi-Fi Direct: not available → DLNA instead
        // (13/14 – refused or not confirmed on the TV – was the user's choice: no fallback)
        if (fallbackToDlna && (code == 10 || code == 12)) {
            onMessage(T("main.miracast.unavailable"), false);
            mirrorViaDlna(withSound);
        } else if (code == 0 || code == 15) {
            nowTitle_->setText(T("main.now.nothing"));
            nowInfo_->clear();
            onMessage(T("main.miracast.ended"), false);
        }
    });
    const AppSettings st = AppSettings::load();
    miracast_->start(QCoreApplication::applicationDirPath() + QStringLiteral("/visualtv-miracast"),
                     {QStringLiteral("--name"), tvName, QStringLiteral("--audio"), withSound ? QStringLiteral("1") : QStringLiteral("0"),
                      QStringLiteral("--encoder"), st.encoder, QStringLiteral("--find-seconds"),
                      fallbackToDlna ? QStringLiteral("12") : QStringLiteral("30")});
    onMessage(T("main.miracast.connecting").arg(tvName), false);
}

void MainWindow::loadPlaylist() {
    QString path = QFileDialog::getOpenFileName(this, T("main.dialog.load_playlist"), QSettings().value("ui/lastDir").toString(),
                                                T("main.dialog.playlist_filter"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    QDir base = QFileInfo(path).absoluteDir();
    QStringList files;
    QTextStream ts(&f);
    QString extName;  // "#EXTINF:-1,Name" before the entry (station names in radio playlists)
    while (!ts.atEnd()) {
        QString line = ts.readLine().trimmed();
        if (line.startsWith(QLatin1String("#EXTINF"))) extName = line.section(',', 1).trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        if (visualtv::is_live_source(line.toStdString())) {
            files << QString::fromStdString(visualtv::make_live_entry(line.toStdString(), extName.toStdString()));
        } else {
            if (line.startsWith(QLatin1String("file://"))) line = QUrl(line).toLocalFile();
            files << (QFileInfo(line).isAbsolute() ? line : base.absoluteFilePath(line));
        }
        extName.clear();
    }
    call([c = ctrl_, files] { c->setFiles(files, false); });
}

// ------------------------------------------------------ single instance ---

void MainWindow::handleRemote(const QJsonObject& msg) {
    QString action = msg.value("action").toString();
    QStringList files;
    for (const auto& v : msg.value("files").toArray()) files << v.toString();
    if (action == QLatin1String("play") && !files.isEmpty()) call([c = ctrl_, files] { c->setFiles(files, true); });
    else if (action == QLatin1String("add") && !files.isEmpty()) call([c = ctrl_, files] { c->addFiles(files); });
    else if (action == QLatin1String("next")) call([c = ctrl_] { c->next(); });
    else if (action == QLatin1String("prev")) call([c = ctrl_] { c->prev(); });
    else if (action == QLatin1String("toggle")) call([c = ctrl_] { c->togglePause(); });
    else if (action == QLatin1String("stop")) stopAll();
    else if (action == QLatin1String("mirror")) mirrorScreen();
    else showAndRaise();
}
