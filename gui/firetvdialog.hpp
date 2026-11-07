// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <QDialog>
#include <QTimer>

class FireTvClient;
class QGridLayout;
class QLabel;
class QLineEdit;
class QCheckBox;
class QWidget;

// Remote control window for the Fire TV stick (ADB): live preview, D-pad, media keys, apps, text input.
// Keyboard: arrows, Enter = OK, Esc/Backspace = back, Space = play/pause, H = home, M = menu.
class FireTvDialog : public QDialog {
    Q_OBJECT
public:
    FireTvDialog(FireTvClient* client, QWidget* parent = nullptr);

signals:
    void setupRequested(bool automatic);  // open the setup wizard (automatic: no usable stick found)

protected:
    void keyPressEvent(QKeyEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;

private:
    void rebuildApps();
    FireTvClient* ftv_;
    QLabel* preview_;
    QLabel* status_;
    QLabel* link_;
    class QComboBox* sticks_;
    void refreshSticks();
    QLineEdit* text_;
    QCheckBox* live_;
    QWidget* appsBox_;
    QGridLayout* appsGrid_;
    QTimer shots_;
};
