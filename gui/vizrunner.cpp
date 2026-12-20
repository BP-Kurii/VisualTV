// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "vizrunner.hpp"
#include "viz/structure.hpp"

#include <thread>

#include "media.hpp"
#include "util.hpp"

#include <QSocketNotifier>
#include <algorithm>
#include <fcntl.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#endif

using namespace visualtv::viz;

namespace {
// Endless synthetic groove: kick on every beat (120 bpm), off-beat hi-hat, slow pad.
const std::string kDemoBeat =
    "aevalsrc='0.9*sin(2*PI*(45+90*exp(-30*mod(t,0.5)))*t)*exp(-7*mod(t,0.5))"
    "+0.12*(random(0)*2-1)*exp(-45*mod(t+0.25,0.5))"
    "+0.10*sin(2*PI*220*t)*(0.6+0.4*sin(2*PI*0.25*t))+0.08*sin(2*PI*330*t+sin(2*PI*0.5*t))"
    "|0.9*sin(2*PI*(45+90*exp(-30*mod(t,0.5)))*t)*exp(-7*mod(t,0.5))"
    "+0.12*(random(1)*2-1)*exp(-45*mod(t+0.25,0.5))"
    "+0.10*sin(2*PI*277*t)*(0.6+0.4*cos(2*PI*0.25*t))+0.08*sin(2*PI*330*t)':s=44100";

Rgb toRgb(const QColor& c) { return {float(c.red()), float(c.green()), float(c.blue())}; }
}  // namespace

VizRunner::VizRunner(QObject* parent) : QObject(parent) {
    timer_.setInterval(33);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, &VizRunner::tick);
}

VizRunner::~VizRunner() { stop(); }

void VizRunner::configure(const VizConfig& cfg, const QColor& a1, const QColor& a2, QSize size, const QString& forcePreset) {
    cfg_ = cfg;
    a1_ = a1;
    a2_ = a2;
    size_ = size;
    force_ = forcePreset;
    feeder_.set_sensitivity(float(cfg.sensitivity));
    rebuild();
}

void VizRunner::updatePalette(const VizConfig& cfg, const QColor& a1, const QColor& a2) {
    cfg_.palette = cfg.palette;
    a1_ = a1;
    a2_ = a2;
    if (engine_) engine_->set_palette(cfg.palette.toStdString(), toRgb(a1), toRgb(a2));
}

void VizRunner::setSensitivity(double s) {
    cfg_.sensitivity = s;
    feeder_.set_sensitivity(float(s));
}

void VizRunner::rebuild() {
    EngineSettings es;
    es.width = size_.width() & ~1;
    es.height = size_.height() & ~1;
    es.mode = force_.isEmpty() ? cfg_.mode.toStdString() : "fixed";
    es.preset = (force_.isEmpty() ? cfg_.preset : force_).toStdString();
    for (const auto& p : cfg_.pool) es.pool.push_back(p.toStdString());
    es.cycle_seconds = cfg_.cycleSeconds;
    es.palette = cfg_.palette.toStdString();
    es.accent1 = toRgb(a1_);
    es.accent2 = toRgb(a2_);
    es.seed = stable_hash(file_.toStdString());  // same as visualtv-viz --input <file>
    if (cfg_.drops)
        for (const auto& d : cfg_.dropStyles) es.drops.push_back(d.toStdString());
    es.show_title = cfg_.title;
    es.show_cover = cfg_.cover;
    es.karaoke = cfg_.karaoke;
    es.lyrics_online = cfg_.karaoke && cfg_.lyricsOnline;
    es.songinfo_online = cfg_.songInfoOnline;
    engine_ = std::make_unique<Engine>(es);
}

void VizRunner::start(const QString& file, double ss) { startSession({file}, {}, 0, ss, file, ss); }

void VizRunner::startSession(const QStringList& files, const QList<double>& durations, double crossfade, double ss,
                             const QString& seedKey, double startTime) {
    stop();
    file_ = seedKey;
    start_ = pos_ = startTime;
    paused_ = false;
    frames_ = 0;
    feeder_.reset();
    pendingMaps_.clear();
    carry_.clear();
    rebuild();  // seed and effect timeline restart like the TV stream does
    if (!slides_.isEmpty()) {  // slideshow: the same photos at the same position as on the TV
        std::vector<std::string> imgs;
        for (const auto& i : slides_) imgs.push_back(i.toStdString());
        engine_->set_slides(imgs, slideInterval_, startTime, slideCaptions_, placesOnline_);
    }
    if (!files.value(0).isEmpty() && files.value(0) != QLatin1String("silence")) {  // like the TV: title, cover, cover colours, lyrics per song
        std::vector<double> d(durations.begin(), durations.end());
        std::vector<double> st = (files.size() > 1 && d.size() == size_t(files.size()))
                                     ? visualtv::session_starts(d, crossfade, ss)
                                     : std::vector<double>{0.0};
        for (int i = 0; i < files.size() && size_t(i) < st.size(); ++i)
            if (visualtv::is_live_source(files[i].toStdString()))
                engine_->add_track(startTime, files[i].toStdString(), 0, visualtv::display_name(files[i].toStdString()));
            else {
                engine_->add_track(startTime + st[size_t(i)], files[i].toStdString(), i == 0 ? ss : 0.0);
                auto pm = std::make_shared<PendingMap>();
                pm->start = startTime + st[size_t(i)];
                pm->offset = i == 0 ? ss : 0.0;
                pendingMaps_.push_back(pm);
                std::thread([pm, path = files[i].toStdString()] {  // detached: a new start just drops the result
                    if (auto f = visualtv::viz::song_features(path))
                        pm->map = std::make_shared<const visualtv::viz::SongMap>(visualtv::viz::segment(*f, 0, true));
                    pm->ready = true;
                }).detach();
            }
    }
    // No -re: ffmpeg decodes as fast as we read, and we stop reading at ~3 s of buffer (pipe back-pressure).
    std::vector<std::string> args = {"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "fatal"};
    if (files.size() > 1 && durations.size() == files.size()) {
        std::vector<std::string> f;
        std::vector<double> d(durations.begin(), durations.end());
        for (const auto& x : files) f.push_back(x.toStdString());
        auto sa = visualtv::session_decoder_args(f, d, crossfade, ss);
        args.insert(args.end(), sa.begin(), sa.end());
        args.insert(args.end(), {"-map", "[mix]"});
    } else if (files.value(0).isEmpty()) {
        args.insert(args.end(), {"-f", "lavfi", "-i", kDemoBeat});
    } else if (files.value(0) == QLatin1String("silence")) {  // slideshow without music, like the TV stream
        args.insert(args.end(), {"-f", "lavfi", "-i", "anullsrc=r=44100:cl=stereo"});
    } else if (visualtv::is_live_source(files.value(0).toStdString())) {  // radio / PC sound: own live connection
        auto in = visualtv::live_input_args(files.value(0).toStdString());
        args.insert(args.end(), in.begin(), in.end());
    } else {
        if (ss > 0) args.insert(args.end(), {"-ss", std::to_string(ss)});
        args.insert(args.end(), {"-i", files.value(0).toStdString()});
    }
    args.insert(args.end(), {"-vn", "-f", "f32le", "-ac", "2", "-ar", "44100", "pipe:1"});
    pid_ = visualtv::spawn_reader(args, fd_, visualtv::cache_dir() + "/ffmpeg.log");
    if (pid_ <= 0) return;
#ifndef _WIN32
    fcntl(fd_, F_SETFL, fcntl(fd_, F_GETFL) | O_NONBLOCK);
    notifier_ = new QSocketNotifier(fd_, QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this, &VizRunner::readAudio);
#endif  // Windows: pipes can't be watched by QSocketNotifier – tick() polls readAudio() instead
    clock_.restart();
    timer_.start();
}

void VizRunner::readAudio() {
    if (fd_ < 0) return;
    const long long limit = feeder_.lookahead_frames() + 44100;  // look-ahead + 1 s reserve
    char buf[65536];
    while (feeder_.buffered() < limit) {
#ifdef _WIN32
        // read only what is there (a blocking read would freeze the window); broken pipe = end of the music
        DWORD avail = 0;
        long n = 0;
        if (!PeekNamedPipe(HANDLE(_get_osfhandle(fd_)), nullptr, 0, nullptr, &avail, nullptr)) n = 0;
        else if (avail == 0) return;
        else n = ::read(fd_, buf, unsigned(std::min<DWORD>(avail, sizeof buf)));
#else
        ssize_t n = ::read(fd_, buf, sizeof buf);
#endif
        if (n > 0) {
            carry_.append(buf, int(n));
            int frames = int(carry_.size() / 8);
            feeder_.append(reinterpret_cast<const float*>(carry_.constData()), size_t(frames));
            carry_.remove(0, frames * 8);
            continue;
        }
        if (n == 0) {  // end of the music: no more reading
            if (notifier_) notifier_->setEnabled(false);
            ::close(fd_);
            fd_ = -1;
        }
        return;  // EAGAIN: wait for the next notification
    }
    if (notifier_) notifier_->setEnabled(false);  // enough buffered – ffmpeg blocks until tick() consumed some
}

void VizRunner::stop() {
    timer_.stop();
    if (notifier_) {
        notifier_->setEnabled(false);
        notifier_->deleteLater();
        notifier_ = nullptr;
    }
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
    if (pid_ > 0) {
        visualtv::terminate_process(pid_);
        visualtv::wait_process(pid_);
    }
    pid_ = -1;
}

void VizRunner::tick() {
    if (!engine_) return;
    // real elapsed time (the timer can be late), so the picture stays in step with the music
    double dt = std::clamp(clock_.restart() / 1000.0, 0.005, 0.1);
    if (paused_) return;
    frames_ += (long long)(44100 * dt);
    pos_ += dt;
    for (auto it = pendingMaps_.begin(); it != pendingMaps_.end();) {
        if (!(*it)->ready) { ++it; continue; }
        if ((*it)->map) feeder_.add_song_map((*it)->start, (*it)->offset, (*it)->map);
        it = pendingMaps_.erase(it);
    }
    feeder_.step(frames_, dt, pos_, an_);
#ifdef _WIN32
    if (fd_ >= 0) readAudio();
#else
    if (notifier_ && fd_ >= 0 && !notifier_->isEnabled()) {
        notifier_->setEnabled(true);
        readAudio();
    }
#endif
    const Canvas& c = engine_->render(an_, pos_, dt);
    QImage img(reinterpret_cast<const uchar*>(c.px.data()), c.w, c.h, c.w * 4, QImage::Format_RGB32);
    emit frame(img.copy());
}
