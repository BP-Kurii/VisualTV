// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "firetvwizard.hpp"

#include "firetvclient.hpp"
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
    QString crumb;              // "Einstellungen › Mein Fire TV"
    QStringList items;          // menu entries
    int focus = 0;              // highlighted entry
    QMap<int, QString> values;  // entry → value on the right ("AN")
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
            p.setPen(i == m.focus ? QColor("#0d1117") : (v == "AN" ? QColor("#4ade80") : QColor("#8b95a5")));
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
        p.drawText(cancel, Qt::AlignCenter, QStringLiteral("Abbrechen"));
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
    p.drawText(QRect(0, 0, W - 12, H - 6), Qt::AlignRight | Qt::AlignBottom, QStringLiteral("Abbildung (vereinfacht)"));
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
    setWindowTitle(QStringLiteral("Fire TV einrichten – LG Cast"));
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
        v->addWidget(title(QStringLiteral("FIRE TV MIT LG CAST STEUERN"), w));
        v->addWidget(text(QStringLiteral(
            "LG Cast kann deinen Fire TV Stick fernsteuern – am PC und am Handy: Steuerkreuz, Apps starten, "
            "<b>Text ins Suchfeld tippen</b>, Live-Vorschau. Außerdem erkennt es, an welchem Fernseher der Stick steckt.<br><br>"
            "Dafür braucht es am Stick einmalig eine Einstellung: <b>ADB-Debugging</b>. Sie bleibt dauerhaft an, auch nach "
            "einem Neustart. Fremde Geräte müssen am Fernseher ausdrücklich zugelassen werden – das ist der Schutz.<br><br>"
            "<b>Du brauchst:</b> die Fire-TV-Fernbedienung, Stick und PC im selben Heimnetz, etwa 3 Minuten."), w));
    }));
    // 2 – developer options
    pages_->addWidget(page(pages_, [](QWidget* w, QVBoxLayout* v) {
        v->addWidget(title(QStringLiteral("1 · ENTWICKLEROPTIONEN FREISCHALTEN"), w));
        v->addWidget(text(QStringLiteral(
            "Neuere Fire TV Sticks verstecken die Entwickleroptionen. So holst du sie hervor:<ol>"
            "<li>Am Startbildschirm ganz rechts das <b>Zahnrad</b> (Einstellungen) öffnen.</li>"
            "<li><b>Mein Fire TV</b> wählen, dann <b>Info</b>.</li>"
            "<li>Auf dem obersten Eintrag (dem Namen deines Sticks, z. B. „Fire TV Stick 4K“) <b>7-mal schnell OK</b> drücken.</li>"
            "<li>Unten erscheint „Du bist jetzt Entwickler“.</li></ol>"
            "Gibt es unter <i>Mein Fire TV</i> schon <b>Entwickleroptionen</b>, kannst du diesen Schritt überspringen."), w));
        Mock m;
        m.crumb = QStringLiteral("Einstellungen › Mein Fire TV › Info");
        m.items = {QStringLiteral("Fire TV Stick 4K"), QStringLiteral("Speicher"), QStringLiteral("Netzwerk"),
                   QStringLiteral("Nach Updates suchen"), QStringLiteral("Rechtliche Hinweise")};
        m.focus = 0;
        m.toast = QStringLiteral("Keine weiteren Schritte erforderlich. Du bist jetzt Entwickler.");
        v->addWidget(picture(m, w));
    }));
    // 3 – ADB debugging
    pages_->addWidget(page(pages_, [](QWidget* w, QVBoxLayout* v) {
        v->addWidget(title(QStringLiteral("2 · ADB-DEBUGGING EINSCHALTEN"), w));
        v->addWidget(text(QStringLiteral(
            "<ol><li>Einmal <b>Zurück</b> drücken, du bist wieder in <b>Mein Fire TV</b>.</li>"
            "<li><b>Entwickleroptionen</b> öffnen.</li>"
            "<li><b>ADB-Debugging</b> auf <b>AN</b> stellen und die Rückfrage bestätigen.</li></ol>"
            "„Apps unbekannter Herkunft“ brauchst du <b>nicht</b> – das bleibt aus."), w));
        Mock m;
        m.crumb = QStringLiteral("Einstellungen › Mein Fire TV › Entwickleroptionen");
        m.items = {QStringLiteral("ADB-Debugging"), QStringLiteral("Apps unbekannter Herkunft")};
        m.focus = 0;
        m.values = {{0, QStringLiteral("AN")}, {1, QStringLiteral("AUS")}};
        v->addWidget(picture(m, w));
    }));
    // 4 – connect & allow (live)
    connectPage_ = pages_->addWidget(page(pages_, [this](QWidget* w, QVBoxLayout* v) {
        v->addWidget(title(QStringLiteral("3 · DIESEN PC ZULASSEN"), w));
        connState_ = text(QStringLiteral("Suche den Stick …"), w);
        connState_->setStyleSheet(QStringLiteral("padding:10px 12px; border-radius:10px; background:rgba(255,255,255,0.06)"));
        v->addWidget(connState_);
        v->addWidget(text(QStringLiteral(
            "LG Cast verbindet sich jetzt mit dem Stick. Beim ersten Mal fragt der Fernseher:<ol>"
            "<li>Haken bei <b>„Von diesem Computer immer zulassen“</b> setzen (sonst fragt er jedes Mal).</li>"
            "<li><b>OK</b> wählen.</li></ol>"
            "Die Meldung bleibt nur ca. 30 Sekunden stehen – kam sie nicht oder war sie schon weg, einfach "
            "<b>Erneut prüfen</b>."), w));
        Mock m;
        m.crumb = QStringLiteral("Startbildschirm");
        m.items = {QStringLiteral(" "), QStringLiteral(" "), QStringLiteral(" ")};
        m.focus = -1;
        m.dialogTitle = QStringLiteral("USB-Debugging zulassen?");
        m.dialogText = QStringLiteral("Fingerabdruck des RSA-Schlüssels für den Computer:\n3A:9F:…:C2  (bei dir eine andere Zeichenfolge)");
        m.dialogCheck = QStringLiteral("Von diesem Computer immer zulassen");
        v->addWidget(picture(m, w));
        auto* again = new QPushButton(QStringLiteral("Erneut prüfen"), w);
        connect(again, &QPushButton::clicked, this, [this] {
            lastState_.clear();
            connState_->setText(QStringLiteral("Prüfe …"));
            ftv_->connectDevice();
        });
        auto* copy = new QPushButton(QStringLiteral("Befehl „sudo apt install adb“ kopieren"), w);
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
        v->addWidget(title(QStringLiteral("4 · SIMPLINK / HDMI-CEC (FREIWILLIG)"), w));
        cecState_ = text(QStringLiteral("Prüfe …"), w);
        cecState_->setStyleSheet(QStringLiteral("padding:10px 12px; border-radius:10px; background:rgba(255,255,255,0.06)"));
        v->addWidget(cecState_);
        v->addWidget(text(QStringLiteral(
            "Über HDMI-CEC sprechen Stick und Fernseher miteinander. Dann weiß LG Cast <b>welche Marke</b> der Fernseher "
            "hat und an <b>welchem HDMI-Eingang</b> der Stick steckt – das hilft bei der Zuordnung, auch bei Fernsehern ohne Netzwerk.<br><br>"
            "<b>Am Fernseher</b> (Name je nach Marke): LG <b>SIMPLINK</b> · Samsung <b>Anynet+</b> · Sony <b>Bravia Sync</b> · "
            "Philips <b>EasyLink</b> · Panasonic <b>VIERA Link</b>. Bei LG: Einstellungen › <b>Optionen</b> › SIMPLINK: <b>Ein</b>.<br>"
            "<b>Am Stick:</b> Einstellungen › Display &amp; Sounds › <b>HDMI-CEC-Gerätesteuerung</b>: AN (ist meist schon an)."), w));
        Mock m;
        m.crumb = QStringLiteral("Einstellungen › Display & Sounds");
        m.items = {QStringLiteral("Display"), QStringLiteral("Audio"), QStringLiteral("HDMI-CEC-Gerätesteuerung"),
                   QStringLiteral("Bildschirmschoner")};
        m.focus = 2;
        m.values = {{2, QStringLiteral("AN")}};
        v->addWidget(picture(m, w));
    }));
    // 6 – done
    pages_->addWidget(page(pages_, [](QWidget* w, QVBoxLayout* v) {
        v->addWidget(title(QStringLiteral("FERTIG"), w));
        v->addWidget(text(QStringLiteral(
            "Der Stick ist eingerichtet. LG Cast prüft jetzt im Hintergrund, an welchem Fernseher er steckt "
            "(zu sehen unter <i>Optionen › Geräte</i>).<br><br>"
            "<b>Fernbedienung:</b> Knopf <i>📺 Fire TV …</i> im Hauptfenster, im Tray-Menü oder der Reiter <i>Fire TV</i> "
            "am Handy. Im Fenster geht auch die Tastatur: Pfeile, Enter = OK, Esc = Zurück, Leertaste = Play/Pause.<br><br>"
            "Weitere Sticks? Einfach diese Schritte am anderen Stick wiederholen – <i>Optionen › Geräte › Neu suchen</i> findet alle."), w));
    }));

    auto* nav = new QHBoxLayout;
    back_ = new QPushButton(QStringLiteral("Zurück"), bg);
    next_ = new QPushButton(QStringLiteral("Weiter"), bg);
    next_->setObjectName(QStringLiteral("primary"));
    auto* close = new QPushButton(QStringLiteral("Schließen"), bg);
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
            connState_->setText(QStringLiteral("✅ <b>Verbunden mit %1</b> (%2) – weiter geht's.").arg(name.toHtmlEscaped(), ftv_->ip()));
            QTimer::singleShot(1500, this, [this] {
                if (pages_->currentIndex() == connectPage_) go(cecPage_);
            });
        } else if (st == QLatin1String("unauthorized")) {
            connState_->setText(QStringLiteral("👉 <b>%1</b> gefunden – bitte jetzt am Fernseher die Frage <b>„USB-Debugging zulassen?“</b> "
                                               "bestätigen (Haken + OK).").arg(name.toHtmlEscaped()));
        } else if (st == QLatin1String("nodebug")) {
            connState_->setText(QStringLiteral("⚠️ <b>%1</b> ist im Netz, lässt aber keine Steuerung zu – <b>ADB-Debugging</b> ist noch aus "
                                               "(Schritt 2). LG Cast prüft weiter.").arg(name.toHtmlEscaped()));
        } else if (st == QLatin1String("noadb")) {
            connState_->setText(QStringLiteral("⚠️ Am PC fehlt das Werkzeug <b>adb</b>. Im Terminal installieren: "
                                               "<code>sudo apt install adb</code> – danach <b>Erneut prüfen</b>."));
        } else {
            connState_->setText(QStringLiteral("🔎 Kein Fire TV im Netz gefunden – ist der Stick an und im selben WLAN wie der PC? "
                                               "LG Cast sucht weiter."));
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
    stepLabel_->setText(QStringLiteral("Schritt %1 von %2").arg(i + 1).arg(pages_->count()));
    back_->setEnabled(i > 0);
    next_->setText(i == pages_->count() - 1 ? QStringLiteral("Fertig") : i == cecPage_ ? QStringLiteral("Weiter (oder überspringen)")
                                                                                       : QStringLiteral("Weiter"));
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
            cecState_->setText(QStringLiteral("Erst den Stick verbinden (Schritt 3)."));
            return;
        }
        connect(ftv_, &FireTvClient::linksChanged, this, [this] {
            const QString c = FireTvClient::cecText(ftv_->ip());
            if (c.isEmpty()) cecState_->setText(QStringLiteral("Prüfe …"));
            else if (c.startsWith(QLatin1String("CEC aus")))
                cecState_->setText(QStringLiteral("○ Noch <b>aus</b> (%1). Ist es am Fernseher eingeschaltet, kann es bis zu einer Minute dauern, "
                                                  "bis der Stick es merkt. Du kannst diesen Schritt auch überspringen.").arg(c));
            else cecState_->setText(QStringLiteral("✅ <b>%1</b> – Stick und Fernseher sprechen miteinander.").arg(c));
        }, Qt::SingleShotConnection);
        ftv_->refreshCec();
    }
}
