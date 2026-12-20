// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Phone remote: a web page served by the media server (http://<pc>:<port>/), protected by a PIN.
// The HTTP threads only read a snapshot of the state and queue commands – they never block the GUI.
#include "http_server.hpp"

#include <QImage>
#include <QMutex>
#include <QObject>
#include <QStringList>

#include <map>

class Controller;

class PhoneRemote : public QObject {
    Q_OBJECT
public:
    PhoneRemote(Controller* ctrl, QObject* parent = nullptr);
    ~PhoneRemote() override;
    void setEnabled(bool on);
    void setPreview(const QImage& img);  // what the TV shows (thumbnail / visualization mirror)
    void setFireTv(const QString& name, const QVariantList& apps);  // "" = no Fire TV

    static QString pin();                // created on first use
    static QString newPin();
    static QStringList urls(int port);   // http://<ip>:<port>/ for every LAN address

signals:
    void vizChanged();       // effect changed on the phone: push config + restart the visualization
    void powerRequested();
    void screenRequested();
    void stopRequested();
    void fireTvCommand(const QString& kind, const QString& value);  // key / text / search / app  // mirror the PC screen (needs the GUI: first-time permission)

private:
    std::optional<visualtv::AppResponse> handle(const visualtv::AppRequest& rq);
    QByteArray stateJson();
    void command(const QByteArray& json);
    bool authorized(const visualtv::AppRequest& rq, int& status);

    Controller* ctrl_;
    QMutex mu_;
    // snapshot (written on the GUI thread, read by the HTTP threads)
    QString state_, title_, info_, tvName_;
    double pos_ = -1, dur_ = -1;
    int volume_ = -1, kind_ = -1, mode_ = -1;
    bool muted_ = false, tvOnline_ = false, canOff_ = false;
    QStringList files_;
    int current_ = -1;
    QImage preview_;
    QString ftvName_;
    QVariantList ftvApps_;
    QString pin_;
    std::map<std::string, std::pair<int, qint64>> failures_;  // ip → wrong PINs, first failure (ms)
};
