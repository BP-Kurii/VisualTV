// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "firetvdialog.hpp"

#include "firetvclient.hpp"
#include "i18n_qt.hpp"
#include "widgets.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
QPushButton* btn(const QString& text, QWidget* parent, int w = 64) {
    auto* b = new QPushButton(text, parent);
    b->setMinimumSize(w, 44);
    b->setFocusPolicy(Qt::NoFocus);  // arrow keys stay with the window (→ Fire TV)
    return b;
}
}  // namespace

FireTvDialog::FireTvDialog(FireTvClient* client, QWidget* parent) : QDialog(parent), ftv_(client) {
    setWindowTitle(QStringLiteral("Fire TV – VisualTV"));
    resize(1040, 600);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* bg = new Backdrop(this);
    outer->addWidget(bg);
    auto* root = new QHBoxLayout(bg);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(16);

    // left: preview + text input
    auto* left = new QFrame(bg);
    left->setObjectName(QStringLiteral("panel"));
    auto* ll = new QVBoxLayout(left);
    ll->setContentsMargins(14, 12, 14, 12);
    auto* title = new QLabel(QStringLiteral("FIRE TV"), left);
    title->setObjectName(QStringLiteral("sectionTitle"));
    ll->addWidget(title);
    auto* srow = new QHBoxLayout;
    sticks_ = new QComboBox(left);
    sticks_->setFocusPolicy(Qt::NoFocus);
    srow->addWidget(sticks_, 1);
    auto* setup = btn(T("firetv.dlg.setup"), left, 110);
    setup->setToolTip(T("firetv.dlg.setup_tip"));
    connect(setup, &QPushButton::clicked, this, [this] { emit setupRequested(false); });
    srow->addStretch();
    srow->addWidget(setup);
    ll->addLayout(srow);
    status_ = new QLabel(T("firetv.dlg.connecting"), left);
    status_->setObjectName(QStringLiteral("dim"));
    ll->addWidget(status_);
    link_ = new QLabel(left);
    link_->setObjectName(QStringLiteral("dim"));
    ll->addWidget(link_);
    preview_ = new QLabel(left);
    preview_->setMinimumSize(480, 270);
    preview_->setAlignment(Qt::AlignCenter);
    preview_->setStyleSheet(QStringLiteral("background:#05030a; border-radius:12px; color:#777"));
    preview_->setText(T("firetv.dlg.preview"));
    ll->addWidget(preview_, 1);
    live_ = new QCheckBox(T("firetv.dlg.live"), left);
    live_->setChecked(true);
    live_->setFocusPolicy(Qt::NoFocus);
    ll->addWidget(live_);
    auto* trow = new QHBoxLayout;
    text_ = new QLineEdit(left);
    text_->setPlaceholderText(T("firetv.dlg.text_placeholder"));
    auto* send = btn(T("firetv.dlg.send"), left, 90);
    auto* search = btn(T("firetv.dlg.send_search"), left, 140);
    trow->addWidget(text_, 1);
    trow->addWidget(send);
    trow->addWidget(search);
    ll->addLayout(trow);
    root->addWidget(left, 3);

    // right: D-pad, keys, apps
    auto* right = new QFrame(bg);
    right->setObjectName(QStringLiteral("panel"));
    auto* rl = new QVBoxLayout(right);
    rl->setContentsMargins(14, 12, 14, 12);
    rl->setSpacing(10);
    auto* pad = new QGridLayout;
    pad->setSpacing(6);
    struct K { QString label, code; int r, c; };
    for (const K& k : {K{"▲", "KEYCODE_DPAD_UP", 0, 1}, K{"◀", "KEYCODE_DPAD_LEFT", 1, 0}, K{"OK", "KEYCODE_DPAD_CENTER", 1, 1},
                       K{"▶", "KEYCODE_DPAD_RIGHT", 1, 2}, K{"▼", "KEYCODE_DPAD_DOWN", 2, 1}}) {
        auto* b = btn(k.label, right, 72);
        connect(b, &QPushButton::clicked, this, [this, c = k.code] { ftv_->key(c); });
        pad->addWidget(b, k.r, k.c);
    }
    rl->addLayout(pad);
    auto* nav = new QHBoxLayout;
    for (const K& k : {K{T("firetv.key.back"), "KEYCODE_BACK", 0, 0}, K{T("firetv.key.home"), "KEYCODE_HOME", 0, 0}, K{T("firetv.key.menu"), "KEYCODE_MENU", 0, 0}}) {
        auto* b = btn(k.label, right, 80);
        connect(b, &QPushButton::clicked, this, [this, c = k.code] { ftv_->key(c); });
        nav->addWidget(b);
    }
    rl->addLayout(nav);
    auto* media = new QHBoxLayout;
    for (const K& k : {K{"◀◀", "KEYCODE_MEDIA_REWIND", 0, 0}, K{"▶ ❚❚", "KEYCODE_MEDIA_PLAY_PAUSE", 0, 0}, K{"▶▶", "KEYCODE_MEDIA_FAST_FORWARD", 0, 0}}) {
        auto* b = btn(k.label, right);
        connect(b, &QPushButton::clicked, this, [this, c = k.code] { ftv_->key(c); });
        media->addWidget(b);
    }
    rl->addLayout(media);
    auto* appsTitle = new QLabel(T("firetv.dlg.apps"), right);
    appsTitle->setObjectName(QStringLiteral("sectionTitle"));
    rl->addWidget(appsTitle);
    appsBox_ = new QWidget(right);
    appsGrid_ = new QGridLayout(appsBox_);
    appsGrid_->setContentsMargins(0, 0, 0, 0);
    appsGrid_->setSpacing(6);
    rl->addWidget(appsBox_);
    rl->addStretch();
    auto* power = new QHBoxLayout;
    auto* sl = btn(T("firetv.dlg.sleep"), right, 120);
    auto* wk = btn(T("firetv.dlg.wake"), right, 120);
    power->addWidget(sl);
    power->addWidget(wk);
    rl->addLayout(power);
    root->addWidget(right, 2);

    connect(send, &QPushButton::clicked, this, [this] { ftv_->text(text_->text()); text_->clear(); });
    connect(search, &QPushButton::clicked, this, [this] { ftv_->text(text_->text(), true); text_->clear(); });
    connect(text_, &QLineEdit::returnPressed, this, [this] { ftv_->text(text_->text(), true); text_->clear(); setFocus(); });
    connect(sl, &QPushButton::clicked, ftv_, &FireTvClient::sleep);
    connect(wk, &QPushButton::clicked, ftv_, &FireTvClient::wake);
    connect(ftv_, &FireTvClient::appsChanged, this, &FireTvDialog::rebuildApps);
    connect(ftv_, &FireTvClient::status, this, [this](const QString& st, const QString& name) {
        if (st == "device") status_->setText(T("firetv.dlg.connected").arg(name, ftv_->ip()));
        else if (st == "unauthorized") status_->setText(T("firetv.dlg.unauthorized"));
        else if (st == "noadb") status_->setText(T("firetv.dlg.noadb"));
        else if (st == "nodebug") status_->setText(T("firetv.dlg.nodebug").arg(name));
        else status_->setText(T("firetv.dlg.notfound"));
        if (isVisible() && (st == "noadb" || st == "nodebug" || st == "notfound")) emit setupRequested(true);
    });
    connect(ftv_, &FireTvClient::screenshotReady, this, [this](const QImage& img) {
        if (!img.isNull()) preview_->setPixmap(QPixmap::fromImage(img.scaled(preview_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    });
    shots_.setInterval(3000);
    connect(&shots_, &QTimer::timeout, this, [this] {
        if (live_->isChecked()) ftv_->screenshot();
    });
    connect(sticks_, &QComboBox::activated, this, [this](int i) { ftv_->select(sticks_->itemData(i).toString()); });
    connect(ftv_, &FireTvClient::sticksChanged, this, &FireTvDialog::refreshSticks);
    connect(ftv_, &FireTvClient::linksChanged, this, &FireTvDialog::refreshSticks);
    connect(ftv_, &FireTvClient::status, this, &FireTvDialog::refreshSticks);
    rebuildApps();
    refreshSticks();
}

void FireTvDialog::refreshSticks() {
    QSignalBlocker b(sticks_);
    sticks_->clear();
    QStringList list = FireTvClient::knownSticks();
    if (list.isEmpty() && !ftv_->ip().isEmpty()) list << ftv_->ip() + "|" + ftv_->name();
    for (const QString& e : list) sticks_->addItem(e.section('|', 1) + "  (" + e.section('|', 0, 0) + ")", e.section('|', 0, 0));
    sticks_->setCurrentIndex(qMax(0, sticks_->findData(ftv_->ip())));
    sticks_->setVisible(list.size() > 1);  // a choice only with several sticks
    const QString lt = ftv_->ip().isEmpty() ? QString() : FireTvClient::linkText(ftv_->ip());
    link_->setText(lt.isEmpty() ? QString() : lt == T("firetv.link.unchecked") ? T("firetv.dlg.link_checking")
                                                                              : T("firetv.dlg.plugged").arg(lt));
}

void FireTvDialog::rebuildApps() {
    while (QLayoutItem* it = appsGrid_->takeAt(0)) {
        delete it->widget();
        delete it;
    }
    int i = 0;
    for (const auto& [pkg, name] : ftv_->apps()) {
        auto* b = btn(name, appsBox_, 100);
        connect(b, &QPushButton::clicked, this, [this, p = pkg] { ftv_->launch(p); });
        appsGrid_->addWidget(b, i / 3, i % 3);
        ++i;
    }
}

void FireTvDialog::showEvent(QShowEvent* e) {
    QDialog::showEvent(e);
    ftv_->connectDevice();
    connect(ftv_, &FireTvClient::sticksChanged, ftv_, &FireTvClient::detectLinks, Qt::SingleShotConnection);
    ftv_->discoverAll();  // all sticks + which TV each one is plugged into
    shots_.start();
    ftv_->screenshot();
    setFocus();
}

void FireTvDialog::hideEvent(QHideEvent* e) {
    shots_.stop();
    QDialog::hideEvent(e);
}

void FireTvDialog::keyPressEvent(QKeyEvent* e) {
    if (text_->hasFocus()) return QDialog::keyPressEvent(e);
    static const QMap<int, QString> keys = {
        {Qt::Key_Up, "KEYCODE_DPAD_UP"},       {Qt::Key_Down, "KEYCODE_DPAD_DOWN"}, {Qt::Key_Left, "KEYCODE_DPAD_LEFT"},
        {Qt::Key_Right, "KEYCODE_DPAD_RIGHT"}, {Qt::Key_Return, "KEYCODE_DPAD_CENTER"}, {Qt::Key_Enter, "KEYCODE_DPAD_CENTER"},
        {Qt::Key_Escape, "KEYCODE_BACK"},      {Qt::Key_Backspace, "KEYCODE_BACK"}, {Qt::Key_Space, "KEYCODE_MEDIA_PLAY_PAUSE"},
        {Qt::Key_H, "KEYCODE_HOME"},           {Qt::Key_M, "KEYCODE_MENU"}};
    auto it = keys.find(e->key());
    if (it != keys.end()) {
        ftv_->key(it.value());
        e->accept();
        return;
    }
    QDialog::keyPressEvent(e);
}
