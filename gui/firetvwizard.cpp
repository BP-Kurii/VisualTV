// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "firetvwizard.hpp"

#include "firetvclient.hpp"
#include "i18n_qt.hpp"
#include "widgets.hpp"

#include <QApplication>
#include <functional>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {

// ---- drawn screens (simplified pictures of the TV menus, not real screenshots) ----
struct Mock {
    QString crumb;              // "Settings › My Fire TV"
    QStringList items;          // menu entries
    int focus = 0;              // highlighted entry
    QMap<int, QString> values;  // entry → value on the right ("ON")
    QString toast;              // message at the bottom
    QString dialogTitle, dialogText, dialogCheck;  // optional dialog in the middle
};

QPixmap drawMock(const Mock& m) {
    const int W = 640, H = 360;
    QPixmap px(W, H);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath frame;
    frame.addRoundedRect(QRectF(0, 0, W, H), 14, 14);
    p.fillPath(frame, QColor("#0d1117"));
    p.setClipPath(frame);
    QLinearGradient g(0, 0, W, H);
    g.setColorAt(0, QColor("#141b26"));
    g.setColorAt(1, QColor("#0a0d12"));
    p.fillRect(QRect(0, 0, W, H), g);
    QFont f = QApplication::font();
    f.setPixelSize(13);
    p.setFont(f);
    p.setPen(QColor("#8b95a5"));
    p.drawText(QRect(32, 18, W - 64, 22), Qt::AlignLeft | Qt::AlignVCenter, m.crumb);
    int y = 54;
    f.setPixelSize(17);
    p.setFont(f);
    for (int i = 0; i < m.items.size(); ++i) {
        const QRect r(32, y, W - 64, 36);
        if (i == m.focus) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#e8eaed"));
            p.drawRoundedRect(r, 6, 6);
            p.setPen(QColor("#0d1117"));
        } else {
            p.setPen(QColor("#d0d5dd"));
        }
        p.drawText(r.adjusted(14, 0, -14, 0), Qt::AlignLeft | Qt::AlignVCenter, m.items[i]);
        if (m.values.contains(i)) {
            const QString v = m.values.value(i);
            p.setPen(i == m.focus ? QColor("#0d1117") : (v == T("firetv.mock.on") ? QColor("#4ade80") : QColor("#8b95a5")));
            p.drawText(r.adjusted(14, 0, -14, 0), Qt::AlignRight | Qt::AlignVCenter, v);
        }
        y += 40;
    }
    if (!m.toast.isEmpty()) {
        f.setPixelSize(14);
        p.setFont(f);
        const QRect t(W / 2 - 200, H - 52, 400, 34);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 235));
        p.drawRoundedRect(t, 17, 17);
        p.setPen(QColor("#0d1117"));
        p.drawText(t, Qt::AlignCenter, m.toast);
    }
    if (!m.dialogTitle.isEmpty()) {
        p.fillRect(QRect(0, 0, W, H), QColor(0, 0, 0, 150));
        const QRect d(70, 56, W - 140, H - 112);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#232a35"));
        p.drawRoundedRect(d, 12, 12);
        f.setPixelSize(19);
        f.setBold(true);
        p.setFont(f);
        p.setPen(QColor("#ffffff"));
        p.drawText(d.adjusted(24, 18, -24, 0), Qt::AlignLeft | Qt::AlignTop, m.dialogTitle);
        f.setPixelSize(13);
        f.setBold(false);
        p.setFont(f);
        p.setPen(QColor("#c4cad4"));
        p.drawText(d.adjusted(24, 54, -24, 0), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m.dialogText);
        // checkbox
        const QRect cb(d.left() + 24, d.bottom() - 92, 18, 18);
        p.setBrush(QColor("#ff2ec4"));
        p.drawRoundedRect(cb, 3, 3);
        p.setPen(QPen(QColor("#ffffff"), 2.2));
        p.drawLine(cb.left() + 4, cb.center().y(), cb.center().x() - 1, cb.bottom() - 4);
        p.drawLine(cb.center().x() - 1, cb.bottom() - 4, cb.right() - 3, cb.top() + 4);
        p.setPen(QColor("#ffffff"));
        p.drawText(QRect(cb.right() + 10, cb.top() - 4, 400, 26), Qt::AlignLeft | Qt::AlignVCenter, m.dialogCheck);
        // buttons
        const QRect cancel(d.right() - 250, d.bottom() - 52, 110, 34), ok(d.right() - 130, d.bottom() - 52, 106, 34);
        p.setPen(QColor("#c4cad4"));
        p.drawText(cancel, Qt::AlignCenter, T("firetv.mock.cancel"));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#e8eaed"));
        p.drawRoundedRect(ok, 6, 6);
        p.setPen(QColor("#0d1117"));
        p.drawText(ok, Qt::AlignCenter, QStringLiteral("OK"));
    }
    // "illustration" mark so nobody mistakes it for a real screenshot
    f.setPixelSize(10);
    p.setFont(f);
    p.setPen(QColor(255, 255, 255, 90));
    p.drawText(QRect(0, 0, W - 12, H - 6), Qt::AlignRight | Qt::AlignBottom, T("firetv.mock.illustration"));
    return px;
}

QLabel* text(const QString& html, QWidget* parent) {
    auto* l = new QLabel(html, parent);
    l->setWordWrap(true);
    l->setTextFormat(Qt::RichText);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}
QLabel* picture(const Mock& m, QWidget* parent) {
    auto* l = new QLabel(parent);
    l->setPixmap(drawMock(m));
    l->setAlignment(Qt::AlignCenter);
    return l;
}
QLabel* title(const QString& t, QWidget* parent) {
    auto* l = new QLabel(t, parent);
    l->setObjectName(QStringLiteral("sectionTitle"));
    return l;
}

// a scrollable page
QWidget* page(QWidget* parent, const std::function<void(QWidget*, QVBoxLayout*)>& fill) {
    auto* sc = new QScrollArea(parent);
    sc->setWidgetResizable(true);
    sc->setFrameShape(QFrame::NoFrame);
    sc->setStyleSheet(QStringLiteral("QScrollArea{background:transparent} QScrollArea>QWidget>QWidget{background:transparent}"));
    auto* w = new QWidget(sc);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(4, 4, 12, 4);
    v->setSpacing(12);
    fill(w, v);
    v->addStretch();
    sc->setWidget(w);
    return sc;
}

}  // namespace

FireTvWizard::FireTvWizard(FireTvClient* client, QWidget* parent) : QDialog(parent), ftv_(client) {
    setWindowTitle(T("firetv.wiz.title"));
    resize(760, 720);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* bg = new Backdrop(this);
    outer->addWidget(bg);
    auto* root = new QVBoxLayout(bg);
    root->setContentsMargins(20, 16, 20, 16);
    auto* panel = new QFrame(bg);
    panel->setObjectName(QStringLiteral("panel"));
    auto* pl = new QVBoxLayout(panel);
    pl->setContentsMargins(18, 14, 18, 14);
    stepLabel_ = new QLabel(panel);
    stepLabel_->setObjectName(QStringLiteral("dim"));
    pl->addWidget(stepLabel_);
    pages_ = new QStackedWidget(panel);
    pl->addWidget(pages_, 1);
    root->addWidget(panel, 1);

    // 1 – welcome
    pages_->addWidget(page(pages_, [](QWidget* w, QVBoxLayout* v) {
        v->addWidget(title(T("firetv.wiz.welcome_title"), w));
        v->addWidget(text(T("firetv.wiz.welcome_text"), w));
    }));
    // 2 – developer options
    pages_->addWidget(page(pages_, [](QWidget* w, QVBoxLayout* v) {
        v->addWidget(title(T("firetv.wiz.dev_title"), w));
        v->addWidget(text(T("firetv.wiz.dev_text"), w));
        Mock m;
        m.crumb = T("firetv.mock.crumb_about");
        m.items = {QStringLiteral("Fire TV Stick 4K"), T("firetv.mock.storage"), T("firetv.mock.network"),
                   T("firetv.mock.updates"), T("firetv.mock.legal")};
        m.focus = 0;
        m.toast = T("firetv.mock.toast_developer");
        v->addWidget(picture(m, w));
    }));
    // 3 – ADB debugging
    pages_->addWidget(page(pages_, [](QWidget* w, QVBoxLayout* v) {
        v->addWidget(title(T("firetv.wiz.adb_title"), w));
        v->addWidget(text(T("firetv.wiz.adb_text"), w));
        Mock m;
        m.crumb = T("firetv.mock.crumb_dev");
        m.items = {T("firetv.mock.adb"), T("firetv.mock.unknown_apps")};
        m.focus = 0;
        m.values = {{0, T("firetv.mock.on")}, {1, T("firetv.mock.off")}};
        v->addWidget(picture(m, w));
    }));
    // 4 – connect & allow (live)
    connectPage_ = pages_->addWidget(page(pages_, [this](QWidget* w, QVBoxLayout* v) {
        v->addWidget(title(T("firetv.wiz.allow_title"), w));
        connState_ = text(T("firetv.wiz.searching"), w);
        connState_->setStyleSheet(QStringLiteral("padding:10px 12px; border-radius:10px; background:rgba(255,255,255,0.06)"));
        v->addWidget(connState_);
        v->addWidget(text(T("firetv.wiz.allow_text"), w));
        Mock m;
        m.crumb = T("firetv.mock.crumb_home");
        m.items = {QStringLiteral(" "), QStringLiteral(" "), QStringLiteral(" ")};
        m.focus = -1;
        m.dialogTitle = T("firetv.mock.allow_title");
        m.dialogText = T("firetv.mock.allow_text");
        m.dialogCheck = T("firetv.mock.allow_check");
        v->addWidget(picture(m, w));
        auto* again = new QPushButton(T("firetv.wiz.check_again"), w);
        connect(again, &QPushButton::clicked, this, [this] {
            lastState_.clear();
            connState_->setText(T("firetv.wiz.checking"));
            ftv_->connectDevice();
        });
        auto* copy = new QPushButton(T("firetv.wiz.copy_adb"), w);
        copy->setObjectName(QStringLiteral("adbCopy"));
        copy->setVisible(false);
        connect(copy, &QPushButton::clicked, this, [] { QApplication::clipboard()->setText(QStringLiteral("sudo apt install adb")); });
        auto* row = new QHBoxLayout;
        row->addWidget(again);
        row->addWidget(copy);
        row->addStretch();
        v->addLayout(row);
    }));
    // 5 – SIMPLINK / CEC (optional, live)
    cecPage_ = pages_->addWidget(page(pages_, [this](QWidget* w, QVBoxLayout* v) {
        v->addWidget(title(T("firetv.wiz.cec_title"), w));
        cecState_ = text(T("firetv.wiz.checking"), w);
        cecState_->setStyleSheet(QStringLiteral("padding:10px 12px; border-radius:10px; background:rgba(255,255,255,0.06)"));
        v->addWidget(cecState_);
        v->addWidget(text(T("firetv.wiz.cec_text"), w));
        Mock m;
        m.crumb = T("firetv.mock.crumb_display");
        m.items = {T("firetv.mock.display"), T("firetv.mock.audio"), T("firetv.mock.cec"),
                   T("firetv.mock.screensaver")};
        m.focus = 2;
        m.values = {{2, T("firetv.mock.on")}};
        v->addWidget(picture(m, w));
    }));
    // 6 – done
    pages_->addWidget(page(pages_, [](QWidget* w, QVBoxLayout* v) {
        v->addWidget(title(T("firetv.wiz.done_title"), w));
        v->addWidget(text(T("firetv.wiz.done_text"), w));
    }));

    auto* nav = new QHBoxLayout;
    back_ = new QPushButton(T("firetv.wiz.back"), bg);
    next_ = new QPushButton(T("firetv.wiz.next"), bg);
    next_->setObjectName(QStringLiteral("primary"));
    auto* close = new QPushButton(T("firetv.wiz.close"), bg);
    nav->addWidget(close);
    nav->addStretch();
    nav->addWidget(back_);
    nav->addWidget(next_);
    root->addLayout(nav);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(back_, &QPushButton::clicked, this, [this] { go(pages_->currentIndex() - 1); });
    connect(next_, &QPushButton::clicked, this, [this] {
        if (pages_->currentIndex() == pages_->count() - 1) {
            emit finishedSetup();
            accept();
        } else {
            go(pages_->currentIndex() + 1);
        }
    });

    connect(ftv_, &FireTvClient::status, this, [this](const QString& st, const QString& name) {
        if (pages_->currentIndex() != connectPage_) return;
        lastState_ = st;
        if (auto* b = findChild<QPushButton*>(QStringLiteral("adbCopy"))) b->setVisible(st == QLatin1String("noadb"));
        if (st == QLatin1String("device")) {
            connState_->setText(T("firetv.wiz.connected").arg(name.toHtmlEscaped(), ftv_->ip()));
            QTimer::singleShot(1500, this, [this] {
                if (pages_->currentIndex() == connectPage_) go(cecPage_);
            });
        } else if (st == QLatin1String("unauthorized")) {
            connState_->setText(T("firetv.wiz.unauthorized").arg(name.toHtmlEscaped()));
        } else if (st == QLatin1String("nodebug")) {
            connState_->setText(T("firetv.wiz.nodebug").arg(name.toHtmlEscaped()));
        } else if (st == QLatin1String("noadb")) {
            connState_->setText(T("firetv.wiz.noadb"));
        } else {
            connState_->setText(T("firetv.wiz.notfound"));
        }
    });
    poll_.setInterval(4000);
    connect(&poll_, &QTimer::timeout, this, &FireTvWizard::check);
    go(0);
}

void FireTvWizard::showEvent(QShowEvent* e) {
    QDialog::showEvent(e);
    go(pages_->currentIndex());
}

void FireTvWizard::go(int i) {
    i = qBound(0, i, pages_->count() - 1);
    pages_->setCurrentIndex(i);
    stepLabel_->setText(T("firetv.wiz.step").arg(i + 1).arg(pages_->count()));
    back_->setEnabled(i > 0);
    next_->setText(i == pages_->count() - 1 ? T("firetv.wiz.finish") : i == cecPage_ ? T("firetv.wiz.next_skip")
                                                                                       : T("firetv.wiz.next"));
    lastState_.clear();
    if (i == connectPage_ || i == cecPage_) {
        check();
        poll_.start();
    } else {
        poll_.stop();
    }
}

void FireTvWizard::check() {
    if (pages_->currentIndex() == connectPage_) {
        if (lastState_ != QLatin1String("device")) ftv_->connectDevice();  // also shows the "allow?" question at the TV
        return;
    }
    if (pages_->currentIndex() == cecPage_) {
        if (ftv_->ip().isEmpty()) {
            cecState_->setText(T("firetv.wiz.connect_first"));
            return;
        }
        connect(ftv_, &FireTvClient::linksChanged, this, [this] {
            const QString c = FireTvClient::cecText(ftv_->ip());
            if (c.isEmpty()) cecState_->setText(T("firetv.wiz.checking"));
            else if (c.startsWith(T("firetv.cec.off")))
                cecState_->setText(T("firetv.wiz.cec_off").arg(c));
            else cecState_->setText(T("firetv.wiz.cec_on").arg(c));
        }, Qt::SingleShotConnection);
        ftv_->refreshCec();
    }
}
