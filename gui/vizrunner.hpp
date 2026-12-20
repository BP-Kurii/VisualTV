// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Renders a visualization locally (small resolution) for the options preview and for
// mirroring what the TV shows. Audio is decoded in real time (ffmpeg -re), not played.
#include "viz/analyzer.hpp"
#include "viz/engine.hpp"
#include "vizconfig.hpp"

#include <QElapsedTimer>
#include <sys/types.h>
#include <QImage>
#include <QObject>
#include <QTimer>
#include <atomic>
#include <memory>
#include <vector>

class QSocketNotifier;

class VizRunner : public QObject {
    Q_OBJECT
public:
    explicit VizRunner(QObject* parent = nullptr);
    ~VizRunner() override;

    // `forcePreset` non-empty: show exactly that effect (options preview).
    void configure(const VizConfig& cfg, const QColor& a1, const QColor& a2, QSize size, const QString& forcePreset = {});
    void updatePalette(const VizConfig& cfg, const QColor& a1, const QColor& a2);
    void setSensitivity(double s);
    // file empty = synthetic demo beat
    void start(const QString& file, double ss = 0);
    // Several files crossfaded like the TV stream. `seedKey` = first file of the TV stream (effect
    // choice), `startTime` = visualization time the runner starts at (TV stream: ss).
    void startSession(const QStringList& files, const QList<double>& durations, double crossfade, double ss,
                      const QString& seedKey, double startTime);
    // slideshow music video: the photos shown instead of an effect (empty = normal visualization)
    void setSlides(const QStringList& images, double interval, bool captions = false, bool placesOnline = false) {
        slides_ = images;
        slideInterval_ = interval;
        slideCaptions_ = captions;
        placesOnline_ = placesOnline;
    }
    void stop();
    void setPaused(bool p) { paused_ = p; }
    bool running() const { return pid_ > 0; }
    double position() const { return pos_; }
    QString file() const { return file_; }

signals:
    void frame(const QImage& img);

private:
    void rebuild();
    void tick();
    void readAudio();  // pulls decoded audio while less than ~3 s are buffered (back-pressure pacing)

    VizConfig cfg_;
    QColor a1_, a2_;
    QSize size_{480, 270};
    QString force_, file_;
    pid_t pid_ = -1;
    int fd_ = -1;
    QSocketNotifier* notifier_ = nullptr;
    QByteArray carry_;
    QTimer timer_;
    QElapsedTimer clock_;
    std::unique_ptr<visualtv::viz::Engine> engine_;
    visualtv::viz::PcmFeeder feeder_{2.0};  // same 2 s look-ahead as visualtv-viz
    visualtv::viz::Analysis an_;
    // the songs' structure maps (calm parts, build-ups, drops), computed in the background like on the TV
    struct PendingMap {
        std::atomic<bool> ready{false};
        std::shared_ptr<const visualtv::viz::SongMap> map;
        double start = 0, offset = 0;
    };
    std::vector<std::shared_ptr<PendingMap>> pendingMaps_;
    long long frames_ = 0;  // audio frames consumed ("now")
    double pos_ = 0, start_ = 0;
    bool paused_ = false;
    QStringList slides_;
    double slideInterval_ = 8;
    bool slideCaptions_ = false, placesOnline_ = false;
};
