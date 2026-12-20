// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include "cast.hpp"

#include <QElapsedTimer>
#include <QHash>
#include <QPair>
#include <QObject>
#include <QStringList>
#include <atomic>
#include <memory>
#include <set>
#include <thread>
#include <vector>

class QTimer;

// Owns the TV connection, media server and playlist. Lives in a worker thread;
// the GUI calls its methods via queued invocations and listens to its signals.
class Controller : public QObject {
    Q_OBJECT
public:
    explicit Controller(QObject* parent = nullptr);
    ~Controller() override;

    void init(int port, const QString& savedLocation, const QString& savedName);
    void shutdown();

    void discover(bool quiet = false);  // quiet: background re-search while the TV is unreachable
    void selectDevice(const QString& location);
    // device entered by IP / host name (office, other subnet, VPN): asked directly, remembered, used right away
    void addManualDevice(const QString& address);
    void removeManualDevice(const QString& name);
    // several TVs: these devices (by name) play along with the main one, kept in sync; empty = only the main TV
    void setGroup(const QStringList& names);
    void resync();  // measure and align the group again now
    // this PC as an extra player (gmediarender started by the window, its description at `ip`, ports
    // `port`…`port`+5): wait for it, add it to the group, restart the current item so it plays along in sync
    void joinPcRenderer(const QString& ip, int port, const QString& name);
    void leavePcRenderer();

    void setFiles(const QStringList& files, bool playNow);
    void addFiles(const QStringList& files);
    void removeAt(int index);
    void clearList();
    void reorder(const QStringList& files);  // after drag & drop in the list

    void playIndex(int index);                   // asks "continue?" for a video with a stored position
    void playFrom(int index, double position);  // no question (answer of the resume prompt)
    void togglePause();
    void stopPlayback();
    void next();
    void prev();
    void seekTo(double seconds);
    void seekRelative(double delta);
    void setVolume(int v);
    void toggleMute();

    void setInterval(int seconds) { interval_ = seconds; }
    void setRepeat(bool on) { repeat_ = on; }
    void setPolicy(int policy);  // 0 auto, 1 always, 2 never
    void setVizArgs(const QStringList& args);  // empty = music without visualization
    void setCrossfade(double seconds) { crossfade_ = seconds; }  // 0 = off
    void setEncoder(const QString& e) { opts_.encoder = e.toStdString(); }  // auto | nvenc | cpu
    void setNormalize(bool on);  // loudness normalisation for music
    void setSeriesMode(bool on) { seriesMode_ = on; }
    void setNightMode(bool on);
    void setAppHandler(visualtv::AppHandler h) { server_.set_app_handler(std::move(h)); }  // phone remote
    int serverPort() const { return server_.port(); }
    void restartVisualization();  // new effect/settings: continue the running visualization in place
    void setResumeEnabled(bool on) { resumeOn_ = on; }
    // slideshow as a music video: on/off, music source (0 playlist, 1 folder, 2 none), visualization args
    void setSlideshow(bool video, int music, const QString& dir, const QStringList& vizArgs);
    void setScreenAudio(bool on) { opts_.screen_audio = on; }
    void setPhotoCaptions(bool on, bool placesOnline) {
        opts_.photo_captions = on;
        opts_.places_online = placesOnline;
    }
    void forgetLimits(const QString& deviceName);  // learned per-TV limits (options → devices)
    // --- remote control / power (see src/remote.hpp) ---
    void powerToggle();  // current device: switch off if reachable, else Wake-on-LAN
    // plugin filters changed: plan the running item again and restart it at its position
    void replanAtPosition();
    void pairStart(const QString& name, const QString& ip);
    void pairFinish(const QString& name, const QString& ip, const QString& code);
    void unpair(const QString& name, const QString& ip);  // films: compress dynamics, emphasise dialogue (restarts a running film in place)
    // plain subtitles: size 0–3, position 0–2; auto: external subtitle files are switched on by themselves
    void setSubtitleStyle(int size, int pos, bool autoExternal);  // next episode automatically, tracks per season
    // audio/subtitle choice for the current video (indices into the track lists, sub -1 = off)
    void setTracks(int audio, int subtitle);

signals:
    void devicesFound(const QStringList& names, const QStringList& locations, const QString& current);
    void deviceChanged(const QString& name, const QString& location);
    // the TVs playing along: found and in use / chosen but currently not reachable
    void groupChanged(const QStringList& active, const QStringList& missing);
    void pcRendererFailed();  // this PC's renderer did not come up
    void playlistChanged(const QStringList& files, int current);
    // kind: 0 image, 1 video, 2 audio · mode: visualtv::Mode (0 direct … 4 visualize)
    void nowPlaying(const QString& path, const QString& info, int kind, int mode, double duration);
    void status(const QString& state, double pos, double dur, int volume, bool muted);
    // track lists of the current video (empty for pictures/music)
    void tracksChanged(const QStringList& audio, int audioSel, const QStringList& subtitles, int subtitleSel);
    // a visualization stream started: files (several = crossfade session), their durations, overlap, start offset
    void vizSession(const QStringList& files, const QList<double>& durations, double crossfade, double ss);
    // time base of the running visualization (same "t" visualtv-viz renders with), for the GUI mirror
    void vizClock(double t);
    // photos of a slideshow music video (empty = a normal visualization) – sent before vizSession
    void slidesChanged(const QStringList& images, double interval, bool captions, bool placesOnline);
    void message(const QString& text, bool error);
    // what the current (or last known) device can do: kind e.g. "LG NetCast" ("" = no remote control)
    void remoteStatus(const QString& name, const QString& kind, bool paired, bool canOff, bool canWake, bool online);
    void pairCodeShown(const QString& name, const QString& ip);  // the TV shows a code now: ask the user
    // chapters of the current video (start seconds + names); empty = none
    void chaptersChanged(const QList<double>& starts, const QStringList& titles);
    // a video with a remembered position was started: the GUI asks and answers with playFrom()
    void resumeOffer(int index, const QString& path, double position, double duration);

private:
    void tick();
    void playAt(int index, double offset, bool askResume = false);  // offset: start position inside that file
    void rememberPosition(double pos, double dur, bool final);       // Weiterschauen
    void startCurrent(double offset);
    bool inSession() const { return sessFiles_.size() > 1; }
    void clearSession();
    bool isCurrentUri(const std::string& uri) const;
    void setDevice(const visualtv::DeviceInfo& d);
    void updateRemote(bool online);  // detect/remember the remote kind + MAC, emit remoteStatus
    void waitForWake(int attemptsLeft);
    QElapsedTimer offlineSearch_;
    bool online_ = false;
    bool hasNext() const;
    bool queueNextEpisode();  // series mode: puts the next episode behind the current entry
    bool seriesMode_ = true;
    bool autoSubs_ = true;
    bool resumeOn_ = true;
    bool slideVideo_ = true;
    int slideMusic_ = 0;
    QString slideMusicDir_;
    std::vector<std::string> slideArgs_;
    int slideRunEnd_ = -1;  // playlist index of the last photo of the running slideshow
    bool buildSlideshow(int index);
    void advance();
    void emitPlaylist();

    std::unique_ptr<visualtv::Renderer> tv_;
    // --- several TVs ---
    std::vector<visualtv::DeviceInfo> found_;              // last discovery
    QStringList groupNames_;                             // chosen extra TVs (names survive port changes)
    std::vector<std::unique_ptr<visualtv::Renderer>> extra_;  // the reachable ones among them
    visualtv::DeviceCaps mainCaps_;                        // formats of the main TV (opts_.caps = common subset)
    void refreshGroup();                                 // resolve groupNames_ → extra_, recompute opts_.caps
    template <class Fn> void forExtras(Fn fn);           // the same command on every extra TV playing along, in parallel
    std::set<std::string> joined_;                       // locations of the extra TVs that play the current item
    std::thread syncThread_;
    std::atomic<bool> syncCancel_{false}, syncRunning_{false};
    bool syncDone_ = true;
    int playingTicks_ = 0;
    void startSync();
    void stopSync();
    visualtv::HttpServer server_;
    std::string host_;
    QString savedName_;
    QTimer* timer_ = nullptr;

    QStringList files_;
    int cur_ = -1;
    visualtv::Plan plan_;
    bool active_ = false, started_ = false, slidePaused_ = false;
    double offset_ = 0, lastPos_ = -1;
    QElapsedTimer since_, slide_;
    QString pcName_;  // this PC's renderer while it plays along (not saved in the group)
    std::map<std::string, long> fetchBase_;  // TV IP → media requests before the current item (did it fetch?)
    bool fetchChecked_ = true;
    int interval_ = 8;
    bool repeat_ = false;
    int failStreak_ = 0;
    visualtv::PlanOptions opts_;
    QString lastState_;
    QHash<QString, QPair<int, int>> trackChoice_;  // per file: audio, subtitle
    double resumeSaved_ = -1;                       // last stored position of the current video
    double pendingSeek_ = 0;                        // direct play: seek once the TV has started
    std::string currentUrl_;                        // stream URL handed to the TV (compared with its TrackURI)
    double streamPos_ = -1;                         // TV position inside the current stream
    double stallRel_ = -1;                          // end-of-track safety net: position stuck near the end
    QElapsedTimer stallTimer_;
    // crossfade session (several audio files in one stream)
    double crossfade_ = 0;
    QStringList sessFiles_;
    QList<double> sessDurs_;
    std::vector<double> sessStarts_;
    double sessSs_ = 0;
    int sessTrack_ = 0;
    int maxVizHeight_ = 0;                          // learned per TV: highest accepted visualization height (0 = unknown)
    bool clampVizArgs(std::vector<std::string>& args) const;  // true if the resolution was reduced
};
