// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Fire TV over ADB, off the GUI thread: commands are queued and run in order by one worker thread.
#include <QImage>
#include <QObject>
#include <QStringList>

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

class FireTvClient : public QObject {
    Q_OBJECT
public:
    explicit FireTvClient(QObject* parent = nullptr);
    ~FireTvClient() override;
    QString ip() const;
    QString name() const { return name_; }
    QList<QPair<QString, QString>> apps() const { return apps_; }  // package, name

    void connectDevice();  // saved IP, else search the LAN
    // all sticks in the LAN (remembered in the settings: firetv/list = "ip|name")
    void discoverAll();
    void select(const QString& ip);
    static QStringList knownSticks();  // "ip|name"
    // which TV is each stick plugged into? compares the stick's picture with each TV's screenshot
    // (TVs that can deliver one: LG NetCast, paired). Results: firetv/<ip>/tv, /maxH, /checked
    void detectLinks();
    void refreshCec();  // only the CEC state of the current stick (cheap: reads its log) → linksChanged
    static QString linkText(const QString& ip);
    static QString cecText(const QString& ip);  // "SIMPLINK an (LG), HDMI 3" / "CEC aus, HDMI 1" / "" (unknown)
    // manual assignment (works without ADB): TV name, "-" = TV without network, "" = automatic (picture)
    static void setManualTv(const QString& ip, const QString& tv);
    static QString manualTv(const QString& ip);
    // effective TV of a stick: manual choice, else the picture match; "-" = TV without network, "" = unknown
    static QString linkedTv(const QString& ip);  // "an [TV][LG]… (am Bild erkannt)" / "an einem Fernseher ohne Netzwerk …"
    void key(const QString& keycode);
    void text(const QString& s, bool thenEnter = false);
    void launch(const QString& package);
    void sleep();
    void wake();
    void screenshot();

signals:
    void status(const QString& state, const QString& name);  // "device", "unauthorized", "notfound", "noadb"
    void appsChanged();
    void screenshotReady(const QImage& img);
    void sticksChanged();
    void linksChanged();

private:
    void post(std::function<void()> job);
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> jobs_;
    bool quit_ = false, shotPending_ = false;
    std::thread th_;
    QString ip_, name_;
    QList<QPair<QString, QString>> apps_;
};
