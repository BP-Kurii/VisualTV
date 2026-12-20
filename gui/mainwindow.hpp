// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <QPointer>
#include <QImage>
#include <QJsonObject>
#include "icy.hpp"

#include <QMainWindow>
#include <memory>
#include <QStringList>
#include <atomic>
#include <functional>

class Controller;
class QProcess;
class Mpris;
class QCheckBox;
class QComboBox;
class QLabel;
class QSpinBox;
class QSystemTrayIcon;
class QMenu;
class QAction;
class GlowButton;
class FilmTimeline;
class VolumeDial;
class TvScreen;
class PlaylistView;
class VizDialog;
class VizRunner;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    void openPluginPanel(int index);  // main-window plugin controls (screenshots)
    bool applyPluginLists();  // true: the visualizations changed
    MainWindow(Controller* controller, bool startHidden);
    void handleRemote(const QJsonObject& msg);  // from a second "visualtv-gui" invocation
    void showAndRaise();
    void toggleVisible();
    void quitApp();
    void openVizDialog();
    void openRadioDialog();
    void openFireTv();
    void openFireTvSetup(int page = 0);
    class FireTvWizard* ftvWizard_ = nullptr;
    bool ftvWizardOffered_ = false;
    // the Fire TV button follows the selected TV (its stick, or hidden); selectStick: also switch the stick
    // (only when the TV selection or the links change – not on status updates, a manual choice stays)
    void updateFireTvForTv(bool selectStick = true);
    class QPushButton* ftvBtn_ = nullptr;
    class PluginBar* pluginBar_ = nullptr;
    class QTimer* pluginRestart_ = nullptr;
    QString ftvForTv_;         // stick IP for the selected TV ("" = none)
    void openOptions(int tab = -1);
    void onResumeOffer(int index, const QString& path, double position, double duration);

protected:
    void closeEvent(QCloseEvent* e) override;

private:
    template <typename F> void call(F f);
    void buildUi();
    void buildTray();
    void buildShortcuts();
    void connectMpris();
    void applyTheme();
    void loadSettings();
    void applySettings(const struct AppSettings& st);

    void onPlaylist(const QStringList& files, int current);
    void onNowPlaying(const QString& path, const QString& info, int kind, int mode, double duration);
    void pushVizConfig();
    QStringList audioFiles() const;
    void onStatus(const QString& state, double pos, double dur, int volume, bool muted);
    void onMessage(const QString& text, bool error);
    void startPreviews(const QString& path, int kind, double duration);

    void addFilesDialog();
    void addFolderDialog();
    void savePlaylist();
    void loadPlaylist();

    Controller* ctrl_;
    Mpris* mpris_ = nullptr;
    QSystemTrayIcon* tray_ = nullptr;
    QMenu* trayMenu_ = nullptr;
    QAction* actPlay_ = nullptr;
    bool startHidden_;
    bool quitting_ = false;
    int trayRetries_ = 0;

    QComboBox* tvBox_ = nullptr;
    QComboBox* themeBox_ = nullptr;
    QLabel* nowTitle_ = nullptr;
    QLabel* nowInfo_ = nullptr;
    // internet radio: the stream's current title (ICY), shown instead of the station name
    std::unique_ptr<visualtv::IcyWatcher> icy_;
    QString station_, icyPath_;
    void onStreamTitle(const QString& streamTitle);
    QLabel* statusLine_ = nullptr;
    QWidget* trackRow_ = nullptr;
    QComboBox* audioBox_ = nullptr;
    QComboBox* subBox_ = nullptr;
    TvScreen* tv_ = nullptr;
    FilmTimeline* timeline_ = nullptr;
    VolumeDial* volume_ = nullptr;
    GlowButton* playBtn_ = nullptr;
    GlowButton* repeatBtn_ = nullptr;
    PlaylistView* list_ = nullptr;

    QStringList files_;
    QString currentPath_;
    int currentKind_ = 1;
    QString state_;
    std::atomic<int> previewGen_{0};
    VizDialog* vizDialog_ = nullptr;
    VizRunner* mirror_ = nullptr;  // renders what the TV shows for audio visualizations
    bool vizPlaying_ = false;
    // the visualization stream currently on the TV (for re-syncing the mirror)
    QStringList vizFiles_;
    QList<double> vizDurs_;
    double vizXf_ = 0, vizSs_ = 0;
    QCheckBox* normalizeBox_ = nullptr;
    QCheckBox* seriesBox_ = nullptr;
    GlowButton* powerBtn_ = nullptr;
    GlowButton* groupBtn_ = nullptr;  // several TVs at once
    QLabel* groupLbl_ = nullptr;
    QStringList groupActive_, groupMissing_;
    void showGroupMenu();
    class PhoneRemote* phone_ = nullptr;
    bool tvOnline_ = false;
    void askPairCode(const QString& name, const QString& ip);
    class OptionsDialog* optionsDlg_ = nullptr;
    QCheckBox* nightBox_ = nullptr;
    QAction* actNight_ = nullptr;
    class RadioDialog* radioDlg_ = nullptr;
    QPointer<class QMessageBox> resumeBox_;
    void playPcSound();
    void mirrorScreen(int audio = -1);  // -1: as set in the options, 0 without, 1 with sound
    void stopAll();                     // stops DLNA playback and a Miracast session
    void startMiracast(bool withSound, bool fallbackToDlna);
    void mirrorViaDlna(bool withSound);
    void withScreenPermission(const std::function<void()>& then);
    QProcess* miracast_ = nullptr;
    // only when gmediarender is installed: this PC plays along as an extra player (for testing the sync)
    class GlowButton* pcBtn_ = nullptr;
    QProcess* pcRenderer_ = nullptr;
    void setPcRenderer(bool on);
    class PhoneAudio* phoneAudio_ = nullptr;
    class FireTvClient* ftv_ = nullptr;
    class FireTvDialog* ftvDlg_ = nullptr;
    void playPhoneSound();
    QTimer* phoneRetry_ = nullptr;
    bool phoneSuppressed_ = false;  // the user stopped the phone sound: no auto start until the phone pauses
    QByteArray miracastOut_;
};
