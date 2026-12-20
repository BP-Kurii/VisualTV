// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// visualtv-gui – tray application to stream pictures, videos and music to an LG TV.
//
//   visualtv-gui                 open the window (or bring the running instance to front)
//   visualtv-gui --minimized     start in the tray only (autostart)
//   visualtv-gui --play FILES    replace the playlist and play (file manager "Auf LG wiedergeben")
//   visualtv-gui --add FILES     append to the playlist
//   visualtv-gui --next | --prev | --toggle | --stop   control the running instance
#include "controller.hpp"
#include "mainwindow.hpp"
#include "plugins.hpp"
#include "util.hpp"
#include "i18n.hpp"
#include "plugins.hpp"
#include "ffmpegsetup.hpp"
#include "media.hpp"
#include "settings.hpp"
#include "widgets.hpp"

#include <QApplication>
#include <QMouseEvent>
#include <cstdlib>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <clocale>
#include <unistd.h>

int main(int argc, char** argv) {
    visualtv::use_tools_dir();  // VisualTV's own ffmpeg (set up from the GUI) comes first
    visualtv::i18n::init();      // language: configured / system (language/<code>.json)
    visualtv::plugins::all();    // load plugins (and their translations) once, before threads start
    QApplication app(argc, argv);
    // Qt applies the user's locale (e.g. de_DE: "0,5"). Numbers handed to ffmpeg or parsed
    // from ffprobe/UPnP must use '.', so keep LC_NUMERIC at "C".
    setlocale(LC_NUMERIC, "C");
    visualtv::migrate_old_name();  // the app was "LG Cast": take over its folders before QSettings opens them
    QApplication::setApplicationName(QStringLiteral("visualtv-gui"));
    QApplication::setOrganizationName(QStringLiteral("visualtv"));
#ifdef _WIN32
    {  // the old settings in the registry (HKCU\\Software\\lgcast\\lgcast-gui)
        QSettings now, before(QStringLiteral("lgcast"), QStringLiteral("lgcast-gui"));
        if (now.allKeys().isEmpty() && !before.allKeys().isEmpty()) {
            for (const QString& k : before.allKeys()) now.setValue(k, before.value(k));
            before.clear();
        }
    }
#endif
    QApplication::setApplicationDisplayName(QStringLiteral("VisualTV"));
    QApplication::setDesktopFileName(QStringLiteral("visualtv-gui"));
    QApplication::setQuitOnLastWindowClosed(false);

    bool minimized = false;
    QString action = QStringLiteral("show");
    QJsonArray files;
    const QStringList args = app.arguments();
    for (int i = 1; i < args.size(); ++i) {
        const QString& a = args[i];
        if (a == QLatin1String("--minimized")) minimized = true;
        else if (a == QLatin1String("--restarted")) continue;
        else if (a == QLatin1String("--play")) action = QStringLiteral("play");
        else if (a == QLatin1String("--add")) action = QStringLiteral("add");
        else if (a == QLatin1String("--next")) action = QStringLiteral("next");
        else if (a == QLatin1String("--prev")) action = QStringLiteral("prev");
        else if (a == QLatin1String("--toggle")) action = QStringLiteral("toggle");
        else if (a == QLatin1String("--stop")) action = QStringLiteral("stop");
        else if (a == QLatin1String("--mirror")) action = QStringLiteral("mirror");  // screen mirroring (Miracast/DLNA)
        else {
            if (visualtv::is_live_source(a.toStdString())) {  // radio URL / pulse:default
                files.append(a);
                continue;
            }
            QString path = a.startsWith(QLatin1String("file://")) ? QUrl(a).toLocalFile() : a;
            files.append(QFileInfo(path).absoluteFilePath());
        }
    }
    if (!files.isEmpty() && action == QLatin1String("show")) action = QStringLiteral("play");
    QJsonObject msg{{"action", action}, {"files", files}};

    // Already running? Hand the request over and exit.
    // VISUALTV_INSTANCE lets a development build run next to the installed app
#ifdef _WIN32
    const QString user = qEnvironmentVariable("USERNAME");  // local pipe names are per machine on Windows
#else
    const QString user = QString::number(getuid());
#endif
    const QString sockName = QStringLiteral("visualtv-gui-%1%2").arg(user, qEnvironmentVariable("VISUALTV_INSTANCE"));
    if (args.contains(QStringLiteral("--restarted")))  // restart (e.g. new language): let the old instance finish first
        for (int i = 0; i < 40; ++i) {
            QLocalSocket old;
            old.connectToServer(sockName);
            if (!old.waitForConnected(150)) break;
            old.disconnectFromServer();
            QThread::msleep(150);
        }
    {
        QLocalSocket probe;
        probe.connectToServer(sockName);
        if (probe.waitForConnected(400)) {
            if (minimized) return 0;  // autostart while already running: nothing to do
            probe.write(QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n');
            probe.waitForBytesWritten(1000);
            probe.disconnectFromServer();
            return 0;
        }
    }
    QLocalServer::removeServer(sockName);
    QLocalServer server;
    server.listen(sockName);

    // Controller runs in its own thread: network calls to the TV never block the UI.
    QThread worker;
    auto* controller = new Controller;
    controller->moveToThread(&worker);
    QObject::connect(&worker, &QThread::finished, controller, &QObject::deleteLater);
    worker.start();

    MainWindow window(controller, minimized && files.isEmpty());
    if (qEnvironmentVariable("VISUALTV_SCREENSHOT").isEmpty() || qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("ffmpeg"))
        ffmpegsetup::checkAtStart(&window);  // FFmpeg missing: explain and offer to set it up

    QSettings s;
    QString loc = s.value("device/location").toString(), name = s.value("device/name").toString();
    const int port = AppSettings::load().httpPort;
    QMetaObject::invokeMethod(controller, [controller, loc, name, port] { controller->init(port, loc, name); }, Qt::QueuedConnection);
    if (action != QLatin1String("show")) window.handleRemote(msg);

    QObject::connect(&server, &QLocalServer::newConnection, &window, [&server, &window] {
        while (QLocalSocket* c = server.nextPendingConnection()) {
            QObject::connect(c, &QLocalSocket::readyRead, &window, [c, &window] {
                while (c->canReadLine()) {
                    auto doc = QJsonDocument::fromJson(c->readLine());
                    if (doc.isObject()) window.handleRemote(doc.object());
                }
            });
            QObject::connect(c, &QLocalSocket::disconnected, c, &QObject::deleteLater);
        }
    });

    // Developer aid: VISUALTV_SCREENSHOT=/path.png renders the window after a few seconds and quits.
    if (qEnvironmentVariableIsSet("VISUALTV_SCREENSHOT")) {
        window.show();
        if (qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("viz")) window.openVizDialog();
        if (qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("radio")) window.openRadioDialog();
        if (qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("firetv")) window.openFireTv();
        if (qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("firetvsetup"))
            window.openFireTvSetup(qEnvironmentVariableIntValue("VISUALTV_SCREENSHOT_TAB"));
        if (qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("options"))
            window.openOptions(qEnvironmentVariableIntValue("VISUALTV_SCREENSHOT_TAB"));
        if (qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("chapters")) {  // film strip alone
            auto* tl = new FilmTimeline;
            tl->resize(700, tl->sizeHint().height());
            tl->setChapters({0, 312, 845, 1335, 1424}, {"Prolog", "Der Auftrag", "Verfolgungsjagd", "Abspann", "Epilog"});
            tl->setTimes(1000, 1450);
            tl->show();
            const double hx = 8 + (700 - 16) * 845.0 / 1450 + 4;  // 4 px next to a chapter mark: snaps
            QMouseEvent mv(QEvent::MouseMove, QPointF(hx, 100), QPointF(hx, 100), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(tl, &mv);
            QTimer::singleShot(800, tl, [tl] {
                tl->grab().save(qEnvironmentVariable("VISUALTV_SCREENSHOT"));
                std::_Exit(0);
            });
        }
        if (qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("ffmpegsetup"))  // licence dialog of the set-up
            QTimer::singleShot(800, &window, [&window] { ffmpegsetup::runSetup(&window); });
        if (qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("plugintoggle"))  // switch a plugin off at runtime
            QTimer::singleShot(1200, &window, [&window] {
                visualtv::plugins::set_enabled(qEnvironmentVariable("VISUALTV_SCREENSHOT_PLUGIN").toStdString(), false);
                window.applyPluginLists();
            });
        if (qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("pluginpanel"))
            QTimer::singleShot(1200, &window, [&window] { window.openPluginPanel(qEnvironmentVariableIntValue("VISUALTV_SCREENSHOT_TAB")); });
        if (qEnvironmentVariable("VISUALTV_SCREENSHOT_WHAT") == QLatin1String("resume"))
            window.onResumeOffer(0, QStringLiteral("/media/filme/Testfilm (2024).mkv"), 3733, 7080);
        QTimer::singleShot(qEnvironmentVariableIntValue("VISUALTV_SCREENSHOT_DELAY") > 0
                               ? qEnvironmentVariableIntValue("VISUALTV_SCREENSHOT_DELAY") : 5000,
                           &window, [&window] {
                               QWidget* target = QApplication::activeModalWidget() ? QApplication::activeModalWidget() : &window;
                               for (QWidget* w : QApplication::topLevelWidgets())
                                   if (w != &window && w->isVisible() && w->inherits("QDialog")) target = w;
                               if (QApplication::activePopupWidget()) target = QApplication::activePopupWidget();
                               target->grab().save(qEnvironmentVariable("VISUALTV_SCREENSHOT"));
                               window.quitApp();
                           });
    }

    int rc = app.exec();
    worker.quit();
    worker.wait(3000);
    return rc;
}
