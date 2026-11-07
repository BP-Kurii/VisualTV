// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Step-by-step setup for Fire TV control: developer options, ADB debugging, allow this PC, SIMPLINK/CEC.
// The connect and CEC steps check live and move on by themselves.
#include <QDialog>
#include <QTimer>

class FireTvClient;
class QLabel;
class QPushButton;
class QStackedWidget;

class FireTvWizard : public QDialog {
    Q_OBJECT
public:
    FireTvWizard(FireTvClient* client, QWidget* parent = nullptr);
    void setPage(int page) { go(page); }

signals:
    void finishedSetup();  // stick connected – the caller may run the TV detection

protected:
    void showEvent(QShowEvent* e) override;

private:
    void go(int page);
    void check();  // live check on the connect / CEC pages
    FireTvClient* ftv_;
    QStackedWidget* pages_;
    QLabel* stepLabel_;
    QPushButton *back_, *next_;
    QLabel *connState_, *cecState_;
    QTimer poll_;
    int connectPage_ = 0, cecPage_ = 0;
    QString lastState_;
};
