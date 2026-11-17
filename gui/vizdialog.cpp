// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "vizdialog.hpp"
#include "i18n_qt.hpp"
#include "theme.hpp"
#include "vizrunner.hpp"
#include "widgets.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QVBoxLayout>

// ------------------------------------------------------------------ screen ---

VizScreen::VizScreen(QWidget* parent) : QWidget(parent) {
    setMinimumSize(320, 180);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void VizScreen::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const Theme& t = theme();
    QRectF avail = QRectF(rect()).adjusted(10, 10, -10, -10);
    qreal w = qMin(avail.width(), avail.height() * 16.0 / 9.0), h = w * 9.0 / 16.0;
    QRectF r(avail.center().x() - w / 2, avail.center().y() - h / 2, w, h);
    for (int i = 6; i > 0; --i) {
        QColor g = t.accent;
        g.setAlpha(12);
        p.setPen(QPen(g, i * 3));
        p.drawRoundedRect(r, 16, 16);
    }
    QPainterPath clip;
    clip.addRoundedRect(r, 16, 16);
    p.setClipPath(clip);
    p.fillRect(r, Qt::black);
    if (!img_.isNull()) p.drawImage(r, img_);
    p.setClipping(false);
    p.setPen(QPen(t.panelBorder, 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r, 16, 16);
    if (!caption_.isEmpty()) {
        QFont f = font();
        f.setBold(true);
        p.setFont(f);
        QFontMetricsF fm(f);
        QRectF pill(r.left() + 12, r.top() + 12, fm.horizontalAdvance(caption_) + 20, fm.height() + 8);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 150));
        p.drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
        p.setPen(Qt::white);
        p.drawText(pill, Qt::AlignCenter, caption_);
    }
}

// ------------------------------------------------------------------ dialog ---

VizDialog::VizDialog(QStringList audioFiles, QWidget* parent) : QDialog(parent), audio_(std::move(audioFiles)) {
    setWindowTitle(T("viz.window_title"));
    resize(1160, 820);
    runner_ = new VizRunner(this);

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* bg = new Backdrop(this);
    outer->addWidget(bg);
    auto* root = new QVBoxLayout(bg);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(12);

    auto* head = new QHBoxLayout;
    head->addWidget(new GradientTitle(T("viz.title"), bg));
    head->addStretch();
    enabled_ = new QCheckBox(T("viz.enabled"), bg);
    enabled_->setToolTip(T("viz.enabled_tip"));
    head->addWidget(enabled_);
    root->addLayout(head);

    auto* body = new QHBoxLayout;
    body->setSpacing(14);
    root->addLayout(body, 1);

    // left: settings
    auto* left = new QFrame(bg);
    left->setObjectName(QStringLiteral("panel"));
    left->setMinimumWidth(400);
    auto* ll = new QVBoxLayout(left);
    ll->setContentsMargins(16, 14, 16, 14);
    auto* fxTitle = new QLabel(T("viz.section.effects"), left);
    fxTitle->setObjectName(QStringLiteral("sectionTitle"));
    ll->addWidget(fxTitle);
    list_ = new QListWidget(left);
    list_->setMinimumHeight(170);
    for (const auto& e : vizEffects()) {
        auto* it = new QListWidgetItem(e.name, list_);
        it->setData(Qt::UserRole, e.id);
        it->setData(Qt::UserRole + 1, e.description);
        it->setToolTip(e.description);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(Qt::Checked);
    }
    ll->addWidget(list_, 1);
    desc_ = new QLabel(left);
    desc_->setObjectName(QStringLiteral("dim"));
    desc_->setWordWrap(true);
    desc_->setMinimumHeight(36);
    ll->addWidget(desc_);

    auto* form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignLeft);
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(8);
    auto* modeRow = new QHBoxLayout;
    mode_ = new QComboBox(left);
    mode_->addItem(T("viz.mode.fixed"), "fixed");
    mode_->addItem(T("viz.mode.random"), "random");
    mode_->addItem(T("viz.mode.cycle"), "cycle");
    cycle_ = new QSpinBox(left);
    cycle_->setRange(10, 600);
    cycle_->setSuffix(QStringLiteral(" s"));
    modeRow->addWidget(mode_, 1);
    modeRow->addWidget(cycle_);
    form->addRow(T("viz.mode"), modeRow);
    res_ = new QComboBox(left);
    res_->addItem(T("viz.res.fast"), QSize(960, 540));
    res_->addItem(QStringLiteral("1280 × 720 (HD)"), QSize(1280, 720));
    res_->addItem(QStringLiteral("1600 × 900 (HD+)"), QSize(1600, 900));
    res_->addItem(QStringLiteral("1920 × 1080 (Full HD)"), QSize(1920, 1080));
    res_->addItem(QStringLiteral("2560 × 1440 (QHD)"), QSize(2560, 1440));
    res_->addItem(QStringLiteral("3840 × 2160 (4K UHD)"), QSize(3840, 2160));
    fps_ = new QComboBox(left);
    for (int f : {25, 30, 50, 60}) fps_->addItem(T("viz.fps").arg(f), f);
    auto* resRow = new QHBoxLayout;
    resRow->addWidget(res_, 1);
    resRow->addWidget(fps_);
    form->addRow(T("viz.resolution"), resRow);
    resHint_ = new QLabel(T("viz.res_hint"),
                          left);
    resHint_->setObjectName(QStringLiteral("dim"));
    resHint_->setWordWrap(true);
    resHint_->hide();
    form->addRow(QString(), resHint_);
    palette_ = new QComboBox(left);
    for (const auto& p : vizPalettes()) palette_->addItem(p.second, p.first);
    form->addRow(T("viz.colors"), palette_);
    auto* sensRow = new QHBoxLayout;
    sens_ = new QSlider(Qt::Horizontal, left);
    sens_->setRange(40, 250);
    sensLabel_ = new QLabel(left);
    sensLabel_->setMinimumWidth(42);
    sensRow->addWidget(sens_, 1);
    sensRow->addWidget(sensLabel_);
    form->addRow(T("viz.sensitivity"), sensRow);
    quality_ = new QComboBox(left);
    quality_->addItem(T("viz.quality.fast"), "fast");
    quality_->addItem(T("viz.quality.balanced"), "balanced");
    quality_->addItem(T("viz.quality.high"), "high");
    form->addRow(T("viz.quality"), quality_);
    title_ = new QCheckBox(T("viz.show_title"), left);
    form->addRow(QString(), title_);
    cover_ = new QCheckBox(T("viz.show_cover"), left);
    cover_->setToolTip(T("viz.show_cover_tip"));
    form->addRow(QString(), cover_);
    karaoke_ = new QCheckBox(T("viz.karaoke"), left);
    karaoke_->setToolTip(T("viz.karaoke_tip"));
    form->addRow(QString(), karaoke_);
    lyricsOnline_ = new QCheckBox(T("viz.lyrics_online"), left);
    lyricsOnline_->setToolTip(T("viz.lyrics_online_tip"));
    form->addRow(QString(), lyricsOnline_);
    songInfoOnline_ = new QCheckBox(T("viz.songinfo_online"), left);
    songInfoOnline_->setToolTip(T("viz.songinfo_online_tip"));
    form->addRow(QString(), songInfoOnline_);

    // stereoscopic 3D
    stereo_ = new QCheckBox(T("viz.stereo"), left);
    stereo_->setToolTip(T("viz.stereo_tip"));
    form->addRow(QStringLiteral("3D"), stereo_);
    stereoRow_ = new QWidget(left);
    auto* sr = new QHBoxLayout(stereoRow_);
    sr->setContentsMargins(0, 0, 0, 0);
    stereoFormat_ = new QComboBox(stereoRow_);
    stereoFormat_->addItem(T("viz.stereo.tab"), "tab");
    stereoFormat_->addItem(T("viz.stereo.sbs"), "sbs");
    stereoFormat_->setToolTip(T("viz.stereo_format_tip"));
    sr->addWidget(stereoFormat_, 1);
    sr->addWidget(new QLabel(T("viz.depth"), stereoRow_));
    depth_ = new QSlider(Qt::Horizontal, stereoRow_);
    depth_->setRange(10, 100);
    depth_->setMinimumWidth(90);
    depthLabel_ = new QLabel(stereoRow_);
    depthLabel_->setMinimumWidth(36);
    sr->addWidget(depth_);
    sr->addWidget(depthLabel_);
    form->addRow(QString(), stereoRow_);
    ll->addLayout(form);
    body->addWidget(left, 4);

    // right: preview
    auto* right = new QFrame(bg);
    right->setObjectName(QStringLiteral("panel"));
    auto* rl = new QVBoxLayout(right);
    rl->setContentsMargins(16, 14, 16, 14);
    auto* pvTitle = new QLabel(T("viz.section.preview"), right);
    pvTitle->setObjectName(QStringLiteral("sectionTitle"));
    rl->addWidget(pvTitle);
    screen_ = new VizScreen(right);
    rl->addWidget(screen_, 1);
    auto* musicRow = new QHBoxLayout;
    musicRow->addWidget(new QLabel(T("viz.preview_music"), right));
    music_ = new QComboBox(right);
    music_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    music_->setMinimumContentsLength(24);
    musicRow->addWidget(music_, 1);
    auto* pick = new QPushButton(T("viz.pick_file"), right);
    musicRow->addWidget(pick);
    rl->addLayout(musicRow);
    auto* hint = new QLabel(T("viz.preview_hint"), right);
    hint->setObjectName(QStringLiteral("dim"));
    rl->addWidget(hint);

    // drops
    auto* dropHead = new QHBoxLayout;
    auto* dropTitle = new QLabel(T("viz.section.drops"), right);
    dropTitle->setObjectName(QStringLiteral("sectionTitle"));
    dropHead->addWidget(dropTitle);
    dropHead->addStretch();
    drops_ = new QCheckBox(T("viz.drops"), right);
    drops_->setToolTip(T("viz.drops_tip"));
    dropHead->addWidget(drops_);
    rl->addLayout(dropHead);
    dropBox_ = new QWidget(right);
    auto* dg = new QGridLayout(dropBox_);
    dg->setContentsMargins(0, 0, 0, 0);
    dg->setHorizontalSpacing(18);
    int di = 0;
    for (const auto& d : vizDropStyles()) {
        auto* cb = new QCheckBox(QString(d.name).replace(QLatin1Char('&'), QLatin1String("&&")), dropBox_);
        cb->setProperty("dropId", d.id);
        cb->setToolTip(d.description);
        dg->addWidget(cb, di / 3, di % 3);
        dropChecks_ << cb;
        ++di;
    }
    rl->addWidget(dropBox_);
    body->addWidget(right, 5);

    auto* foot = new QHBoxLayout;
    foot->addStretch();
    auto* close = new QPushButton(T("viz.close"), bg);
    close->setDefault(true);
    foot->addWidget(close);
    root->addLayout(foot);
    connect(close, &QPushButton::clicked, this, &QDialog::close);

    setAudioFiles(audio_);
    load();

    connect(runner_, &VizRunner::frame, screen_, &VizScreen::setImage);
    connect(list_, &QListWidget::currentItemChanged, this, [this] {
        auto* it = list_->currentItem();
        desc_->setText(it ? it->data(Qt::UserRole + 1).toString() : QString());
        screen_->setCaption(it ? it->text() : QString());
        commit();
        restartPreview();
    });
    connect(list_, &QListWidget::itemChanged, this, [this] { commit(); });
    for (QComboBox* c : {mode_, res_, fps_, quality_})
        connect(c, &QComboBox::currentIndexChanged, this, [this] { commit(); });
    connect(palette_, &QComboBox::currentIndexChanged, this, [this] {
        commit();
        runner_->updatePalette(cfg_, theme().accent, theme().accent2);
    });
    connect(cycle_, &QSpinBox::valueChanged, this, [this] { commit(); });
    connect(enabled_, &QCheckBox::toggled, this, [this] { commit(); });
    connect(title_, &QCheckBox::toggled, this, [this] { commit(); restartPreview(); });
    connect(cover_, &QCheckBox::toggled, this, [this] { commit(); restartPreview(); });
    connect(karaoke_, &QCheckBox::toggled, this, [this] { commit(); restartPreview(); });
    connect(lyricsOnline_, &QCheckBox::toggled, this, [this] { commit(); restartPreview(); });
    connect(songInfoOnline_, &QCheckBox::toggled, this, [this] { commit(); restartPreview(); });
    connect(stereo_, &QCheckBox::toggled, this, [this](bool on) {
        // both eyes share one frame – use the full 1920×1080 the TV can take
        if (on && res_->currentData().toSize().height() < 1080) {
            QSignalBlocker b(res_);
            res_->setCurrentIndex(res_->findData(QSize(1920, 1080)));
        }
        commit();
    });
    connect(stereoFormat_, &QComboBox::currentIndexChanged, this, [this] { commit(); });
    connect(drops_, &QCheckBox::toggled, this, [this] {
        commit();
        restartPreview();
    });
    for (auto* cb : dropChecks_)
        connect(cb, &QCheckBox::toggled, this, [this] {
            commit();
            restartPreview();
        });
    connect(depth_, &QSlider::valueChanged, this, [this](int v) {
        depthLabel_->setText(QStringLiteral("%1 %").arg(v));
        commit();
    });
    connect(sens_, &QSlider::valueChanged, this, [this](int v) {
        sensLabel_->setText(QStringLiteral("%1×").arg(v / 100.0, 0, 'f', 1));
        commit();
        runner_->setSensitivity(v / 100.0);
    });
    connect(music_, &QComboBox::activated, this, [this] { restartPreview(); });
    connect(pick, &QPushButton::clicked, this, [this] {
        QString f = QFileDialog::getOpenFileName(this, T("viz.preview_music"), QString(),
                                                 T("viz.audio_filter"));
        if (f.isEmpty()) return;
        music_->insertItem(1, QFileInfo(f).fileName(), f);
        music_->setCurrentIndex(1);
        restartPreview();
    });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this,
            [this] { runner_->updatePalette(cfg_, theme().accent, theme().accent2); });
}

void VizDialog::setAudioFiles(const QStringList& files) {
    audio_ = files;
    QString cur = music_->currentData().toString();
    QSignalBlocker b(music_);
    music_->clear();
    music_->addItem(T("viz.demo_beat"), QString());
    for (const QString& f : files) music_->addItem(QFileInfo(f).fileName(), f);
    int idx = music_->findData(cur);
    music_->setCurrentIndex(idx >= 0 ? idx : (files.isEmpty() ? 0 : 1));
}

void VizDialog::load() {
    loading_ = true;
    cfg_ = VizConfig::load();
    enabled_->setChecked(cfg_.enabled);
    for (int i = 0; i < list_->count(); ++i) {
        auto* it = list_->item(i);
        QString id = it->data(Qt::UserRole).toString();
        it->setCheckState(cfg_.pool.contains(id) ? Qt::Checked : Qt::Unchecked);
        if (id == cfg_.preset) list_->setCurrentItem(it);
    }
    if (!list_->currentItem()) list_->setCurrentRow(0);
    desc_->setText(list_->currentItem()->data(Qt::UserRole + 1).toString());
    screen_->setCaption(list_->currentItem()->text());
    mode_->setCurrentIndex(qMax(0, mode_->findData(cfg_.mode)));
    cycle_->setValue(cfg_.cycleSeconds);
    res_->setCurrentIndex(qMax(0, res_->findData(cfg_.resolution)));
    fps_->setCurrentIndex(qMax(0, fps_->findData(cfg_.fps)));
    palette_->setCurrentIndex(qMax(0, palette_->findData(cfg_.palette)));
    sens_->setValue(int(cfg_.sensitivity * 100));
    sensLabel_->setText(QStringLiteral("%1×").arg(cfg_.sensitivity, 0, 'f', 1));
    quality_->setCurrentIndex(qMax(0, quality_->findData(cfg_.quality)));
    title_->setChecked(cfg_.title);
    cover_->setChecked(cfg_.cover);
    karaoke_->setChecked(cfg_.karaoke);
    lyricsOnline_->setChecked(cfg_.lyricsOnline);
    songInfoOnline_->setChecked(cfg_.songInfoOnline);
    lyricsOnline_->setEnabled(cfg_.karaoke);
    stereo_->setChecked(cfg_.stereo);
    drops_->setChecked(cfg_.drops);
    for (auto* cb : dropChecks_) cb->setChecked(cfg_.dropStyles.contains(cb->property("dropId").toString()));
    dropBox_->setEnabled(cfg_.drops);
    stereoFormat_->setCurrentIndex(qMax(0, stereoFormat_->findData(cfg_.stereoFormat)));
    depth_->setValue(int(cfg_.depth * 100));
    depthLabel_->setText(QStringLiteral("%1 %").arg(depth_->value()));
    stereoRow_->setEnabled(cfg_.stereo);
    cycle_->setEnabled(cfg_.mode == QLatin1String("cycle"));
    updateFpsLimit();
    loading_ = false;
}

void VizDialog::updateFpsLimit() {
    // 3D packs both eyes into one frame of at most 1920×1080
    auto* rmodel = qobject_cast<QStandardItemModel*>(res_->model());
    for (int i = 0; i < res_->count(); ++i) {
        bool ok = !stereo_->isChecked() || res_->itemData(i).toSize().height() <= 1080;
        if (rmodel) rmodel->item(i)->setEnabled(ok);
        if (!ok && res_->currentIndex() == i) res_->setCurrentIndex(res_->findData(QSize(1920, 1080)));
    }
    bool high = res_->currentData().toSize().height() > 1080;
    resHint_->setVisible(high);
    auto* model = qobject_cast<QStandardItemModel*>(fps_->model());
    for (int i = 0; i < fps_->count(); ++i) {
        bool ok = !high || fps_->itemData(i).toInt() <= 30;
        if (model) model->item(i)->setEnabled(ok);
        if (!ok && fps_->currentIndex() == i) fps_->setCurrentIndex(fps_->findData(30));
    }
}

QString VizDialog::selectedEffect() const {
    auto* it = list_->currentItem();
    return it ? it->data(Qt::UserRole).toString() : QString();
}

void VizDialog::commit() {
    if (loading_) return;
    cfg_.enabled = enabled_->isChecked();
    cfg_.pool.clear();
    for (int i = 0; i < list_->count(); ++i)
        if (list_->item(i)->checkState() == Qt::Checked) cfg_.pool << list_->item(i)->data(Qt::UserRole).toString();
    if (cfg_.pool.isEmpty() && list_->currentItem()) {  // at least one effect stays active
        QSignalBlocker b(list_);
        list_->currentItem()->setCheckState(Qt::Checked);
        cfg_.pool << selectedEffect();
    }
    cfg_.preset = selectedEffect();
    cfg_.mode = mode_->currentData().toString();
    cfg_.cycleSeconds = cycle_->value();
    cfg_.resolution = res_->currentData().toSize();
    cfg_.fps = fps_->currentData().toInt();
    cfg_.palette = palette_->currentData().toString();
    cfg_.sensitivity = sens_->value() / 100.0;
    cfg_.quality = quality_->currentData().toString();
    cfg_.title = title_->isChecked();
    cfg_.cover = cover_->isChecked();
    cfg_.karaoke = karaoke_->isChecked();
    cfg_.lyricsOnline = lyricsOnline_->isChecked();
    cfg_.songInfoOnline = songInfoOnline_->isChecked();
    lyricsOnline_->setEnabled(cfg_.karaoke);
    cfg_.stereo = stereo_->isChecked();
    cfg_.drops = drops_->isChecked();
    cfg_.dropStyles.clear();
    for (auto* cb : dropChecks_)
        if (cb->isChecked()) cfg_.dropStyles << cb->property("dropId").toString();
    dropBox_->setEnabled(cfg_.drops);
    cfg_.stereoFormat = stereoFormat_->currentData().toString();
    cfg_.depth = depth_->value() / 100.0;
    stereoRow_->setEnabled(cfg_.stereo);
    cycle_->setEnabled(cfg_.mode == QLatin1String("cycle"));
    updateFpsLimit();
    cfg_.resolution = res_->currentData().toSize();
    cfg_.fps = fps_->currentData().toInt();
    cfg_.save();
    emit configChanged(cfg_);
}

void VizDialog::restartPreview() {
    if (!isVisible()) return;
    runner_->configure(cfg_, theme().accent, theme().accent2, QSize(480, 270), selectedEffect());
    // (re)start the music: the engine was rebuilt and needs the song's title/cover/lyrics again
    QString file = music_->currentData().toString();
    runner_->start(file, file.isEmpty() ? 0 : 45);
}

void VizDialog::showEvent(QShowEvent* e) {
    QDialog::showEvent(e);
    restartPreview();
}

void VizDialog::hideEvent(QHideEvent* e) {
    runner_->stop();
    QDialog::hideEvent(e);
}
