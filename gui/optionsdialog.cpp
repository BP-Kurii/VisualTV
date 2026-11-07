// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "optionsdialog.hpp"

#include "pluginui.hpp"
#include "appinfo.hpp"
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
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/autostart/lgcast-gui.desktop");
}

bool autostartEnabled() { return QFile::exists(autostartFile()); }

bool setAutostart(bool on) {
    const QString path = autostartFile();
    if (!on) return QFile::remove(path) || !QFile::exists(path);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    QTextStream ts(&f);
    ts << "[Desktop Entry]\nType=Application\nName=LG Cast\nComment=Medien auf den Fernseher streamen\n"
       << "Exec=" << QCoreApplication::applicationFilePath() << " --minimized\n"
       << "Icon=lgcast\nTerminal=false\nX-GNOME-Autostart-enabled=true\n";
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
// what lives in ~/.cache/lgcast, grouped for the cache tab
struct CacheGroup {
    QString title, desc;
    QStringList patterns;  // relative to the cache folder; trailing "/" = whole folder
};
const QList<CacheGroup>& cacheGroups() {
    static const QList<CacheGroup> g = {
        {QStringLiteral("Vorschaubilder"), QStringLiteral("Bilder für TV-Vorschau, Filmstreifen und Medientasten-Anzeige"), {"thumbs/"}},
        {QStringLiteral("Umgewandelte Bilder"), QStringLiteral("Fotos, die für den Fernseher in JPEG umgerechnet wurden"), {"*.jpg"}},
        {QStringLiteral("Songtexte"), QStringLiteral("von lrclib.net geladene Karaoke-Texte"), {"lyrics/"}},
        {QStringLiteral("Untertitel"), QStringLiteral("heruntergeladene Untertitel"), {"subs/"}},
        {QStringLiteral("Ortsnamen"), QStringLiteral("für Foto-Koordinaten nachgeschlagene Orte (OpenStreetMap)"), {"places.tsv"}},
        {QStringLiteral("Lautheitsmessungen"), QStringLiteral("für den Lautstärkeausgleich (werden bei Bedarf neu gemessen)"), {"loudness.tsv"}},
        {QStringLiteral("Protokolle"), QStringLiteral("ffmpeg- und HTTP-Protokoll (für die Fehlersuche)"), {"ffmpeg.log", "http.log"}},
        {QStringLiteral("Temporäres"), QStringLiteral("Hilfsdateien laufender Streams"), {"sublinks/", "text-*", "viz-*", "slides-*"}},
    };
    return g;
}
QStringList groupFiles(const CacheGroup& g) {
    const QDir root(QString::fromStdString(lgcast::cache_dir()));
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
    setWindowTitle(QStringLiteral("Optionen – LG Cast"));
    resize(900, 620);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* bg = new Backdrop(this);
    outer->addWidget(bg);
    auto* root = new QVBoxLayout(bg);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(12);
    auto* title = new QLabel(QStringLiteral("OPTIONEN"), bg);
    title->setObjectName(QStringLiteral("sectionTitle"));
    root->addWidget(title);

    tabs_ = new QTabWidget(bg);
    tabs_->setUsesScrollButtons(false);
    tabs_->addTab(buildPlayback(), QStringLiteral("Wiedergabe"));
    tabs_->addTab(buildVideo(), QStringLiteral("Video && Untertitel"));
    tabs_->addTab(buildViz(), QStringLiteral("Visualisierungen"));
    tabs_->addTab(buildNetwork(), QStringLiteral("Netzwerk"));
    tabs_->addTab(buildDevices(), QStringLiteral("Geräte"));
    tabs_->addTab(buildCache(), QStringLiteral("Cache"));
    tabs_->addTab(buildGeneral(), QStringLiteral("Allgemein"));
    plugins_ = new PluginsPage(tabs_);
    connect(plugins_, &PluginsPage::changed, this, &OptionsDialog::pluginsChanged);
    tabs_->addTab(plugins_, QStringLiteral("Plugins"));
    tabs_->addTab(buildAbout(), QStringLiteral("Über"));  // always the last tab – new tabs go before it
    root->addWidget(tabs_, 1);

    auto* bottom = new QHBoxLayout;
    bottom->addWidget(hint(QStringLiteral("Änderungen gelten sofort."), bg), 1);
    auto* close = new QPushButton(QStringLiteral("Schließen"), bg);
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
            vizSummary_->setText(QStringLiteral("%1 Effekte · %2p · %3 fps%4")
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
    interval_->setSpecialValueText(QStringLiteral("manuell"));
    f->addRow(QStringLiteral("Diashow-Intervall"), interval_);
    slideVideo_ = new QCheckBox(QStringLiteral("Diashow als Musikvideo – Schwenks, Übergänge im Takt, Drops"), w);
    slideVideo_->setToolTip(QStringLiteral("Startet man ein Bild, werden die folgenden Bilder der Playlist mit Hintergrundmusik\n"
                                           "zu einem Video: Ken-Burns-Schwenks, Bildwechsel auf dem Beat nach dem Intervall,\n"
                                           "Spezialübergang bei Drops. Auflösung, Titel und Drop-Effekte wie bei den Visualisierungen."));
    f->addRow(QString(), slideVideo_);
    slideMusic_ = new QComboBox(w);
    slideMusic_->addItems({QStringLiteral("Musik aus der Playlist"), QStringLiteral("Musik aus einem Ordner"), QStringLiteral("Ohne Musik")});
    slideDir_ = new QPushButton(w);
    auto* mrow = new QHBoxLayout;
    mrow->addWidget(slideMusic_, 1);
    mrow->addWidget(slideDir_, 1);
    f->addRow(QStringLiteral("Hintergrundmusik"), mrow);
    captions_ = new QCheckBox(QStringLiteral("Aufnahmedatum und Ort einblenden (aus den Foto-Daten)"), w);
    captions_->setToolTip(QStringLiteral("„12. Mai 2023 · Malcesine, Italien“ unten links – bei Einzelbildern und in der Diashow.\n"
                                         "Hochkant gespeicherte Handyfotos werden unabhängig davon immer richtig herum gezeigt."));
    f->addRow(QString(), captions_);
    placesOnline_ = new QCheckBox(QStringLiteral("Ortsnamen über OpenStreetMap nachschlagen (sendet die GPS-Position des Fotos)"), w);
    placesOnline_->setToolTip(QStringLiteral("Ohne: nur schon bekannte Orte. Ergebnisse werden gespeichert (Cache)."));
    f->addRow(QString(), placesOnline_);
    connect(captions_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    connect(placesOnline_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    connect(slideVideo_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    connect(slideMusic_, &QComboBox::currentIndexChanged, this, &OptionsDialog::commit);
    connect(slideDir_, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, QStringLiteral("Ordner mit Hintergrundmusik"), slideDirPath_);
        if (d.isEmpty()) return;
        slideDirPath_ = d;
        if (slideMusic_->currentIndex() != 1) slideMusic_->setCurrentIndex(1);  // commits
        else commit();
    });
    crossfade_ = new QSpinBox(w);
    crossfade_->setRange(0, 12);
    crossfade_->setSuffix(QStringLiteral(" s"));
    crossfade_->setSpecialValueText(QStringLiteral("aus"));
    crossfade_->setToolTip(QStringLiteral("Aufeinanderfolgende Musikdateien laufen als ein Stream und gehen ineinander über"));
    f->addRow(QStringLiteral("Überblenden (Musik)"), crossfade_);
    normalize_ = new QCheckBox(QStringLiteral("Lautstärkeausgleich – alle Lieder gleich laut (EBU R128, −16 LUFS)"), w);
    f->addRow(QString(), normalize_);
    series_ = new QCheckBox(QStringLiteral("Serienmodus – nächste Folge automatisch, Ton/Untertitel pro Staffel"), w);
    f->addRow(QString(), series_);
    resume_ = new QCheckBox(QStringLiteral("Weiterschauen – Position in Filmen merken und „Fortsetzen?“ fragen"), w);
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
    policy_->addItems({QStringLiteral("Automatisch (nur was der TV nicht kann)"), QStringLiteral("Immer umwandeln"),
                       QStringLiteral("Nie umwandeln")});
    f->addRow(QStringLiteral("Echtzeit-Encoding"), policy_);
    encoder_ = new QComboBox(w);
    encoder_->addItem(QStringLiteral("Automatisch"), "auto");
    encoder_->addItem(QStringLiteral("NVIDIA NVENC (Grafikkarte)"), "nvenc");
    encoder_->addItem(QStringLiteral("CPU (x264)"), "cpu");
    encoder_->setToolTip(QStringLiteral("Automatisch: NVENC, wenn ≥ 1,5 GB Grafikspeicher frei sind (nicht für 3D), sonst die CPU.\n"
                                        "Klappt NVENC nicht, wird automatisch auf die CPU zurückgeschaltet."));
    f->addRow(QStringLiteral("Video-Encoder"), encoder_);
    night_ = new QCheckBox(QStringLiteral("Nachtmodus – Dialoge lauter, Explosionen leiser"), w);
    f->addRow(QString(), night_);
    auto* subTitle = new QLabel(QStringLiteral("UNTERTITEL"), w);
    subTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(subTitle);
    subSize_ = new QComboBox(w);
    subSize_->addItems({QStringLiteral("Klein"), QStringLiteral("Mittel"), QStringLiteral("Groß"), QStringLiteral("Sehr groß")});
    f->addRow(QStringLiteral("Untertitel-Größe"), subSize_);
    subPos_ = new QComboBox(w);
    subPos_->addItems({QStringLiteral("Unten"), QStringLiteral("Etwas höher"), QStringLiteral("Höher")});
    f->addRow(QStringLiteral("Untertitel-Position"), subPos_);
    f->addRow(QString(), hint(QStringLiteral("Größe und Position gelten für einfache Untertitel (SRT/VTT);\n"
                                             "ASS-Untertitel behalten ihr eigenes Aussehen."), w, false));
    subAuto_ = new QCheckBox(QStringLiteral("Untertitel-Dateien neben dem Film (Film.de.srt …) automatisch einschalten"), w);
    f->addRow(QString(), subAuto_);
    if (lgcast::pc_sound_mute_supported()) {  // Windows: the PC keeps playing unless muted (Linux: separate output)
        auto* pcTitle = new QLabel(QStringLiteral("PC-TON"), w);
        pcTitle->setObjectName(QStringLiteral("sectionTitle"));
        f->addRow(pcTitle);
        pcMute_ = new QCheckBox(QStringLiteral("PC stumm schalten, solange der Fernseher den PC-Ton spielt"), w);
        pcMute_->setToolTip(QStringLiteral("Der Fernseher bekommt trotzdem den vollen Ton. Danach ist der PC-Ton wieder an."));
        f->addRow(QString(), pcMute_);
        connect(pcMute_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    }
    auto* scrTitle = new QLabel(QStringLiteral("BILDSCHIRM SPIEGELN"), w);
    scrTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(scrTitle);
    screenAudio_ = new QComboBox(w);
    screenAudio_->addItems({QStringLiteral("mit Ton (PC-Ton kommt aus dem Fernseher)"), QStringLiteral("ohne Ton (Ton bleibt am PC)")});
    f->addRow(QStringLiteral("Ton"), screenAudio_);
    mirrorMode_ = new QComboBox(w);
    mirrorMode_->addItems({QStringLiteral("Automatisch: Miracast, sonst DLNA"), QStringLiteral("Immer Miracast"), QStringLiteral("Immer DLNA")});
    f->addRow(QStringLiteral("Weg"), mirrorMode_);
    f->addRow(QString(), hint(QStringLiteral("Miracast (Wi-Fi Direct, braucht eine WLAN-Karte): ca. 1–1,5 s Verzögerung; der Fernseher fragt\n"
                                             "beim Verbinden evtl. nach – bitte bestätigen. DLNA (geht immer, auch per Kabel): ca. 7 s.\n"
                                             "Beim ersten Mal fragt der Desktop, welcher Bildschirm geteilt wird; die Freigabe wird gemerkt."), w, false));
    for (auto* c : {policy_, encoder_, subSize_, subPos_, screenAudio_, mirrorMode_}) connect(c, &QComboBox::currentIndexChanged, this, &OptionsDialog::commit);
    for (auto* c : {night_, subAuto_}) connect(c, &QCheckBox::toggled, this, &OptionsDialog::commit);
    return w;
}

// ----------------------------------------------------- visualizations ---

QWidget* OptionsDialog::buildViz() {
    QFormLayout* f;
    QWidget* w = page(this, f, QStringLiteral("Musik kann als Video mit animierter Visualisierung auf den Fernseher gehen "
                                              "(Effekte, Farben, Auflösung, 3D, Titel, Cover, Karaoke)."));
    vizEnabled_ = new QCheckBox(QStringLiteral("Musik mit Visualisierung abspielen"), w);
    f->addRow(QString(), vizEnabled_);
    vizSummary_ = new QLabel(w);
    f->addRow(QStringLiteral("Aktuell"), vizSummary_);
    auto* open = new QPushButton(QStringLiteral("✦  Effekte && Grafik einstellen …"), w);
    f->addRow(QString(), open);
    connect(open, &QPushButton::clicked, this, &OptionsDialog::openVizSettings);
    connect(vizEnabled_, &QCheckBox::toggled, this, [this](bool on) {
        VizConfig c = VizConfig::load();
        c.enabled = on;
        c.save();
        emit vizConfigChanged();
    });
    // live sources: look-ahead vs. delay
    auto* lookTitle = new QLabel(QStringLiteral("VORAUSSCHAU BEI LIVE-QUELLEN"), w);
    lookTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(lookTitle);
    f->addRow(QString(), hint(QStringLiteral(
        "Bei Dateien kennt LG Cast das ganze Lied vorab: ruhige Teile, Spannungsaufbau und Drops werden genau getroffen.\n"
        "Bei Radio, PC-Ton und Handy kommt die Musik erst beim Abspielen an – LG Cast kann nur so weit\n"
        "vorausschauen, wie es den Ton zurückhält. Mehr Vorausschau = Aufbau und Drops werden besser erkannt\n"
        "und sichtbar vorbereitet, aber Bild und Ton kommen um genau so viel später am Fernseher an.\n"
        "Beim Radio stört das nicht; bei PC-Ton und Handy reagieren Pause und Titelwechsel entsprechend später.\n"
        "0 s = so wenig wie möglich (intern ca. 0,6 s – sonst träfe nichts mehr den Beat)."), w, false));
    auto addLook = [&](const QString& label, int VizConfig::*field, const QString& tip) {
        auto* sb = new QSpinBox(w);
        sb->setRange(0, 30);
        sb->setSuffix(QStringLiteral(" s"));
        sb->setSpecialValueText(QStringLiteral("0 s (minimal)"));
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
    addLook(QStringLiteral("Internetradio"), &VizConfig::lookRadio,
            QStringLiteral("Standard 10 s – beim Radio merkt man die Verzögerung nur beim Senderwechsel"));
    addLook(QStringLiteral("PC-Ton"), &VizConfig::lookPc,
            QStringLiteral("Standard 3 s – mehr: Bild am PC und Ton am Fernseher laufen weiter auseinander"));
    addLook(QStringLiteral("Handy (Bluetooth)"), &VizConfig::lookPhone,
            QStringLiteral("Standard 3 s – mehr: Pause und Titelwechsel am Handy wirken später"));
    return w;
}

// ------------------------------------------------------------ network ---

QWidget* OptionsDialog::buildNetwork() {
    QFormLayout* f;
    QWidget* w = page(this, f, QStringLiteral("LG Cast stellt die Medien über einen kleinen HTTP-Server bereit, den der "
                                              "Fernseher abruft."));
    port_ = new QSpinBox(w);
    port_->setRange(1024, 65535);
    f->addRow(QStringLiteral("HTTP-Port"), port_);
    netInfo_ = hint(QString(), w, false);
    netInfo_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    f->addRow(QString(), netInfo_);
    auto update = [this] {
        netInfo_->setText(QStringLiteral("Wird nach einem Neustart von LG Cast wirksam.\n"
                                         "Bei aktiver Firewall muss der Port freigegeben sein, z. B.:  sudo ufw allow %1/tcp")
                              .arg(port_->value()));
    };
    connect(port_, &QSpinBox::valueChanged, this, [this, update] {
        update();
        updatePhoneInfo();
        commit();
    });
    update();
    auto* phoneTitle = new QLabel(QStringLiteral("HANDY-FERNBEDIENUNG"), w);
    phoneTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(phoneTitle);
    phone_ = new QCheckBox(QStringLiteral("Fernbedienung im Browser des Handys (Heimnetz, mit PIN)"), w);
    f->addRow(QString(), phone_);
    phoneInfo_ = new QLabel(w);
    phoneInfo_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    phoneInfo_->setTextFormat(Qt::RichText);
    f->addRow(QStringLiteral("Adresse"), phoneInfo_);
    phoneQr_ = new QLabel(w);
    phoneQr_->setToolTip(QStringLiteral("Mit der Handy-Kamera scannen: öffnet die Fernbedienung und meldet gleich mit der PIN an"));
    f->addRow(QStringLiteral("QR-Code"), phoneQr_);
    auto* newPin = new QPushButton(QStringLiteral("Neue PIN"), w);
    newPin->setToolTip(QStringLiteral("Bisher verbundene Handys müssen die neue PIN eingeben"));
    f->addRow(QString(), newPin);
    connect(newPin, &QPushButton::clicked, this, [this] {
        PhoneRemote::newPin();
        updatePhoneInfo();
    });
    connect(phone_, &QCheckBox::toggled, this, [this] {
        updatePhoneInfo();
        commit();
    });
    auto* btTitle = new QLabel(QStringLiteral("HANDY-TON (BLUETOOTH)"), w);
    btTitle->setObjectName(QStringLiteral("sectionTitle"));
    f->addRow(btTitle);
    phoneAudio_ = new QCheckBox(QStringLiteral("Handy-Ton empfangen – der PC wird zum Bluetooth-Lautsprecher"), w);
    phoneAudio_->setToolTip(QStringLiteral("Was das Handy über Bluetooth abspielt, geht an den Fernseher (mit Visualisierung);\n"
                                           "Handy und PC bleiben dabei stumm. Verzögerung wie beim PC-Ton (einige Sekunden)."));
    f->addRow(QString(), phoneAudio_);
    phoneAutoTv_ = new QCheckBox(QStringLiteral("Automatisch auf den Fernseher, sobald das Handy spielt"), w);
    f->addRow(QString(), phoneAutoTv_);
    auto* pairBtn = new QPushButton(QStringLiteral("Handy koppeln … (3 Minuten sichtbar)"), w);
    f->addRow(QString(), pairBtn);
    phonePaired_ = hint(QString(), w, false);
    f->addRow(QStringLiteral("Gekoppelt"), phonePaired_);
    connect(pairBtn, &QPushButton::clicked, this, &OptionsDialog::pairPhone);
    connect(phoneAudio_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    connect(phoneAutoTv_, &QCheckBox::toggled, this, &OptionsDialog::commit);
    f->addRow(QStringLiteral("Online-Dienste"),
              hint(QStringLiteral("Internetradio: Senderverzeichnis radio-browser.info\n"
                                  "Songtexte: lrclib.net (abschaltbar bei den Visualisierungen)"), w, false));
    return w;
}

void OptionsDialog::updatePhoneInfo() {
    if (!phone_->isChecked()) {
        phoneInfo_->setText(QStringLiteral("<span style='opacity:.6'>ausgeschaltet</span>"));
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
                        QStringLiteral("<br>PIN: <b style='font-size:15pt; letter-spacing:3px'>%1</b>"
                                       "<br><span style='opacity:.7'>QR-Code mit der Handy-Kamera scannen (verbindet gleich mit PIN) oder die Adresse im Handy-Browser öffnen – "
                                       "„Zum Startbildschirm hinzufügen“ macht eine App daraus.</span>")
                            .arg(PhoneRemote::pin()));
}

// ------------------------------------------------------------ devices ---

QWidget* OptionsDialog::buildDevices() {
    auto* w = new QWidget(this);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(18, 16, 18, 16);
    v->setSpacing(10);
    v->addWidget(hint(QStringLiteral("Fernseher und andere DLNA-Geräte im Heimnetz. LG Cast merkt sich pro Gerät, was es "
                                     "gelernt hat (z. B. dass es keine Auflösung über 1080p annimmt)."), w));
    devices_ = new QTreeWidget(w);
    devices_->setHeaderLabels({QStringLiteral("Gerät"), QStringLiteral("Adresse"), QStringLiteral("Steuerung"), QStringLiteral("Gelernt")});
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
                             : QStringLiteral("Formate laut %1:  %2\nDiese spielt der Fernseher direkt; alles andere wandelt LG Cast live um.")
                                   .arg(name, f.isEmpty() ? QStringLiteral("noch nicht abgefragt") : f));
    });
    auto* row = new QHBoxLayout;
    auto* scan = new QPushButton(QStringLiteral("Neu suchen"), w);
    scan->setToolTip(QStringLiteral("Sucht Fernseher und Fire TV Sticks – und erkennt, an welchem Fernseher jeder Stick steckt"));
    auto* ftvCheck = new QPushButton(QStringLiteral("Fire TV prüfen"), w);
    ftvCheck->setToolTip(QStringLiteral("Nur die Fire TV Sticks neu prüfen: am Bild erkennen, an welchem Fernseher sie stecken"));
    auto* use = new QPushButton(QStringLiteral("Verwenden"), w);
    auto* ftvSetup = new QPushButton(QStringLiteral("Fire TV einrichten …"), w);
    ftvSetup->setToolTip(QStringLiteral("Anleitung Schritt für Schritt: ADB-Debugging am Stick, PC zulassen, SIMPLINK"));
    connect(ftvSetup, &QPushButton::clicked, this, &OptionsDialog::fireTvSetup);
    auto* assign = new QPushButton(QStringLiteral("Stick zuordnen …"), w);
    assign->setToolTip(QStringLiteral("Von Hand festlegen, an welchem Fernseher der gewählte Fire TV Stick steckt – geht auch ohne ADB-Debugging"));
    assign->setVisible(false);
    auto* pair = new QPushButton(QStringLiteral("Koppeln …"), w);
    pair->setToolTip(QStringLiteral("Einmalig nötig für Ausschalten & Co.: der Fernseher zeigt einen Code, den man hier eingibt"));
    auto* unpair = new QPushButton(QStringLiteral("Kopplung aufheben"), w);
    auto* addIp = new QPushButton(QStringLiteral("IP-Gerät hinzufügen …"), w);
    addIp->setToolTip(QStringLiteral("Fernseher über seine IP-Adresse oder seinen Namen eintragen – wenn die Suche ihn nicht findet "
                                     "(anderes Subnetz, VPN, Firmen- oder Gästenetz)"));
    auto* removeIp = new QPushButton(QStringLiteral("IP-Eintrag entfernen"), w);
    removeIp->setVisible(false);
    auto* forget = new QPushButton(QStringLiteral("Gelerntes vergessen"), w);
    forget->setToolTip(QStringLiteral("z. B. nach einem Firmware-Update oder wenn ein anderer Fernseher denselben Namen hat"));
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
        const QString a = QInputDialog::getText(this, QStringLiteral("IP-Gerät hinzufügen"),
                                                QStringLiteral("IP-Adresse oder Name des Fernsehers, z. B. 10.20.3.41 oder tv-konferenz.firma.local\n"
                                                               "(steht meist im Netzwerk-Menü des Fernsehers):"),
                                                QLineEdit::Normal, {}, &ok).trimmed();
        if (!ok || a.isEmpty()) return;
        addPending_ = true;
        devFormats_->setText(QStringLiteral("Frage %1 direkt an …").arg(a));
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
        add(QStringLiteral("Automatisch (am Bild erkennen, braucht ADB)"), QString());
        m.addSeparator();
        QSettings s;
        s.beginGroup(QStringLiteral("devices"));
        for (const QString& n : s.childGroups()) add(QStringLiteral("an ") + n, n);
        s.endGroup();
        m.addSeparator();
        add(QStringLiteral("an einem Fernseher ohne Netzwerk"), QStringLiteral("-"));
        m.exec(assign->mapToGlobal(QPoint(0, assign->height())));
    };
    connect(assign, &QPushButton::clicked, this, assignMenu);
    connect(devices_, &QTreeWidget::itemDoubleClicked, this, [assignMenu](QTreeWidgetItem* it) {
        if (!it->data(0, Qt::UserRole + 2).toString().isEmpty()) assignMenu();
    });
    connect(ftvCheck, &QPushButton::clicked, this, [this] {
        devFormats_->setText(QStringLiteral("Prüfe Fire TV Sticks … (vergleicht die Bilder von Stick und Fernseher, ca. 10–20 s)"));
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
            QMessageBox::information(this, QStringLiteral("Koppeln"),
                                     QStringLiteral("Für dieses Gerät ist das Koppeln (noch) nicht umgesetzt oder nicht nötig."));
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
    if (error || text.contains(QStringLiteral("hinzugefügt"))) addPending_ = false;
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
        auto* it = new QTreeWidgetItem({QStringLiteral("Keine Geräte gefunden – Fernseher an? „Neu suchen“"), QString(), QString(), QString()});
        it->setFlags(Qt::NoItemFlags);
        devices_->addTopLevelItem(it);
    }
    for (int i = 0; i < names.size(); ++i) {
        const QString loc = locs.value(i), name = names[i];
        QStringList learned;
        if (int h = s.value(QStringLiteral("tvlimits/%1/maxVizHeight").arg(name), 0).toInt())
            learned << QStringLiteral("Visualisierung max. %1p").arg(h);
        const QString kind = s.value(QStringLiteral("devices/%1/kind").arg(name)).toString();
        const bool hasMac = !s.value(QStringLiteral("devices/%1/mac").arg(name)).toString().isEmpty();
        QString control = kind.isEmpty() ? QStringLiteral("–") : kind;
        if (kind == QLatin1String("LG NetCast"))
            control += s.value(QStringLiteral("devices/%1/code").arg(name)).toString().isEmpty() ? QStringLiteral(" · nicht gekoppelt")
                                                                                              : QStringLiteral(" · gekoppelt");
        else if (kind == QLatin1String("LG webOS") || kind == QLatin1String("Samsung"))
            control += QStringLiteral(" · noch nicht unterstützt");
        if (hasMac) control += QStringLiteral(" · WoL");
        if (!s.value(QStringLiteral("devices/%1/address").arg(name)).toString().isEmpty()) control += QStringLiteral(" · per IP");
        const QString ip = loc.isEmpty() ? s.value(QStringLiteral("devices/%1/ip").arg(name)).toString() : QUrl(loc).host();
        auto* it = new QTreeWidgetItem({(loc.isEmpty() ? QStringLiteral("○ ") : loc == devCurrent_ ? QStringLiteral("● ") : QStringLiteral("   ")) + name,
                                        ip + (loc.isEmpty() ? QStringLiteral(" (aus)") : QString()), control,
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
        const QString how = !FireTvClient::manualTv(ip).isEmpty() ? QStringLiteral("von Hand") : byCec ? QStringLiteral("per CEC vermutet") : QStringLiteral("am Bild erkannt");
        auto* it = new QTreeWidgetItem({QStringLiteral("└ 📺 ") + name, ip, QStringLiteral("Fire TV · ADB"),
                                        parent ? QStringLiteral("steckt hier (%1)").arg(how) + (extra.isEmpty() ? QString() : " · " + extra.join(" · "))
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
    auto* where = hint(QStringLiteral("Zwischenspeicher in %1 – alles davon kann gefahrlos gelöscht werden und wird bei Bedarf "
                                      "neu erzeugt.").arg(QString::fromStdString(lgcast::cache_dir())), w);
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
    auto* reload = new QPushButton(QStringLiteral("Aktualisieren"), w);
    auto* all = new QPushButton(QStringLiteral("Gesamten Cache leeren"), w);
    row->addWidget(reload);
    row->addStretch();
    row->addWidget(all);
    v->addLayout(row);
    connect(reload, &QPushButton::clicked, this, &OptionsDialog::refreshCache);
    connect(all, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, QStringLiteral("Cache leeren"),
                                  QStringLiteral("Alle Zwischenspeicher-Dateien löschen?\n(Gemerkte Positionen und Einstellungen bleiben.)")) !=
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
        auto* b = new QPushButton(QStringLiteral("Leeren"), cacheBox_);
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
        addRow(g.title, g.desc,
               QStringLiteral("%1 · %2").arg(humanSize(sum), files.size() == 1 ? QStringLiteral("1 Datei") : QStringLiteral("%1 Dateien").arg(files.size())),
               [g] {
            for (const QString& f : groupFiles(g)) QFile::remove(f);
        });
    }
    // remembered data in the settings
    addRow(QStringLiteral("Weiterschauen-Positionen"), QStringLiteral("gemerkte Stellen in Filmen"),
           [] { int n = settingsCount(QStringLiteral("resume")); return n == 1 ? QStringLiteral("1 Film") : QStringLiteral("%1 Filme").arg(n); }(), [] { QSettings().remove(QStringLiteral("resume")); });
    addRow(QStringLiteral("Ton/Untertitel pro Staffel"), QStringLiteral("Spurwahl des Serienmodus"),
           [] { int n = settingsCount(QStringLiteral("season")); return n == 1 ? QStringLiteral("1 Staffel") : QStringLiteral("%1 Staffeln").arg(n); }(), [] { QSettings().remove(QStringLiteral("season")); });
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
    auto* sub = new QLabel(QStringLiteral("Fotos, Videos, Musik als Visualisierung, Internetradio, Bildschirm und PC-Ton auf den Fernseher – "
                                          "über DLNA/UPnP, für Linux und Windows"), w);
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
    f->addRow(QStringLiteral("Version"), new QLabel(appinfo::version() + QStringLiteral("  (Qt %1, Plugin-Schnittstelle %2)")
                                                                              .arg(QString::fromLatin1(qVersion()))
                                                                              .arg(LGCAST_PLUGIN_API), w));
    f->addRow(QStringLiteral("Autor"), new QLabel(QStringLiteral("© 2026 ") + appinfo::author(), w));
    if (!appinfo::website().isEmpty())
        f->addRow(QStringLiteral("Webseite"), link(QStringLiteral("<a href='%1'>%1</a>").arg(appinfo::website())));
    f->addRow(QStringLiteral("Lizenz"), link(QStringLiteral("Apache License 2.0 – frei nutzbar, veränderbar und weitergebbar, ohne Gewähr; "
                                                            "Urheber- und NOTICE-Vermerk müssen in jeder Kopie und Abwandlung erhalten bleiben")));
    v->addLayout(f);

    auto* third = new QLabel(QStringLiteral("VERWENDETE FREMDSOFTWARE"), w);
    third->setObjectName(QStringLiteral("sectionTitle"));
    v->addWidget(third);
    auto* t = link(QStringLiteral(
        "<table cellspacing='0' cellpadding='3'>"
        "<tr><td><b><a href='https://www.qt.io'>Qt 6</a></b></td><td>LGPL v3 – Oberfläche, dynamisch eingebunden und austauschbar (Windows: Qt-DLLs liegen bei, Lizenztexte im Ordner <i>licenses</i>)</td></tr>"
        "<tr><td><b><a href='https://ffmpeg.org'>FFmpeg</a></b></td><td>LGPL/GPL – eigenständiges Programm, das aufgerufen und nicht eingebunden "
        "wird. Linux: Systempaket; das Windows-Paket legt ffmpeg.exe bei (Lizenztext im Ordner <i>licenses</i>)</td></tr>"
        "<tr><td><b><a href='https://developer.android.com/tools/releases/platform-tools'>adb</a></b></td><td>Apache 2.0 – nur für Fire TV, "
        "eigenständiges Programm (Windows-Paket legt es bei)</td></tr>"
        "<tr><td><b><a href='https://pipewire.org'>PipeWire</a></b></td><td>MIT – Bildschirm und Ton aufnehmen (Linux)</td></tr>"
        "<tr><td><b><a href='https://fukuchi.org/works/qrencode/'>libqrencode</a></b></td><td>LGPL 2.1 – QR-Code der Handy-Fernbedienung, "
        "optional, wird nur geladen, wenn vorhanden</td></tr>"
        "</table>"));
    v->addWidget(t);
    auto* note = new QLabel(QStringLiteral(
        "Plugins haben ihre eigenen Lizenzen (siehe Tab Plugins). Genannte Marken wie LG, Panasonic oder Fire TV gehören ihren "
        "Inhabern; dies ist kein Produkt dieser Hersteller."), w);
    note->setObjectName(QStringLiteral("dim"));
    note->setWordWrap(true);
    v->addWidget(note);
    v->addStretch();

    auto* row = new QHBoxLayout;
    auto* lic = new QPushButton(QStringLiteral("Lizenz …"), w);
    connect(lic, &QPushButton::clicked, this, [this] {
        QMessageBox box(this);
        box.setWindowTitle(QStringLiteral("Lizenz – ") + appinfo::name());
        box.setText(QStringLiteral("<b>%1</b><br>Copyright 2026 %2<br><br>"
                                   "Lizenziert unter der Apache License, Version 2.0. Die Software darf genutzt, verändert und "
                                   "weitergegeben werden – auch kommerziell –, solange der Urhebervermerk und die NOTICE-Datei "
                                   "erhalten bleiben und Änderungen gekennzeichnet werden. Ohne Gewähr.<br><br>"
                                   "Vollständiger Text: Datei <i>LICENSE</i> im Programmordner bzw. "
                                   "<a style='color:%3' href='https://www.apache.org/licenses/LICENSE-2.0'>apache.org/licenses/LICENSE-2.0</a>")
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
    f->addRow(QStringLiteral("Theme"), theme_);
    autostart_ = new QCheckBox(QStringLiteral("Beim Anmelden im Tray starten"), w);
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
        if (!setAutostart(on)) QMessageBox::warning(this, QStringLiteral("Autostart"), QStringLiteral("Autostart-Datei kann nicht geschrieben werden."));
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
    slideDir_->setText(slideDirPath_.isEmpty() ? QStringLiteral("Ordner wählen …") : QStringLiteral("📁 ") + QFileInfo(slideDirPath_).fileName());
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
        phonePaired_->setText(ph.isEmpty() ? QStringLiteral("noch kein Gerät") : ph.join(", "));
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
