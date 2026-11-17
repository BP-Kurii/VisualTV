// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include "vizconfig.hpp"

#include <QDialog>
#include <QImage>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QSlider;
class QSpinBox;
class VizRunner;

// Rounded, glowing preview screen.
class VizScreen : public QWidget {
    Q_OBJECT
public:
    explicit VizScreen(QWidget* parent = nullptr);
    void setImage(const QImage& img) { img_ = img; update(); }
    void setCaption(const QString& c) { caption_ = c; update(); }
    QSize sizeHint() const override { return {512, 288}; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QImage img_;
    QString caption_;
};

// Options window: enable/disable effects, mode, resolution, colours … with live preview.
class VizDialog : public QDialog {
    Q_OBJECT
public:
    VizDialog(QStringList audioFiles, QWidget* parent = nullptr);
    void setAudioFiles(const QStringList& files);

signals:
    void configChanged(const VizConfig& cfg);

protected:
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    void load();
    void commit();          // read widgets -> cfg_, save, emit
    void restartPreview();  // new effect / music
    QString selectedEffect() const;
    void updateFpsLimit();  // 1440p/4K: at most 30 fps; 3D: at most 1080p

    VizConfig cfg_;
    bool loading_ = false;
    QStringList audio_;
    VizRunner* runner_;
    VizScreen* screen_;
    QCheckBox* enabled_;
    QListWidget* list_;
    QLabel* desc_;
    QComboBox* mode_;
    QSpinBox* cycle_;
    QComboBox* res_;
    QLabel* resHint_;
    QComboBox* fps_;
    QComboBox* palette_;
    QSlider* sens_;
    QLabel* sensLabel_;
    QComboBox* quality_;
    QCheckBox* title_;
    QCheckBox* cover_;
    QCheckBox* karaoke_;
    QCheckBox* lyricsOnline_;
    QCheckBox* songInfoOnline_;
    QCheckBox* stereo_;
    QComboBox* stereoFormat_;
    QSlider* depth_;
    QLabel* depthLabel_;
    QWidget* stereoRow_;
    QComboBox* music_;
    QCheckBox* drops_;
    QWidget* dropBox_;
    QList<QCheckBox*> dropChecks_;
};
