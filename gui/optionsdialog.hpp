// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include "settings.hpp"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QSpinBox;
class QTabWidget;
class QTreeWidget;
class QPushButton;
class QGridLayout;
class PluginsPage;

// Options window: all settings in tabs (playback, video & subtitles, visualizations, network,
// devices, cache, general). Changes take effect immediately via SettingsHub.
class OptionsDialog : public QDialog {
    Q_OBJECT
public:
    enum Tab { Playback, Video, Visualizations, Network, Devices, Cache, General, Plugins, About };  // About stays last
    explicit OptionsDialog(QWidget* parent = nullptr);
    void showTab(int tab);
    void setDevices(const QStringList& names, const QStringList& locations, const QString& current);
    void refreshDevicesView() { refreshDevices(); }
    void deviceMessage(const QString& text, bool error);  // feedback while an IP device is being added

signals:
    void openVizSettings();
    void vizConfigChanged();
    void rediscover();
    void selectDevice(const QString& location);
    void addManualDevice(const QString& address);  // IP / host name, asked directly
    void removeManualDevice(const QString& name);
    void forgetDevice(const QString& name);  // learned limits of that TV
    void pairDevice(const QString& name, const QString& ip);
    void unpairDevice(const QString& name, const QString& ip);
    void pairPhone();  // Bluetooth: make the PC visible for phones for 3 minutes
    void checkFireTv();
    void fireTvAssigned();
    void pluginsChanged(bool restartPlayback);  // a plugin (part) was switched or a plugin setting changed
    void fireTvSetup();  // open the Fire TV setup wizard  // a stick was assigned to a TV by hand  // find Fire TV sticks and detect which TV each one is plugged into

private:
    QWidget* buildPlayback();
    QWidget* buildVideo();
    QWidget* buildViz();
    QWidget* buildNetwork();
    QWidget* buildDevices();
    QWidget* buildCache();
    QWidget* buildGeneral();
    QWidget* buildAbout();
    void refresh(const AppSettings& s);  // settings → widgets
    void commit();                       // widgets → settings
    void refreshDevices();
    void refreshCache();

    bool loading_ = false;
    QTabWidget* tabs_;
    // playback
    QSpinBox* interval_;
    QSpinBox* crossfade_;
    QCheckBox* normalize_;
    QCheckBox* series_;
    QCheckBox* resume_;
    QCheckBox* slideVideo_;
    QComboBox* slideMusic_;
    QPushButton* slideDir_;
    QCheckBox* captions_;
    QCheckBox* placesOnline_;
    QString slideDirPath_;
    // video
    QComboBox* policy_;
    QComboBox* encoder_;
    QCheckBox* night_;
    QComboBox* subSize_;
    QComboBox* subPos_;
    QCheckBox* subAuto_;
    QComboBox* screenAudio_;
    QCheckBox* pcMute_ = nullptr;  // Windows only
    QComboBox* mirrorMode_;
    // visualizations
    QCheckBox* vizEnabled_;
    QLabel* vizSummary_;
    // network
    QSpinBox* port_;
    QLabel* netInfo_;
    QCheckBox* phone_;
    QCheckBox* phoneAudio_;
    QCheckBox* phoneAutoTv_;
    QLabel* phonePaired_;
    QLabel* phoneInfo_;
    QLabel* phoneQr_;
    void updatePhoneInfo();
    // devices
    QTreeWidget* devices_;
    QLabel* devFormats_;
    QStringList devNames_, devLocs_;
    QString devCurrent_;
    // cache
    QGridLayout* cacheGrid_;
    QWidget* cacheBox_;
    // general
    QComboBox* theme_;
    QCheckBox* autostart_;
    PluginsPage* plugins_ = nullptr;
public:
    void refreshPlugins();
private:
    bool addPending_ = false;
};

// Autostart entry (~/.config/autostart/visualtv-gui.desktop)
bool autostartEnabled();
bool setAutostart(bool on);
