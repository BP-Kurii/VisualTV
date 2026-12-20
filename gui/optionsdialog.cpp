// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "optionsdialog.hpp"

#include "pluginui.hpp"
#include "appinfo.hpp"
#include "i18n_qt.hpp"
#include <QProcess>
#include "ffmpegsetup.hpp"
#include "util.hpp"
#include "plugins.hpp"

#include "media.hpp"
#include "firetvclient.hpp"
#include "pcsound.hpp"
#include "phoneaudio.hpp"
#include "phoneremote.hpp"
#include "qrcode.hpp"
#include "net.hpp"
#include "theme.hpp"
#include "util.hpp"
#include "vizconfig.hpp"
#include "widgets.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPixmap>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTextStream>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

// ------------------------------------------------------------ autostart ---

static QString autostartFile() {
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/autostart/visualtv-gui.desktop");
}

bool autostartEnabled() { return QFile::exists(autostartFile()); }

bool setAutostart(bool on) {
    const QString path = autostartFile();
    if (!on) return QFile::remove(path) || !QFile::exists(path);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    QTextStream ts(&f);
    ts << "[Desktop Entry]\nType=Application\nName=VisualTV\nComment=" << T("options.autostart.comment") << "\n"
       << "Exec=" << QCoreApplication::applicationFilePath() << " --minimized\n"
       << "Icon=visualtv\nTerminal=false\nX-GNOME-Autostart-enabled=true\n";
    return true;
}

// -------------------------------------------------------------- helpers ---

namespace {
QWidget* page(QWidget* parent, QFormLayout*& form, const QString& intro = {}) {
    auto* w = new QWidget(parent);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(18, 16, 18, 16);
    v->setSpacing(12);
    if (!intro.isEmpty()) {
        auto* l = new QLabel(intro, w);
        l->setObjectName(QStringLiteral("dim"));
        l->setWordWrap(true);
        v->addWidget(l);
    }
    form = new QFormLayout;
    form->setHorizontalSpacing(18);
    form->setVerticalSpacing(10);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    v->addLayout(form);
    v->addStretch();
    return w;
}
QLabel* hint(const QString& text, QWidget* parent, bool wrap = true) {
    auto* l = new QLabel(text, parent);
    l->setObjectName(QStringLiteral("dim"));
    l->setWordWrap(wrap);  // explicit line breaks: no wrapping (QFormLayout sizes wrapping labels badly)
    return l;
}
QString humanSize(qint64 b) {
    if (b < 1024) return QStringLiteral("%1 B").arg(b);
    if (b < 1024 * 1024) return QStringLiteral("%1 KB").arg(b / 1024.0, 0, 'f', 0);
    if (b < 1024LL * 1024 * 1024) return QStringLiteral("%1 MB").arg(b / 1048576.0, 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(b / 1073741824.0, 0, 'f', 2);
}
// what lives in ~/.cache/visualtv, grouped for the cache tab
struct CacheGroup {
    const char* title;     // translation ids, looked up when shown
    const char* desc;
    QStringList patterns;  // relative to the cache folder; trailing "/" = whole folder
};
const QList<CacheGroup>& cacheGroups() {
    static const QList<CacheGroup> g = {
        {"options.cache.thumbs", "options.cache.thumbs_desc", {"thumbs/"}},
        {"options.cache.images", "options.cache.images_desc", {"*.jpg"}},
        {"options.cache.lyrics", "options.cache.lyrics_desc", {"lyrics/"}},
        {"options.cache.subs", "options.cache.subs_desc", {"subs/"}},
        {"options.cache.places", "options.cache.places_desc", {"places.tsv"}},
        {"options.cache.loudness", "options.cache.loudness_desc", {"loudness.tsv"}},
        {"options.cache.logs", "options.cache.logs_desc", {"ffmpeg.log", "http.log"}},
        {"options.cache.temp", "options.cache.temp_desc", {"sublinks/", "text-*", "viz-*", "slides-*"}},
    };
    return g;
}
QStringList groupFiles(const CacheGroup& g) {
    const QDir root(QString::fromStdString(visualtv::cache_dir()));
    QStringList out;
    for (const QString& p : g.patterns) {
        if (p.endsWith('/')) {
            QDirIterator it(root.filePath(p), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (it.hasNext()) out << it.next();
        } else {
            for (const QFileInfo& fi : root.entryInfoList({p}, QDir::Files)) out << fi.absoluteFilePath();
        }
    }
    return out;
}
int settingsCount(const QString& group) {
    QSettings s;
    s.beginGroup(group);
    return int(s.childKeys().size());
}
}  // namespace

// --------------------------------------------------------------- dialog ---

OptionsDialog::OptionsDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(T("options.window_title"));
    resize(900, 620);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* bg = new Backdrop(this);
    outer->addWidget(bg);
    auto* root = new QVBoxLayout(bg);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(12);
    auto* title = new QLabel(T("options.title"), bg);
    title->setObjectName(QStringLiteral("sectionTitle"));
    root->addWidget(title);

    tabs_ = new QTabWidget(bg);
    tabs_->setUsesScrollButtons(false);
    tabs_->addTab(buildPlayback(), T("options.tab.playback"));
    tabs_->addTab(buildVideo(), T("options.tab.video"));
    tabs_->addTab(buildViz(), T("options.tab.viz"));
    tabs_->addTab(buildNetwork(), T("options.tab.network"));
    tabs_->addTab(buildDevices(), T("options.tab.devices"));
    tabs_->addTab(buildCache(), T("options.tab.cache"));
    tabs_->addTab(buildGeneral(), T("options.tab.general"));
    plugins_ = new PluginsPage(tabs_);
    connect(plugins_, &PluginsPage::changed, this, &OptionsDialog::pluginsChanged);
    tabs_->addTab(plugins_, T("options.tab.plugins"));
    tabs_->addTab(buildAbout(), T("options.tab.about"));  // always the last tab – new tabs go before it
    root->addWidget(tabs_, 1);

    auto* bottom = new QHBoxLayout;
    bottom->addWidget(hint(T("options.changes_apply"), bg), 1);
    auto* close = new QPushButton(T("options.close"), bg);
    close->setDefault(true);
    close->setMinimumWidth(120);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    bottom->addWidget(close);
    root->addLayout(bottom);

    refresh(AppSettings::load());
    connect(&SettingsHub::instance(), &SettingsHub::changed, this, &OptionsDialog::refresh);
    connect(tabs_, &QTabWidget::currentChanged, this, [this](int i) {
        if (i == Cache) refreshCache();
        if (i == Visualizations) {
            VizConfig c = VizConfig::load();
            QSignalBlocker b(vizEnabled_);
            vizEnabled_->setChecked(c.enabled);
            vizSummary_->setText(T("options.viz.summary")
                                     .arg(c.pool.size()).arg(c.resolution.height()).arg(c.fps)
                                     .arg(c.stereo ? QStringLiteral(" · 3D") : QString()));
        }
    });
}

void OptionsDialog::refreshPlugins() {
    if (plugins_) plugins_->refresh();
}

void OptionsDialog::showTab(int tab) {
    tabs_->setCurrentIndex(tab);
    if (tab == Cache) refreshCache();
}

// ----------------------------------------------------------- playback ---

QWidget* OptionsDialog::buildPlayback() {
    QFormLayout* f;
    QWidget* w = page(this, f);
    interval_ = new QSpinBox(w);
    interval_->setRange(0, 600);
    interval_->setSuffix(QStringLiteral(" s"));
    interval_->setSpecialValueText(T("options.playback.manual"));
    f->addRow(T("options.playback.interval"), interval_);
    slideVideo_ = new QCheckBox(T("options.playback.slide_video"), w);
    slideVideo_->setToolTip(T("options.playback.slide_video_tip"));
    f->addRow(QString(), slideVideo_);
    slideMusic_ = new QComboBox(w);
    slideMusic_->addItems({T("options.playback.music_playlist"), T("options.playback.music_folder"), T("options.playback.music_none")});
    slideDir_ = new QPushButton(w);
    auto* mrow = new QHBoxLayout;
    mrow->addWidget(slideMusic_, 1);
    mrow->addWidget(slideDir_, 1);
    f->addRow(T("options.playback.background_music"), mrow);
    captions_ = new QCheckBox(T("options.playback.captions"), w);
    captions_->setToolTip(T("options.playback.captions_tip"));
    f->addRow(QString(), captions_);
    placesOnline_ = new QCheckBox(T("options.playback.places_online"), w);
    placesOnline_->setToolTip(T("options.playback.places_online_tip"));
    f->addRow(QString(), placesOnline_);
    connect(captions_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    connect(placesOnline_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    connect(slideVideo_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    connect(slideMusic_, &QComboBox::currentIndexChanged, this, &OptionsDialog::commit);
    connect(slideDir_, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, T("options.playback.music_folder_title"), slideDirPath_);
        if (d.isEmpty()) return;
        slideDirPath_ = d;
        if (slideMusic_->currentIndex() != 1) slideMusic_->setCurrentIndex(1);  // commits
        else commit();
    });
    crossfade_ = new QSpinBox(w);
    crossfade_->setRange(0, 12);
    crossfade_->setSuffix(QStringLiteral(" s"));
    crossfade_->setSpecialValueText(T("options.playback.off"));
    crossfade_->setToolTip(T("options.playback.crossfade_tip"));
    f->addRow(T("options.playback.crossfade"), crossfade_);
    normalize_ = new QCheckBox(T("options.playback.normalize"), w);
    f->addRow(QString(), normalize_);
    series_ = new QCheckBox(T("options.playback.series"), w);
    f->addRow(QString(), series_);
    resume_ = new QCheckBox(T("options.playback.resume"), w);
    f->addRow(QString(), resume_);
    for (auto* s : {interval_, crossfade_}) connect(s, &QSpinBox::valueChanged, this, &OptionsDialog::commit);
    for (auto* c : {normalize_, series_, resume_}) connect(c, &QCheckBox::toggled, this, &OptionsDialog::commit);
    return w;
}

// -------------------------------------------------------------- video ---

QWidget* OptionsDialog::buildVideo() {
    QFormLayout* f;
    QWidget* w = page(this, f);
    policy_ = new QComboBox(w);
    policy_->addItems({T("options.video.policy_auto"), T("options.video.policy_always"),
                       T("options.video.policy_never")});
    f->addRow(T("options.video.realtime_encoding"), policy_);
    encoder_ = new QComboBox(w);
    encoder_->addItem(T("options.video.encoder_auto"), "auto");
    encoder_->addItem(T("options.video.encoder_nvenc"), "nvenc");
    encoder_->addItem(T("options.video.encoder_igpu"), "igpu");
    encoder_->addItem(QStringLiteral("CPU (x264)"), "cpu");
    encoder_->setToolTip(T("options.video.encoder_tip"));
    f->addRow(T("options.video.encoder"), encoder_);
    night_ = new QCheckBox(T("options.video.night"), w);
    f->addRow(QString(), night_);
    auto* subTitle = new QLabel(T("options.video.subtitles_title"), w);
    subTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(subTitle);
    subSize_ = new QComboBox(w);
    subSize_->addItems({T("options.video.sub_small"), T("options.video.sub_medium"), T("options.video.sub_large"), T("options.video.sub_xlarge")});
    f->addRow(T("options.video.subtitle_size"), subSize_);
    subPos_ = new QComboBox(w);
    subPos_->addItems({T("options.video.pos_bottom"), T("options.video.pos_higher"), T("options.video.pos_highest")});
    f->addRow(T("options.video.subtitle_position"), subPos_);
    f->addRow(QString(), hint(T("options.video.subtitle_hint"), w, false));
    subAuto_ = new QCheckBox(T("options.video.sub_auto"), w);
    f->addRow(QString(), subAuto_);
    if (visualtv::pc_sound_mute_supported()) {  // Windows: the PC keeps playing unless muted (Linux: separate output)
        auto* pcTitle = new QLabel(T("options.video.pc_sound_title"), w);
        pcTitle->setObjectName(QStringLiteral("sectionTitle"));
        f->addRow(pcTitle);
        pcMute_ = new QCheckBox(T("options.video.pc_mute"), w);
        pcMute_->setToolTip(T("options.video.pc_mute_tip"));
        f->addRow(QString(), pcMute_);
        connect(pcMute_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    }
    auto* scrTitle = new QLabel(T("options.video.mirror_title"), w);
    scrTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(scrTitle);
    screenAudio_ = new QComboBox(w);
    screenAudio_->addItems({T("options.video.audio_with"), T("options.video.audio_without")});
    f->addRow(T("options.video.audio"), screenAudio_);
    mirrorMode_ = new QComboBox(w);
    mirrorMode_->addItems({T("options.video.mirror_auto"), T("options.video.mirror_miracast"), T("options.video.mirror_dlna")});
    f->addRow(T("options.video.mirror_mode"), mirrorMode_);
    f->addRow(QString(), hint(T("options.video.mirror_hint"), w, false));
    for (auto* c : {policy_, encoder_, subSize_, subPos_, screenAudio_, mirrorMode_}) connect(c, &QComboBox::currentIndexChanged, this, &OptionsDialog::commit);
    for (auto* c : {night_, subAuto_}) connect(c, &QCheckBox::toggled, this, &OptionsDialog::commit);
    return w;
}

// ----------------------------------------------------- visualizations ---

QWidget* OptionsDialog::buildViz() {
    QFormLayout* f;
    QWidget* w = page(this, f, T("options.viz.intro"));
    vizEnabled_ = new QCheckBox(T("options.viz.enabled"), w);
    f->addRow(QString(), vizEnabled_);
    vizSummary_ = new QLabel(w);
    f->addRow(T("options.viz.current"), vizSummary_);
    auto* open = new QPushButton(T("options.viz.open_settings"), w);
    f->addRow(QString(), open);
    connect(open, &QPushButton::clicked, this, &OptionsDialog::openVizSettings);
    connect(vizEnabled_, &QCheckBox::toggled, this, [this](bool on) {
        VizConfig c = VizConfig::load();
        c.enabled = on;
        c.save();
        emit vizConfigChanged();
    });
    // live sources: look-ahead vs. delay
    auto* lookTitle = new QLabel(T("options.viz.lookahead_title"), w);
    lookTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(lookTitle);
    f->addRow(QString(), hint(T("options.viz.lookahead_hint"), w, false));
    auto addLook = [&](const QString& label, int VizConfig::*field, const QString& tip) {
        auto* sb = new QSpinBox(w);
        sb->setRange(0, 30);
        sb->setSuffix(QStringLiteral(" s"));
        sb->setSpecialValueText(T("options.viz.lookahead_min"));
        sb->setToolTip(tip);
        sb->setValue(VizConfig::load().*field);
        f->addRow(label, sb);
        connect(sb, &QSpinBox::valueChanged, this, [this, field](int v) {
            VizConfig c = VizConfig::load();
            c.*field = v;
            c.save();
            emit vizConfigChanged();
        });
    };
    addLook(T("options.viz.look_radio"), &VizConfig::lookRadio,
            T("options.viz.look_radio_tip"));
    addLook(T("options.viz.look_pc"), &VizConfig::lookPc,
            T("options.viz.look_pc_tip"));
    addLook(T("options.viz.look_phone"), &VizConfig::lookPhone,
            T("options.viz.look_phone_tip"));
    // soft start: lower quality during the first seconds of a stream
    auto* rampTitle = new QLabel(T("options.viz.ramp_title"), w);
    rampTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(rampTitle);
    f->addRow(QString(), hint(T("options.viz.ramp_hint"), w, false));
    auto* ramp = new QSpinBox(w);
    ramp->setRange(0, 60);
    ramp->setSuffix(QStringLiteral(" s"));
    ramp->setSpecialValueText(T("options.viz.ramp_off"));
    ramp->setToolTip(T("options.viz.ramp_tip"));
    ramp->setValue(VizConfig::load().rampSeconds);
    f->addRow(T("options.viz.ramp"), ramp);
    connect(ramp, &QSpinBox::valueChanged, this, [this](int v) {
        VizConfig c = VizConfig::load();
        c.rampSeconds = v;
        c.save();
        emit vizConfigChanged();
    });
    return w;
}

// ------------------------------------------------------------ network ---

QWidget* OptionsDialog::buildNetwork() {
    QFormLayout* f;
    QWidget* w = page(this, f, T("options.network.intro"));
    port_ = new QSpinBox(w);
    port_->setRange(1024, 65535);
    f->addRow(T("options.network.http_port"), port_);
    netInfo_ = hint(QString(), w, false);
    netInfo_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    f->addRow(QString(), netInfo_);
    auto update = [this] {
        netInfo_->setText(T("options.network.port_hint")
                              .arg(port_->value()));
    };
    connect(port_, &QSpinBox::valueChanged, this, [this, update] {
        update();
        updatePhoneInfo();
        commit();
    });
    update();
    auto* phoneTitle = new QLabel(T("options.network.phone_remote_title"), w);
    phoneTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(phoneTitle);
    phone_ = new QCheckBox(T("options.network.phone_remote"), w);
    f->addRow(QString(), phone_);
    phoneInfo_ = new QLabel(w);
    phoneInfo_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    phoneInfo_->setTextFormat(Qt::RichText);
    f->addRow(T("options.network.address"), phoneInfo_);
    phoneQr_ = new QLabel(w);
    phoneQr_->setToolTip(T("options.network.qr_tip"));
    f->addRow(T("options.network.qr_code"), phoneQr_);
    auto* newPin = new QPushButton(T("options.network.new_pin"), w);
    newPin->setToolTip(T("options.network.new_pin_tip"));
    f->addRow(QString(), newPin);
    connect(newPin, &QPushButton::clicked, this, [this] {
        PhoneRemote::newPin();
        updatePhoneInfo();
    });
    connect(phone_, &QCheckBox::toggled, this, [this] {
        updatePhoneInfo();
        commit();
    });
    auto* btTitle = new QLabel(T("options.network.phone_audio_title"), w);
    btTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(btTitle);
    phoneAudio_ = new QCheckBox(T("options.network.phone_audio"), w);
    phoneAudio_->setToolTip(T("options.network.phone_audio_tip"));
    f->addRow(QString(), phoneAudio_);
    phoneAutoTv_ = new QCheckBox(T("options.network.phone_auto_tv"), w);
    f->addRow(QString(), phoneAutoTv_);
    auto* pairBtn = new QPushButton(T("options.network.pair_phone"), w);
    f->addRow(QString(), pairBtn);
    phonePaired_ = hint(QString(), w, false);
    f->addRow(T("options.network.paired"), phonePaired_);
    connect(pairBtn, &QPushButton::clicked, this, &OptionsDialog::pairPhone);
    connect(phoneAudio_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    connect(phoneAutoTv_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    f->addRow(T("options.network.online_services"),
              hint(T("options.network.online_services_hint"), w, false));
    return w;
}

void OptionsDialog::updatePhoneInfo() {
    if (!phone_->isChecked()) {
        phoneInfo_->setText(QStringLiteral("<span style='opacity:.6'>%1</span>").arg(T("options.network.phone_off")));
        phoneQr_->clear();
        phoneQr_->setVisible(false);
        return;
    }
    // QR code: address + PIN – scanning opens the remote already logged in
    const QStringList u = PhoneRemote::urls(port_->value());
    const QImage qr = u.isEmpty() ? QImage() : makeQrCode(u.first() + QStringLiteral("?pin=") + PhoneRemote::pin(), 5);
    phoneQr_->setVisible(!qr.isNull());
    if (!qr.isNull()) phoneQr_->setPixmap(QPixmap::fromImage(qr));
    QStringList links;
    for (const QString& u : PhoneRemote::urls(port_->value())) links << QStringLiteral("<b style='font-size:13pt'>%1</b>").arg(u);
    phoneInfo_->setText(links.join(QStringLiteral("<br>")) +
                        T("options.network.phone_info")
                            .arg(PhoneRemote::pin()));
}

// ------------------------------------------------------------ devices ---

QWidget* OptionsDialog::buildDevices() {
    auto* w = new QWidget(this);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(18, 16, 18, 16);
    v->setSpacing(10);
    v->addWidget(hint(T("options.devices.intro"), w));
    devices_ = new QTreeWidget(w);
    devices_->setHeaderLabels({T("options.devices.col_device"), T("options.network.address"), T("options.devices.col_control"), T("options.devices.col_learned")});
    devices_->setRootIsDecorated(false);
    devices_->setAlternatingRowColors(true);
    devices_->setColumnWidth(0, 250);
    devices_->setColumnWidth(1, 120);
    devices_->setColumnWidth(2, 220);
    v->addWidget(devices_, 1);
    devFormats_ = hint(QString(), w);
    devFormats_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(devFormats_);
    connect(devices_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* it) {
        const QString name = it ? it->data(0, Qt::UserRole + 1).toString() : QString();
        const QString f = name.isEmpty() ? QString() : QSettings().value(QStringLiteral("devices/%1/formats").arg(name)).toString();
        devFormats_->setText(name.isEmpty() ? QString()
                             : T("options.devices.formats")
                                   .arg(name, f.isEmpty() ? T("options.devices.formats_unknown") : f));
    });
    auto* row = new QHBoxLayout;
    auto* scan = new QPushButton(T("options.devices.scan"), w);
    scan->setToolTip(T("options.devices.scan_tip"));
    auto* ftvCheck = new QPushButton(T("options.devices.ftv_check"), w);
    ftvCheck->setToolTip(T("options.devices.ftv_check_tip"));
    auto* use = new QPushButton(T("options.devices.use"), w);
    auto* ftvSetup = new QPushButton(T("options.devices.ftv_setup"), w);
    ftvSetup->setToolTip(T("options.devices.ftv_setup_tip"));
    connect(ftvSetup, &QPushButton::clicked, this, &OptionsDialog::fireTvSetup);
    auto* assign = new QPushButton(T("options.devices.assign"), w);
    assign->setToolTip(T("options.devices.assign_tip"));
    assign->setVisible(false);
    auto* pair = new QPushButton(T("options.devices.pair"), w);
    pair->setToolTip(T("options.devices.pair_tip"));
    auto* unpair = new QPushButton(T("options.devices.unpair"), w);
    auto* addIp = new QPushButton(T("options.devices.add_ip"), w);
    addIp->setToolTip(T("options.devices.add_ip_tip"));
    auto* removeIp = new QPushButton(T("options.devices.remove_ip"), w);
    removeIp->setVisible(false);
    auto* forget = new QPushButton(T("options.devices.forget"), w);
    forget->setToolTip(T("options.devices.forget_tip"));
    row->addWidget(scan);
    row->addWidget(addIp);
    row->addWidget(removeIp);
    row->addWidget(ftvCheck);
    row->addWidget(ftvSetup);
    row->addWidget(assign);
    row->addWidget(pair);
    row->addWidget(unpair);
    row->addStretch();
    row->addWidget(forget);
    row->addWidget(use);
    v->addLayout(row);
    connect(scan, &QPushButton::clicked, this, &OptionsDialog::rediscover);
    connect(addIp, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString a = QInputDialog::getText(this, T("options.devices.add_ip_title"),
                                                T("options.devices.add_ip_prompt"),
                                                QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || a.isEmpty()) return;
        addPending_ = true;
        devFormats_->setText(T("options.devices.asking").arg(a));
        emit addManualDevice(a);
    });
    connect(devices_, &QTreeWidget::currentItemChanged, this, [removeIp](QTreeWidgetItem* it) {
        const QString name = it ? it->data(0, Qt::UserRole + 1).toString() : QString();
        removeIp->setVisible(!name.isEmpty() && !QSettings().value(QStringLiteral("devices/%1/address").arg(name)).toString().isEmpty());
    });
    connect(removeIp, &QPushButton::clicked, this, [this, removeIp] {
        auto* it = devices_->currentItem();
        const QString name = it ? it->data(0, Qt::UserRole + 1).toString() : QString();
        if (name.isEmpty()) return;
        emit removeManualDevice(name);
        QSettings().remove(QStringLiteral("devices/%1/address").arg(name));
        removeIp->setVisible(false);
        refreshDevices();
    });
    connect(devices_, &QTreeWidget::currentItemChanged, this, [assign](QTreeWidgetItem* it) {
        assign->setVisible(it && !it->data(0, Qt::UserRole + 2).toString().isEmpty());
    });
    auto assignMenu = [this, assign] {
        auto* it = devices_->currentItem();
        const QString ip = it ? it->data(0, Qt::UserRole + 2).toString() : QString();
        if (ip.isEmpty()) return;
        QMenu m(this);
        const QString cur = FireTvClient::manualTv(ip);
        auto add = [&](const QString& label, const QString& value) {
            QAction* a = m.addAction(label);
            a->setCheckable(true);
            a->setChecked(cur == value);
            connect(a, &QAction::triggered, this, [this, ip, value] {
                FireTvClient::setManualTv(ip, value);
                refreshDevices();
                emit fireTvAssigned();
            });
        };
        add(T("options.devices.assign_auto"), QString());
        m.addSeparator();
        QSettings s;
        s.beginGroup(QStringLiteral("devices"));
        for (const QString& n : s.childGroups()) add(T("options.devices.assign_to").arg(n), n);
        s.endGroup();
        m.addSeparator();
        add(T("options.devices.assign_no_network"), QStringLiteral("-"));
        m.exec(assign->mapToGlobal(QPoint(0, assign->height())));
    };
    connect(assign, &QPushButton::clicked, this, assignMenu);
    connect(devices_, &QTreeWidget::itemDoubleClicked, this, [assignMenu](QTreeWidgetItem* it) {
        if (!it->data(0, Qt::UserRole + 2).toString().isEmpty()) assignMenu();
    });
    connect(ftvCheck, &QPushButton::clicked, this, [this] {
        devFormats_->setText(T("options.devices.ftv_checking"));
        emit checkFireTv();
    });
    auto selected = [this](QString& name, QString& ip) {
        auto* it = devices_->currentItem();
        if (!it) return false;
        name = it->data(0, Qt::UserRole + 1).toString();
        ip = it->data(1, Qt::UserRole).toString();
        return !name.isEmpty() && !ip.isEmpty();
    };
    connect(pair, &QPushButton::clicked, this, [this, selected] {
        QString name, ip;
        if (!selected(name, ip)) return;
        if (QSettings().value(QStringLiteral("devices/%1/kind").arg(name)).toString() != QLatin1String("LG NetCast")) {
            QMessageBox::information(this, T("options.devices.pair_title"),
                                     T("options.devices.pair_unsupported"));
            return;
        }
        emit pairDevice(name, ip);
    });
    connect(unpair, &QPushButton::clicked, this, [this, selected] {
        QString name, ip;
        if (selected(name, ip)) emit unpairDevice(name, ip);
    });
    connect(use, &QPushButton::clicked, this, [this] {
        if (auto* it = devices_->currentItem(); it && !it->data(0, Qt::UserRole).toString().isEmpty())
            emit selectDevice(it->data(0, Qt::UserRole).toString());
    });
    connect(devices_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it) {
        if (!it->data(0, Qt::UserRole).toString().isEmpty()) emit selectDevice(it->data(0, Qt::UserRole).toString());
    });
    connect(forget, &QPushButton::clicked, this, [this] {
        auto* it = devices_->currentItem();
        if (!it) return;
        const QString name = it->data(0, Qt::UserRole + 1).toString();
        if (name.isEmpty()) return;  // e.g. a Fire TV row
        QSettings().remove(QStringLiteral("tvlimits/") + name);
        emit forgetDevice(name);
        refreshDevices();
    });
    return w;
}

void OptionsDialog::deviceMessage(const QString& text, bool error) {
    if (!addPending_) return;
    devFormats_->setText(text);
    // "… (ip) added – …" from the controller: the fixed part of that message after its last placeholder
    static const QString addedTail = T("controller.msg.ip_added").section(QStringLiteral("%2"), 1).trimmed();
    if (error || (!addedTail.isEmpty() && text.contains(addedTail))) addPending_ = false;
}

void OptionsDialog::setDevices(const QStringList& names, const QStringList& locations, const QString& current) {
    devNames_ = names;
    devLocs_ = locations;
    devCurrent_ = current;
    refreshDevices();
}

void OptionsDialog::refreshDevices() {
    const QString keep = devices_->currentItem() ? devices_->currentItem()->data(0, Qt::UserRole + 1).toString() : QString();
    devices_->clear();
    // found now + known from earlier (switched off)
    QStringList names = devNames_, locs = devLocs_;
    QSettings s;
    s.beginGroup(QStringLiteral("devices"));
    for (const QString& n : s.childGroups())
        if (!names.contains(n)) { names << n; locs << QString(); }
    s.endGroup();
    if (names.isEmpty() && FireTvClient::knownSticks().isEmpty()) {
        auto* it = new QTreeWidgetItem({T("options.devices.none_found"), QString(), QString(), QString()});
        it->setFlags(Qt::NoItemFlags);
        devices_->addTopLevelItem(it);
    }
    for (int i = 0; i < names.size(); ++i) {
        const QString loc = locs.value(i), name = names[i];
        QStringList learned;
        if (int h = s.value(QStringLiteral("tvlimits/%1/maxVizHeight").arg(name), 0).toInt())
            learned << T("options.devices.learned_max_viz").arg(h);
        const QString kind = s.value(QStringLiteral("devices/%1/kind").arg(name)).toString();
        const bool hasMac = !s.value(QStringLiteral("devices/%1/mac").arg(name)).toString().isEmpty();
        QString control = kind.isEmpty() ? QStringLiteral("–") : kind;
        if (kind == QLatin1String("LG NetCast"))
            control += s.value(QStringLiteral("devices/%1/code").arg(name)).toString().isEmpty() ? QStringLiteral(" · ") + T("options.devices.not_paired")
                                                                                              : QStringLiteral(" · ") + T("options.devices.paired");
        else if (kind == QLatin1String("LG webOS") || kind == QLatin1String("Samsung"))
            control += QStringLiteral(" · ") + T("options.devices.unsupported");
        if (hasMac) control += QStringLiteral(" · WoL");
        if (!s.value(QStringLiteral("devices/%1/address").arg(name)).toString().isEmpty()) control += QStringLiteral(" · ") + T("options.devices.by_ip");
        const QString ip = loc.isEmpty() ? s.value(QStringLiteral("devices/%1/ip").arg(name)).toString() : QUrl(loc).host();
        auto* it = new QTreeWidgetItem({(loc.isEmpty() ? QStringLiteral("○ ") : loc == devCurrent_ ? QStringLiteral("● ") : QStringLiteral("   ")) + name,
                                        (loc.isEmpty() ? T("options.devices.ip_off").arg(ip) : ip), control,
                                        learned.isEmpty() ? QStringLiteral("–") : learned.join(", ")});
        it->setData(0, Qt::UserRole, loc);
        it->setData(0, Qt::UserRole + 1, name);
        it->setData(1, Qt::UserRole, ip);
        if (!loc.isEmpty() && loc == devCurrent_) {
            QFont f = it->font(0);
            f.setBold(true);
            it->setFont(0, f);
        }
        devices_->addTopLevelItem(it);
        if (name == keep || (keep.isEmpty() && !loc.isEmpty() && loc == devCurrent_)) devices_->setCurrentItem(it);
    }
    // Fire TV sticks (ADB): shown under the TV they are plugged into; unassigned / TV without network at the end
    for (const QString& e : FireTvClient::knownSticks()) {
        const QString ip = e.section('|', 0, 0), name = e.section('|', 1);
        const QString tv = FireTvClient::linkedTv(ip);
        QTreeWidgetItem* parent = nullptr;
        for (int i = 0; !tv.isEmpty() && i < devices_->topLevelItemCount(); ++i)
            if (devices_->topLevelItem(i)->data(0, Qt::UserRole + 1).toString() == tv) parent = devices_->topLevelItem(i);
        const bool byCec = FireTvClient::manualTv(ip).isEmpty() && s.value(QStringLiteral("firetv/%1/by").arg(ip)).toString() == QLatin1String("cec");
        QStringList extra;
        if (s.value(QStringLiteral("firetv/%1/maxH").arg(ip)).toInt() >= 2160) extra << QStringLiteral("4K");
        if (const QString c = FireTvClient::cecText(ip); !c.isEmpty()) extra << c;
        const QString how = !FireTvClient::manualTv(ip).isEmpty() ? T("options.devices.by_hand") : byCec ? T("options.devices.by_cec") : T("options.devices.by_picture");
        auto* it = new QTreeWidgetItem({QStringLiteral("└ 📺 ") + name, ip, QStringLiteral("Fire TV · ADB"),
                                        parent ? T("options.devices.plugged_here").arg(how) + (extra.isEmpty() ? QString() : " · " + extra.join(" · "))
                                               : FireTvClient::linkText(ip)});
        it->setToolTip(3, FireTvClient::linkText(ip));
        it->setData(0, Qt::UserRole + 2, ip);  // marks a stick row
        if (parent) {
            parent->addChild(it);
            parent->setExpanded(true);
        } else {
            it->setText(0, QStringLiteral("📺 ") + name);
            devices_->addTopLevelItem(it);
        }
    }
}

// -------------------------------------------------------------- cache ---

QWidget* OptionsDialog::buildCache() {
    auto* w = new QWidget(this);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(18, 16, 18, 16);
    v->setSpacing(10);
    auto* where = hint(T("options.cache.where").arg(QString::fromStdString(visualtv::cache_dir())), w);
    where->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(where);
    auto* scroll = new QScrollArea(w);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; } QScrollArea > QWidget > QWidget { background: transparent; }"));
    cacheBox_ = new QWidget(scroll);
    cacheGrid_ = new QGridLayout(cacheBox_);
    cacheGrid_->setHorizontalSpacing(14);
    cacheGrid_->setVerticalSpacing(8);
    scroll->setWidget(cacheBox_);
    v->addWidget(scroll, 1);
    auto* row = new QHBoxLayout;
    auto* reload = new QPushButton(T("options.cache.reload"), w);
    auto* all = new QPushButton(T("options.cache.clear_all"), w);
    row->addWidget(reload);
    row->addStretch();
    row->addWidget(all);
    v->addLayout(row);
    connect(reload, &QPushButton::clicked, this, &OptionsDialog::refreshCache);
    connect(all, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, T("options.cache.clear_title"),
                                  T("options.cache.clear_question")) !=
            QMessageBox::Yes)
            return;
        for (const auto& g : cacheGroups())
            for (const QString& f : groupFiles(g)) QFile::remove(f);
        refreshCache();
    });
    return w;
}

void OptionsDialog::refreshCache() {
    while (QLayoutItem* it = cacheGrid_->takeAt(0)) {
        delete it->widget();
        delete it;
    }
    int r = 0;
    auto addRow = [&](const QString& title, const QString& desc, const QString& amount, std::function<void()> clear) {
        auto* t = new QLabel(QStringLiteral("<b>%1</b><br><span style='font-size:9pt'>%2</span>").arg(title, desc), cacheBox_);
        t->setWordWrap(true);
        auto* a = new QLabel(amount, cacheBox_);
        a->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        auto* b = new QPushButton(T("options.cache.clear"), cacheBox_);
        connect(b, &QPushButton::clicked, this, [this, clear] {
            clear();
            refreshCache();
        });
        cacheGrid_->addWidget(t, r, 0);
        cacheGrid_->addWidget(a, r, 1);
        cacheGrid_->addWidget(b, r, 2);
        ++r;
    };
    for (const auto& g : cacheGroups()) {
        const QStringList files = groupFiles(g);
        qint64 sum = 0;
        for (const QString& f : files) {
            QFileInfo fi(f);
            if (!fi.isSymLink()) sum += fi.size();  // links to films: only the link goes
        }
        addRow(T(g.title), T(g.desc),
               QStringLiteral("%1 · %2").arg(humanSize(sum), files.size() == 1 ? T("options.cache.one_file") : T("options.cache.files").arg(files.size())),
               [g] {
            for (const QString& f : groupFiles(g)) QFile::remove(f);
        });
    }
    // remembered data in the settings
    addRow(T("options.cache.resume"), T("options.cache.resume_desc"),
           [] { int n = settingsCount(QStringLiteral("resume")); return n == 1 ? T("options.cache.one_film") : T("options.cache.films").arg(n); }(), [] { QSettings().remove(QStringLiteral("resume")); });
    addRow(T("options.cache.season"), T("options.cache.season_desc"),
           [] { int n = settingsCount(QStringLiteral("season")); return n == 1 ? T("options.cache.one_season") : T("options.cache.seasons").arg(n); }(), [] { QSettings().remove(QStringLiteral("season")); });
    cacheGrid_->setColumnStretch(0, 1);
    cacheGrid_->setRowStretch(r, 1);
}

// -------------------------------------------------------------- about ---

QWidget* OptionsDialog::buildAbout() {
    auto* w = new QWidget(this);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(22, 18, 22, 16);
    v->setSpacing(10);
    auto* title = new QLabel(appinfo::name(), w);
    title->setStyleSheet(QStringLiteral("font-size: 26px; font-weight: 800;"));  // the app style sheet would override setFont
    v->addWidget(title);
    auto* sub = new QLabel(T("options.about.subtitle"), w);
    sub->setObjectName(QStringLiteral("dim"));
    sub->setWordWrap(true);
    v->addWidget(sub);

    QFormLayout* f = new QFormLayout;
    f->setHorizontalSpacing(18);
    f->setVerticalSpacing(8);
    f->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto link = [w](QString html) {
        // links in the theme's accent colour (the default blue is unreadable on the dark themes)
        html.replace(QStringLiteral("<a href="), QStringLiteral("<a style='color:%1' href=").arg(theme().accent2.name()));
        auto* l = new QLabel(html, w);
        l->setTextFormat(Qt::RichText);
        l->setOpenExternalLinks(true);
        l->setTextInteractionFlags(Qt::TextBrowserInteraction);
        l->setWordWrap(true);
        return l;
    };
    f->addRow(T("options.about.version"), new QLabel(T("options.about.version_detail").arg(appinfo::version())
                                                                              .arg(QString::fromLatin1(qVersion()))
                                                                              .arg(VISUALTV_PLUGIN_API), w));
    f->addRow(T("options.about.author"), new QLabel(QStringLiteral("© 2026 ") + appinfo::author(), w));
    if (!appinfo::website().isEmpty())
        f->addRow(T("options.about.website"), link(QStringLiteral("<a href='%1'>%1</a>").arg(appinfo::website())));
    f->addRow(T("options.about.license"), link(T("options.about.license_summary")));
    // FFmpeg: separate program, not shipped – status and set-up
    {
        auto* row = new QHBoxLayout;
        auto* st = new QLabel(w);
        auto refresh = [st] {
            std::string out;
            const bool ok = ffmpegsetup::available() && visualtv::run_capture({"ffmpeg", "-version"}, out) == 0;
            const QString ver = ok ? QString::fromStdString(out.substr(0, out.find('\n'))).section(' ', 2, 2) : QString();
            st->setText(ok ? T("options.about.ffmpeg_found").arg(ver) : QStringLiteral("<span style='color:#ff6b6b'>%1</span>").arg(T("options.about.ffmpeg_missing")));
        };
        refresh();
        row->addWidget(st);
        auto* setup = new QPushButton(T("options.about.setup"), w);
        connect(setup, &QPushButton::clicked, this, [this, refresh] { ffmpegsetup::runSetup(this); refresh(); });
        row->addWidget(setup);
        row->addStretch();
        f->addRow(QStringLiteral("FFmpeg"), row);
    }
    v->addLayout(f);

    auto* third = new QLabel(T("options.about.third_party_title"), w);
    third->setObjectName(QStringLiteral("sectionTitle"));
    v->addWidget(third);
    auto* t = link(T("options.about.third_party"));
    v->addWidget(t);
    auto* note = new QLabel(T("options.about.trademarks"), w);
    note->setObjectName(QStringLiteral("dim"));
    note->setWordWrap(true);
    v->addWidget(note);
    v->addStretch();

    auto* row = new QHBoxLayout;
    auto* lic = new QPushButton(T("options.about.license_button"), w);
    connect(lic, &QPushButton::clicked, this, [this] {
        QMessageBox box(this);
        box.setWindowTitle(T("options.about.license_title").arg(appinfo::name()));
        box.setText(T("options.about.license_text")
                        .arg(appinfo::name(), appinfo::author(), theme().accent2.name()));
        box.setTextFormat(Qt::RichText);
        box.exec();
    });
    row->addWidget(lic);
    row->addStretch();
    v->addLayout(row);
    return w;
}

// ------------------------------------------------------------ general ---

QWidget* OptionsDialog::buildGeneral() {
    QFormLayout* f;
    QWidget* w = page(this, f);
    theme_ = new QComboBox(w);
    for (const Theme& t : ThemeManager::instance().themes()) theme_->addItem(t.name, t.id);
    f->addRow(T("options.general.theme"), theme_);
    // language: language/<code>.json (+ optional <code>.png flag); takes effect after a restart
    {
        auto* row = new QHBoxLayout;
        auto* lang = new QComboBox(w);
        lang->setIconSize(QSize(24, 18));
        const QString sys = QString::fromStdString(visualtv::i18n::system_language());
        lang->addItem(languageIcon(sys), T("options.general.language_auto").arg(sys), QString());
        for (const auto& l : visualtv::i18n::available())
            lang->addItem(languageIcon(QString::fromStdString(l.code)), QString::fromStdString(l.name), QString::fromStdString(l.code));
        lang->setCurrentIndex(qMax(0, lang->findData(QString::fromStdString(visualtv::i18n::configured()))));
        row->addWidget(lang, 1);
        auto* restart = new QPushButton(T("options.general.language_restart"), w);
        restart->setVisible(false);
        row->addWidget(restart);
        f->addRow(T("options.general.language"), row);
        connect(lang, &QComboBox::activated, this, [lang, restart](int i) {
            visualtv::i18n::set_configured(lang->itemData(i).toString().toStdString());
            restart->setVisible(true);
        });
        connect(restart, &QPushButton::clicked, this, [] {
            // start a new instance once this one is gone (single-instance socket), then quit
            QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--restarted")});
            QCoreApplication::quit();
        });
    }
    autostart_ = new QCheckBox(T("options.general.autostart"), w);
    f->addRow(QString(), autostart_);
    connect(theme_, &QComboBox::activated, this, [this](int i) {
        const QString id = theme_->itemData(i).toString();
        ThemeManager::instance().setCurrent(id);
        QSettings().setValue("ui/theme", id);
    });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, [this] {
        QSignalBlocker b(theme_);
        theme_->setCurrentIndex(qMax(0, theme_->findData(ThemeManager::instance().current().id)));
    });
    connect(&ThemeManager::instance(), &ThemeManager::listChanged, this, [this] {
        QSignalBlocker b(theme_);
        theme_->clear();
        for (const Theme& t : ThemeManager::instance().themes()) theme_->addItem(t.name, t.id);
        theme_->setCurrentIndex(qMax(0, theme_->findData(ThemeManager::instance().current().id)));
    });
    connect(autostart_, &QCheckBox::toggled, this, [this](bool on) {
        if (!setAutostart(on)) QMessageBox::warning(this, T("options.general.autostart_title"), T("options.general.autostart_error"));
    });
    return w;
}

// --------------------------------------------------------- settings ⇄ ---

void OptionsDialog::refresh(const AppSettings& s) {
    loading_ = true;
    interval_->setValue(s.interval);
    crossfade_->setValue(s.crossfade);
    normalize_->setChecked(s.normalize);
    series_->setChecked(s.series);
    resume_->setChecked(s.resume);
    slideVideo_->setChecked(s.slideVideo);
    slideMusic_->setCurrentIndex(s.slideMusic);
    slideDirPath_ = s.slideMusicDir;
    slideDir_->setText(slideDirPath_.isEmpty() ? T("options.playback.choose_folder") : QStringLiteral("📁 ") + QFileInfo(slideDirPath_).fileName());
    slideDir_->setToolTip(slideDirPath_);
    slideDir_->setVisible(s.slideMusic == 1);
    slideMusic_->setEnabled(s.slideVideo);
    captions_->setChecked(s.photoCaptions);
    placesOnline_->setChecked(s.placesOnline);
    placesOnline_->setEnabled(s.photoCaptions);
    policy_->setCurrentIndex(s.policy);
    encoder_->setCurrentIndex(qMax(0, encoder_->findData(s.encoder)));
    night_->setChecked(s.night);
    subSize_->setCurrentIndex(s.subSize);
    subPos_->setCurrentIndex(s.subPos);
    subAuto_->setChecked(s.subAuto);
    screenAudio_->setCurrentIndex(s.screenAudio ? 0 : 1);
    if (pcMute_) pcMute_->setChecked(s.pcMute);
    mirrorMode_->setCurrentIndex(s.mirrorMode);
    port_->setValue(s.httpPort);
    phone_->setChecked(s.phoneRemote);
    phoneAudio_->setChecked(s.phoneAudio);
    phoneAutoTv_->setChecked(s.phoneAutoTv);
    phoneAutoTv_->setEnabled(s.phoneAudio);
    {
        const QStringList ph = PhoneAudio::pairedPhones();
        phonePaired_->setText(ph.isEmpty() ? T("options.network.no_paired") : ph.join(", "));
    }
    updatePhoneInfo();
    theme_->setCurrentIndex(qMax(0, theme_->findData(ThemeManager::instance().current().id)));
    {
        QSignalBlocker b(autostart_);
        autostart_->setChecked(autostartEnabled());
    }
    loading_ = false;
}

void OptionsDialog::commit() {
    if (loading_) return;
    AppSettings s = AppSettings::load();
    s.interval = interval_->value();
    s.crossfade = crossfade_->value();
    s.normalize = normalize_->isChecked();
    s.series = series_->isChecked();
    s.resume = resume_->isChecked();
    s.slideVideo = slideVideo_->isChecked();
    s.slideMusic = slideMusic_->currentIndex();
    s.slideMusicDir = slideDirPath_;
    s.photoCaptions = captions_->isChecked();
    s.placesOnline = placesOnline_->isChecked();
    s.policy = policy_->currentIndex();
    s.encoder = encoder_->currentData().toString();
    s.night = night_->isChecked();
    s.subSize = subSize_->currentIndex();
    s.subPos = subPos_->currentIndex();
    s.subAuto = subAuto_->isChecked();
    s.screenAudio = screenAudio_->currentIndex() == 0;
    if (pcMute_) s.pcMute = pcMute_->isChecked();
    s.mirrorMode = mirrorMode_->currentIndex();
    s.httpPort = port_->value();
    s.phoneRemote = phone_->isChecked();
    s.phoneAudio = phoneAudio_->isChecked();
    s.phoneAutoTv = phoneAutoTv_->isChecked();
    SettingsHub::instance().update(s);
}
