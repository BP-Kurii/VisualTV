// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// visualtv-viz – renders a beat-reactive music visualization for an audio file and
// streams it (with the music) as H.264/AAC MPEG-TS to stdout, ready for the TV.
//
//   visualtv-viz --input song.mp3 [--input next.mp3 … --crossfade 6 [--durations 241.5,198.2,…]]
//              [--ss 0] [--width 1280 --height 720 --fps 30]
//              [--mode fixed|random|cycle] [--preset tunnel] [--pool tunnel,plasma] [--cycle 30]
//              [--palette theme|rainbow|fire|ice|neon|sunset|…|random]  (all: see palette_names()) [--accent ff2bd6 --accent2 00e5ff]
//              [--sensitivity 1.0] [--quality fast|balanced|high] [--encoder auto|nvenc|igpu|cpu]
//              [--ramp 10]                        soft start: seconds at lower quality (x264, 0 = off)
//              [--title] [--cover] [--karaoke]   animated title, album cover, synced .lrc lyrics
//              [--palette cover]                  colours from the album cover
//              [--raw]            raw BGRA frames instead of MPEG-TS (debugging)
//              [--bench SECONDS]  render only, print frames per second
//              [--output FILE]    write to FILE instead of stdout
//              [--duration SEC]   stop after SEC seconds
//              [--stereo off|tab|sbs] [--depth 0.6]   3D (top-and-bottom / side-by-side)
//              [--seed N]         effect choice seed (default: hash of the input path)
//              [--drops darkflash,switch,shockwave,palette,desaturate,strobe]   stage drops
//              [--slides liste.txt] [--slide-seconds 8]   photo slideshow as a music video (--input silence: no music)
//              [--name "Station"]   display name for live sources (http(s) URL or pulse:default)
//              [--gains -3.2,1.5,…]  loudness gain in dB per input
//              [--analyze]        print the audio analysis per frame (calibration)
//              [--structure]      print the song structure (calm parts, build-ups, drops, accents) and exit
//              [--lookahead-radio 10] [--lookahead-pc 3] [--lookahead-phone 3]   live sources: seconds of look-ahead
//                                 (better drops/build-ups, but that much more delay; at least 0.6)
//              [--list]           list effects (id<TAB>name<TAB>description)
#include "media.hpp"
#include "util.hpp"
#include "i18n.hpp"
#include "plugins.hpp"
#include "viz/engine.hpp"
#include "icy.hpp"
#include "viz/structure.hpp"
#include "viz/style.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <future>
#include <sys/stat.h>
#include <mutex>
#include <thread>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <memory>
#include <fcntl.h>
#include <string>
#include <unistd.h>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#ifndef O_CLOEXEC
#define O_CLOEXEC _O_NOINHERIT
#endif
#endif

using namespace visualtv;
using namespace visualtv::viz;

static volatile sig_atomic_t g_quit = 0;

static bool write_all(int fd, const void* data, size_t len) {
    const char* p = static_cast<const char*>(data);
    while (len > 0) {
        ssize_t n = ::write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR && !g_quit) continue;
            return false;
        }
        p += n;
        len -= size_t(n);
    }
    return true;
}

// BGRA -> planar YUV 4:2:0 (BT.601 limited range, like x264/swscale defaults), all cores.
static void to_yuv420(const Canvas& c, std::vector<uint8_t>& out) {
    const int w = c.w, h = c.h, cw = w / 2;
    out.resize(size_t(w) * h * 3 / 2);
    uint8_t* Y = out.data();
    uint8_t* U = Y + size_t(w) * h;
    uint8_t* V = U + size_t(cw) * (h / 2);
    parallel_rows(h / 2, [&](int r0, int r1) {
        for (int r = r0; r < r1; ++r) {
            for (int dy = 0; dy < 2; ++dy) {
                const Pixel* src = &c.px[size_t(r * 2 + dy) * w];
                uint8_t* yrow = Y + size_t(r * 2 + dy) * w;
                for (int x = 0; x < w; ++x) {
                    int R = (src[x] >> 16) & 255, G = (src[x] >> 8) & 255, B = src[x] & 255;
                    yrow[x] = uint8_t((66 * R + 129 * G + 25 * B + 128 + 4096) >> 8);
                }
            }
            const Pixel* a = &c.px[size_t(r * 2) * w];
            const Pixel* b = a + w;
            for (int x = 0; x < cw; ++x) {
                int R = 0, G = 0, B = 0;
                for (Pixel p : {a[2 * x], a[2 * x + 1], b[2 * x], b[2 * x + 1]}) {
                    R += (p >> 16) & 255; G += (p >> 8) & 255; B += p & 255;
                }
                R >>= 2; G >>= 2; B >>= 2;
                U[size_t(r) * cw + x] = uint8_t((-38 * R - 74 * G + 112 * B + 128 + 32768) >> 8);
                V[size_t(r) * cw + x] = uint8_t((112 * R - 94 * G - 18 * B + 128 + 32768) >> 8);
            }
        }
    });
}

// Hands finished frames to the encoder on a separate thread, so rendering the next
// frame overlaps with the (blocking) pipe write of the previous one.
// Keeps the stream ahead of the TV on slow computers: watches how fast pictures are made and, before the TV's buffer
// runs dry, draws the effects smaller and finally fewer different pictures per second. Goes back up when there is room.
// Test aid: VISUALTV_SPEED_LEVEL=<n> starts (and stays) at a level.
class SpeedControl {
    using clock = std::chrono::steady_clock;
    struct Level { float scale; int repeat; };

public:
    SpeedControl(int fps, bool live, bool off) : live_(live), off_(off) {
        if (fps >= 50) levels_ = {{1.f, 1}, {1.f, 2}, {0.75f, 2}, {0.6f, 2}, {0.5f, 3}, {0.4f, 4}};
        else levels_ = {{1.f, 1}, {0.75f, 1}, {0.6f, 1}, {0.5f, 1}, {0.5f, 2}, {0.4f, 2}};
        if (const char* e = std::getenv("VISUALTV_SPEED_LEVEL"); e && *e) {
            level_ = std::clamp(std::atoi(e), 0, int(levels_.size()) - 1);
            off_ = forced_ = true;
        }
        start_ = mark_ = clock::now();
    }
    int repeat() const { return levels_[size_t(level_)].repeat; }
    float scale() const { return levels_[size_t(level_)].scale; }
    void waited_for_sound(clock::duration d) { sound_ += secs(d); }
    void waited_for_output(clock::duration d) {
        output_ += secs(d);
        if (secs(d) > 0.5) paused_ += secs(d);  // TV paused / buffers full: not our speed
    }
    // after every picture; `made` = seconds of the stream produced so far. True: scale() changed.
    bool update(double made) {
        if (forced_) { forced_ = false; return true; }
        if (off_) return false;
        const auto now = clock::now();
        const double wall = secs(now - mark_);
        if (wall < 1.5) return false;
        const double rate = (made - made_) / wall, lead = made - (secs(now - start_) - paused_);
        const double waitOut = output_ / wall, busy = 1 - sound_ / wall;
        mark_ = now;
        made_ = made;
        sound_ = output_ = 0;
        const int before = level_;
        const double total = secs(now - start_);
        bool slow, easy;
        if (live_) {  // the sound arrives in real time: hardly any waiting for it = falling behind
            slow = total > 4 && busy > 0.93 && rate < 1.1;
            easy = busy < 0.4;
        } else {
            slow = lead < 12 && rate < 1.15;
            easy = lead > 25 && (rate > 1.8 || waitOut > 0.6);
        }
        if (slow && level_ + 1 < int(levels_.size())) {
            // far too slow: two levels at once
            level_ = std::min(level_ + (rate < 0.7 ? 2 : 1), int(levels_.size()) - 1);
            if (total - raised_ < 60) noRaise_ = total + 120;  // the last step up was too much
        } else if (easy && level_ > 0 && total > noRaise_ && total - changed_ > 10) {
            --level_;
            raised_ = total;
        }
        if (level_ == before) return false;
        changed_ = total;
        std::fprintf(stderr, "visualtv-viz: speed level %d -> %d (rate %.2f, lead %.1f s, scale %.2f, every %d. frame)\n", before, level_,
                     rate, lead, double(scale()), repeat());
        return true;
    }

private:
    static double secs(clock::duration d) { return std::chrono::duration<double>(d).count(); }
    std::vector<Level> levels_;
    int level_ = 0;
    bool live_, off_, forced_ = false;
    clock::time_point start_, mark_;
    double made_ = 0, sound_ = 0, output_ = 0, paused_ = 0, raised_ = -1e9, changed_ = -1e9, noRaise_ = -1e9;
};

class FrameWriter {
public:
    explicit FrameWriter(int fd) : fd_(fd), th_([this] { loop(); }) {}
    ~FrameWriter() { finish(); }
    // Takes ownership of `buf` (swapped with an empty/free buffer). False if the pipe broke.
    bool push(std::vector<uint8_t>& buf) {
        std::unique_lock<std::mutex> lk(mu_);
        cv_.wait(lk, [&] { return !full_ || failed_; });
        if (failed_) return false;
        pending_.swap(buf);
        full_ = true;
        cv_.notify_all();
        return true;
    }
    void finish() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            done_ = true;
        }
        cv_.notify_all();
        if (th_.joinable()) th_.join();
    }

private:
    void loop() {
        std::vector<uint8_t> cur;
        while (true) {
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [&] { return full_ || done_; });
                if (!full_ && done_) return;
                cur.swap(pending_);
                full_ = false;
                cv_.notify_all();
            }
            if (!write_all(fd_, cur.data(), cur.size())) {
                std::lock_guard<std::mutex> lk(mu_);
                failed_ = true;
                cv_.notify_all();
                return;
            }
        }
    }
    int fd_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::vector<uint8_t> pending_;
    bool full_ = false, done_ = false, failed_ = false;
    std::thread th_;
};

// Queue of PCM chunks written to a FIFO on its own thread (opening a FIFO blocks until the
// encoder opens its end). Live sources: the encoder gets exactly the samples we analyse.
class FifoWriter {
public:
    explicit FifoWriter(std::string path) : path_(std::move(path)), th_([this] { loop(); }) {}
    ~FifoWriter() { finish(); }
    void push(const char* d, size_t n) {
        std::lock_guard<std::mutex> lk(mu_);
        q_.emplace_back(d, d + n);
        cv_.notify_all();
    }
    void finish() {
        {
            std::lock_guard<std::mutex> lk(mu_);
            done_ = true;
        }
        cv_.notify_all();
        if (th_.joinable()) th_.join();
    }

#ifdef _WIN32
    // Windows has no mkfifo: a named pipe (\\.\pipe\…) that ffmpeg opens like a file; create before the encoder starts
    static HANDLE create(const std::string& path) {
        return CreateNamedPipeA(path.c_str(), PIPE_ACCESS_OUTBOUND, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 1 << 20, 1 << 20, 0, nullptr);
    }
    void set_pipe(HANDLE h) { pipe_ = h; }
#endif

private:
    void loop() {
#ifdef _WIN32
        int fd = -1;
        if (pipe_ != INVALID_HANDLE_VALUE) {
            if (ConnectNamedPipe(pipe_, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED)
                fd = _open_osfhandle(intptr_t(pipe_), _O_WRONLY | _O_BINARY);
            else CloseHandle(pipe_);
        }
#else
        int fd = ::open(path_.c_str(), O_WRONLY | O_CLOEXEC);
#endif
        while (fd >= 0) {
            std::vector<char> chunk;
            {
                std::unique_lock<std::mutex> lk(mu_);
                cv_.wait(lk, [&] { return !q_.empty() || done_; });
                if (q_.empty()) break;
                chunk.swap(q_.front());
                q_.pop_front();
            }
            if (!write_all(fd, chunk.data(), chunk.size())) break;
        }
        if (fd >= 0) ::close(fd);
    }
    std::string path_;
#ifdef _WIN32
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
#endif
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::vector<char>> q_;
    bool done_ = false;
    std::thread th_;
};

static double probe_duration(const std::string& file) {
    std::string out;
    run_capture({"ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", file}, out);
    return std::atof(out.c_str());
}

int main(int argc, char** argv) {
    visualtv::use_tools_dir();  // VisualTV's own ffmpeg (set up from the GUI) comes first
    visualtv::i18n::init();      // language: configured / system (language/<code>.json)
    visualtv::plugins::all();    // load plugins (and their translations) once, before threads start
    std::string out_file, quality = "balanced", enc_pref = "auto";
    double rampSec = 10;
    std::vector<std::string> inputs;
    std::vector<double> durations, gains;
    std::string afilter;  // audio filters from plugins (equalizer, speed): decoder and encoder alike
    double ss = 0, bench = 0, duration = 0, crossfade = 0;
    std::string name;  // display name for live sources (radio station)
    std::vector<std::string> slides;  // photo slideshow (music video) instead of an effect
    double slideSeconds = 8;
    bool slideCaptions = false, placesOnline = false;
    int fps = 30;
    float sens = 1.f;
    bool raw = false, seeded = false, analyze = false, structure = false, style = false;
    double lookRadio = 10, lookPc = 3, lookPhone = 3;
    EngineSettings es;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--input") inputs.push_back(next());
        else if (a == "--name") name = next();
        else if (a == "--slides") {  // file with one photo path per line
            std::ifstream in(next());
            for (std::string l; std::getline(in, l);)
                if (!trim(l).empty()) slides.push_back(trim(l));
        } else if (a == "--slide-seconds") slideSeconds = std::max(2.0, std::atof(next().c_str()));
        else if (a == "--slide-captions") slideCaptions = true;
        else if (a == "--places-online") placesOnline = true;
        else if (a == "--crossfade") crossfade = std::max(0.0, std::atof(next().c_str()));
        else if (a == "--af") afilter = next();
        else if (a == "--gains") { for (auto& g : split(next(), ',')) if (!g.empty()) gains.push_back(std::atof(g.c_str())); }
        else if (a == "--durations") { for (auto& d : split(next(), ',')) if (!d.empty()) durations.push_back(std::atof(d.c_str())); }
        else if (a == "--ss") ss = std::atof(next().c_str());
        else if (a == "--width") es.width = std::atoi(next().c_str());
        else if (a == "--height") es.height = std::atoi(next().c_str());
        else if (a == "--fps") fps = std::atoi(next().c_str());
        else if (a == "--mode") es.mode = next();
        else if (a == "--preset") es.preset = next();
        else if (a == "--pool") { for (auto& p : split(next(), ',')) if (!p.empty()) es.pool.push_back(p); }
        else if (a == "--cycle") es.cycle_seconds = std::max(5.0, std::atof(next().c_str()));
        else if (a == "--palette") es.palette = next();
        else if (a == "--accent") es.accent1 = parse_hex(next(), es.accent1);
        else if (a == "--accent2") es.accent2 = parse_hex(next(), es.accent2);
        else if (a == "--sensitivity") sens = float(std::atof(next().c_str()));
        else if (a == "--quality") quality = next();
        else if (a == "--ramp") rampSec = std::max(0.0, std::atof(next().c_str()));
        else if (a == "--encoder") enc_pref = next();
        else if (a == "--title") es.show_title = true;
        else if (a == "--cover") es.show_cover = true;
        else if (a == "--karaoke") es.karaoke = true;
        else if (a == "--lyrics-online") es.lyrics_online = true;
        else if (a == "--songinfo-online") es.songinfo_online = true;
        else if (a == "--stereo") es.stereo = next();
        else if (a == "--depth") es.depth = float(std::atof(next().c_str()));
        else if (a == "--seed") { es.seed = uint32_t(std::strtoul(next().c_str(), nullptr, 10)); seeded = true; }
        else if (a == "--raw") raw = true;
        else if (a == "--bench") bench = std::atof(next().c_str());
        else if (a == "--output") out_file = next();
        else if (a == "--duration") duration = std::atof(next().c_str());
        else if (a == "--analyze") analyze = true;
        else if (a == "--structure") structure = true;
        else if (a == "--style") style = true;
        else if (a == "--lookahead-radio") lookRadio = std::atof(next().c_str());
        else if (a == "--lookahead-pc") lookPc = std::atof(next().c_str());
        else if (a == "--lookahead-phone") lookPhone = std::atof(next().c_str());
        else if (a == "--drops") { for (auto& d : split(next(), ',')) if (!d.empty()) es.drops.push_back(d); }
        else if (a == "--list") {
            for (auto& e : effects()) std::printf("%s\t%s\t%s\n", e.id.c_str(), e.name.c_str(), e.description.c_str());
            return 0;
        } else {
            std::fprintf(stderr, "visualtv-viz: unknown option %s\n", a.c_str());
            return 2;
        }
    }
    if (inputs.empty()) {
        std::fprintf(stderr, "visualtv-viz: --input is missing\n");
        return 2;
    }
    const std::string input = inputs.front();
    const bool live = is_live_source(input);  // radio / PC sound: endless, read once, sound forwarded to the encoder
    const bool silence = input == "silence";  // slideshow without music (needs --duration)
    const std::vector<std::string> kSilence = {"-f", "lavfi", "-i", "anullsrc=r=44100:cl=stereo"};
    const bool session = inputs.size() > 1 && !live;
    if (session && durations.size() != inputs.size()) {
        durations.clear();
        for (auto& f : inputs) durations.push_back(probe_duration(f));
    }
    // stream time at which every file starts (single file: just 0)
    const std::vector<double> starts = session ? session_starts(durations, crossfade, ss) : std::vector<double>{0};
    if (style) {  // calibration aid: dance style + measured features of every --input
        static const char* names[] = {"Club", "Breakdance", "Latin", "Tango", "Headbang", "Slow", "Jumpstyle", "Pop", "Band", "Rap", "Classical", "Kawaii", "Eurodance",
                                      "Bhangra", "Hakken", "RockNRoll", "Schunkeln", "Disco", "Twist"};
        for (const auto& in : inputs) {
            auto st = song_style(in, es.songinfo_online);
            if (!st) { std::printf("%-12s %s\n", "?", in.c_str()); continue; }
            std::printf("%-11s%s bpm %5.1f hat8 %.2f off %.2f sub %.2f high %.3f flat %.3f jit %.3f  %s\n",
                        names[int(st->style)], st->from_tag ? "*" : " ", double(st->bpm), double(st->hat8), double(st->offbeat),
                        double(st->sub), double(st->high), double(st->flat), double(st->jitter),
                        in.substr(in.find_last_of('/') + 1).c_str());
        }
        return 0;
    }
    if (structure) {  // calibration aid: the song map of the (first) file
        auto f = song_features(input);
        if (!f) { std::fprintf(stderr, "visualtv-viz: analysis failed\n"); return 1; }
        SongMap m = segment(*f, 0, true);
        auto mmss = [](double t) { char b[16]; std::snprintf(b, sizeof b, "%d:%05.2f", int(t / 60), t - 60 * int(t / 60)); return std::string(b); };
        static const char* kinds[] = {"Pause", "Break", "Drop"};
        for (const auto& c : m.calm) std::printf("calm      %s – %s\n", mmss(c.first).c_str(), c.second < 0 ? "end" : mmss(c.second).c_str());
        for (const auto& d : m.drops)
            std::printf("%-9s bass gone %s, back %s%s%s\n", kinds[d.kind], mmss(d.brk).c_str(), mmss(d.impact).c_str(),
                        d.build >= 0 && d.kind == 2 ? ", build-up from " : "", d.build >= 0 && d.kind == 2 ? mmss(d.build).c_str() : "");
        for (const auto& a2 : m.accents) std::printf("accent    %s (%.2f)\n", mmss(a2.first).c_str(), a2.second);
        std::printf("energy   ");
        for (size_t i = 0; i < m.energy.size(); i += size_t(10.0 / m.step)) std::printf("%d", std::min(9, int(m.energy[i] * 10)));
        std::printf("  (every 10 s, 0–9)\n");
        return 0;
    }
    if (es.stereo != "tab" && es.stereo != "sbs") es.stereo = "off";
    if (es.stereo != "off" && es.height > 1080) {  // 3D: half-height/half-width eyes in a 1080p frame at most
        es.width = 1920;
        es.height = 1080;
    }
    if (!seeded) es.seed = stable_hash(input);  // the GUI preview derives the same seed from the path
    es.width = std::clamp(es.width & ~1, 160, 3840);
    es.height = std::clamp(es.height & ~1, 90, 2160);
    fps = std::clamp(fps, 10, 60);
    // 1440p/4K live: the encoder can't do 60 fps in real time (raw frames for the demo video are not live)
    if (es.height > 1080 && !raw) fps = std::min(fps, 30);

#ifdef _WIN32
    // binary stdout/stdin (else every \n in the MPEG-TS stream becomes \r\n); VisualTV ends us with
    // TerminateProcess, Ctrl+C sets g_quit – a watchdog then ends the process after 3 s if a pipe blocks
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stdin), _O_BINARY);
    std::signal(SIGINT, [](int) { g_quit = 1; });
    std::signal(SIGTERM, [](int) { g_quit = 1; });
    std::thread([] {
        while (!g_quit) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        std::this_thread::sleep_for(std::chrono::seconds(3));
        std::_Exit(0);
    }).detach();
#else
    struct sigaction sa{};
    // stop on SIGTERM; if a blocked pipe keeps us from getting out, the alarm ends the process after 3 s
    sa.sa_handler = [](int) {
        g_quit = 1;
        alarm(3);
    };
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    std::signal(SIGPIPE, SIG_IGN);
#endif

    const std::string log = cache_dir() + "/ffmpeg.log";
    const std::string ss_str = std::to_string(ss);

    // audio decoder -> float PCM
    std::vector<std::string> dec = {"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "fatal"};
    if (session) {
        auto sa = session_decoder_args(inputs, durations, crossfade, ss, 0, gains, afilter);
        dec.insert(dec.end(), sa.begin(), sa.end());
        dec.insert(dec.end(), {"-map", "[mix]", "-f", "f32le", "-ac", "2", "-ar", "44100", "pipe:1"});
    } else if (live) {
        auto in = live_input_args(input);
        dec.insert(dec.end(), in.begin(), in.end());
        dec.insert(dec.end(), {"-vn", "-map", "0:a:0"});
        if (!afilter.empty()) dec.insert(dec.end(), {"-af", afilter});
        dec.insert(dec.end(), {"-f", "f32le", "-ac", "2", "-ar", "44100", "pipe:1"});
    } else if (silence) {
        dec.insert(dec.end(), kSilence.begin(), kSilence.end());
        dec.insert(dec.end(), {"-f", "f32le", "-ac", "2", "-ar", "44100", "pipe:1"});
    } else {
        if (ss > 0) dec.insert(dec.end(), {"-ss", ss_str});
        dec.insert(dec.end(), {"-i", input, "-vn", "-map", "0:a:0"});
        if (!afilter.empty()) dec.insert(dec.end(), {"-af", afilter});
        dec.insert(dec.end(), {"-f", "f32le", "-ac", "2", "-ar", "44100", "pipe:1"});
    }
    std::string fifo;  // live: sound for the encoder
    std::unique_ptr<FifoWriter> audioOut;
    if (live && !raw && bench <= 0 && !analyze) {
#ifdef _WIN32
        fifo = "\\\\.\\pipe\\visualtv-viz-" + std::to_string(getpid());
        HANDLE pipe = FifoWriter::create(fifo);
        if (pipe == INVALID_HANDLE_VALUE) { std::fprintf(stderr, "named pipe failed\n"); return 1; }
        audioOut = std::make_unique<FifoWriter>(fifo);
        audioOut->set_pipe(pipe);
#else
        fifo = cache_dir() + "/viz-" + std::to_string(getpid()) + ".pcm";
        ::unlink(fifo.c_str());
        if (::mkfifo(fifo.c_str(), 0600) != 0) { std::perror("mkfifo"); return 1; }
        audioOut = std::make_unique<FifoWriter>(fifo);
#endif
    }
    int pcm_fd = -1;
    pid_t dec_pid = spawn_reader(dec, pcm_fd, log);
    if (dec_pid < 0) return 1;

    // video encoder (muxes the original audio back in)
    int out_fd = STDOUT_FILENO;
    if (!out_file.empty()) {
#ifdef _WIN32
        out_fd = ::_open(out_file.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY | _O_NOINHERIT, _S_IREAD | _S_IWRITE);
#else
        out_fd = open(out_file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
#endif
        if (out_fd < 0) { std::perror("output"); return 1; }
        dup2(out_fd, STDOUT_FILENO);
        out_fd = STDOUT_FILENO;
    }
    pid_t enc_pid = -1;
    if (!raw && bench <= 0 && !analyze) {
        std::string size = std::to_string(es.width) + "x" + std::to_string(es.height);
        std::string vf = "null";
        // H.264 level / bitrate by resolution (4K needs level 5.1+, which only 4K TVs decode)
        H264Params hp;
        hp.quality = quality;
        hp.width = es.width;
        hp.height = es.height;
        hp.fps = fps;
        // PC sound / phone: no encoder look-ahead (~7 s instead of ~14 s to the TV). Internet radio keeps the
        // normal encoder: the delay doesn't matter there, and without look-ahead the frame sizes jump so much that
        // the TV's sound stuttered every second (measured 2026-11-13)
        const bool radio = live && starts_with(lower(input), "http");
        hp.low_latency = live && !radio;
        hp.gop = hp.low_latency ? fps : fps * 2;
        // the first seconds (--ramp, default 10) at lower quality: less to chew on for the TV while it fills its buffer – clean sound from the
        // start; the LG shows some picture fragments during these seconds, which is the accepted price (2026-11-13)
        hp.ramp_frames = int(rampSec * fps);
        hp.level = es.height > 1440 ? (fps > 30 ? "5.2" : "5.1")
                 : es.height > 1080 ? (fps > 30 ? "5.1" : "5.0")
                 : es.height > 720 && fps > 30 ? "4.2" : "4.1";
        hp.maxrate = es.height > 1440 ? "50M" : es.height > 1080 ? "35M" : "20M";
        hp.bufsize = es.height > 1440 ? "100M" : es.height > 1080 ? "70M" : "40M";
        if (radio) {  // radio: the server holds the cushion and delivers evenly – moderate caps, bursts ≤ ~1 s
            hp.maxrate = es.height > 1440 ? "30M" : es.height > 1080 ? "20M" : es.height > 720 ? "14M" : "9M";
            hp.bufsize = hp.maxrate;
        } else if (live) {  // PC sound / phone: hardly any cushion – big bursts (busy scenes) would starve the sound
            hp.maxrate = es.height > 1440 ? "20M" : es.height > 1080 ? "12M" : es.height > 720 ? "8M" : "5M";
            hp.bufsize = es.height > 1440 ? "10M" : es.height > 1080 ? "6M" : es.height > 720 ? "4M" : "2500k";  // bursts ≤ ~0.5 s
        }
        // 3D needs the frame-packing SEI so the TV switches automatically – only x264 can write it
        if (es.stereo != "off") hp.frame_packing = es.stereo == "tab" ? "4" : "3";
        const std::string encoder = choose_h264_encoder(enc_pref, hp, es.stereo != "off");
        std::fprintf(stderr, "visualtv-viz: H.264 encoder %s (requested: %s)\n", encoder.c_str(), enc_pref.c_str());
        if (const std::string f = h264_upload_filter(encoder); !f.empty()) vf = f;
        std::vector<std::string> enc = {"ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "yuv420p",
                                        "-video_size", size, "-framerate", std::to_string(fps)};
        // live: no probing of the inputs (format/rate are known). ffmpeg would read audio from the FIFO before
        // taking any picture – but the sound only comes while pictures can be delivered: deadlock with the
        // short live look-ahead
        if (live) enc.insert(enc.end(), {"-probesize", "32", "-analyzeduration", "0", "-thread_queue_size", "64"});
        enc.insert(enc.end(), {"-i", "pipe:0"});
        std::string amap = "1:a:0";
        if (live) {  // exactly the samples we analyse, via the FIFO
            enc.insert(enc.end(), {"-f", "f32le", "-ar", "44100", "-ac", "2", "-probesize", "32", "-analyzeduration", "0",
                                   "-thread_queue_size", "4096", "-i", fifo});
        } else if (silence) {
            enc.insert(enc.end(), kSilence.begin(), kSilence.end());
        } else if (session) {  // the encoder mixes the very same crossfade itself (input 0 is the video pipe)
            auto sa = session_decoder_args(inputs, durations, crossfade, ss, 1, gains, afilter);
            enc.insert(enc.end(), sa.begin(), sa.end());
            amap = "[mix]";
        } else {
            if (ss > 0) enc.insert(enc.end(), {"-ss", ss_str});
            enc.insert(enc.end(), {"-i", input});
        }
        enc.insert(enc.end(), {"-map", "0:v:0", "-map", amap, "-vf", vf, "-max_muxing_queue_size", "4096"});
        // single song: loudness gain on the sound (sessions apply it per song in the mix)
        // (live: the FIFO already carries the filtered sound; sessions: applied to the mix in the filter graph)
        {
            std::string fa = !session && !gains.empty() ? gain_filter(gains[0]) : "";
            if (!session && !live && !afilter.empty()) fa += (fa.empty() ? "" : ",") + afilter;
            if (!fa.empty()) enc.insert(enc.end(), {"-filter:a", fa});
        }
        auto va = h264_args(encoder, hp);
        enc.insert(enc.end(), va.begin(), va.end());
        // 48 kHz to the TV: TVs run their audio at the broadcast rate and resample 44.1 kHz on the fly, which can
        // be heard as small dropouts (analysis stays at 44.1 kHz)
        enc.insert(enc.end(), {"-c:a", "aac", "-b:a", "256k", "-ac", "2", "-ar", "48000", "-shortest"});
        if (hp.low_latency) enc.insert(enc.end(), {"-flush_packets", "1"});  // PC sound: every packet out at once
        enc.insert(enc.end(), {"-f", "mpegts", "pipe:1"});
        int in_fd = -1;
        enc_pid = spawn_writer(enc, in_fd, log);
        if (enc_pid < 0) return 1;
        out_fd = in_fd;
    }

    Engine engine(es);
    // every song of the stream: title / cover / cover colours / lyrics as configured
    if (!slides.empty()) {
        engine.set_slides(slides, slideSeconds, ss, slideCaptions, placesOnline);
        engine.wait_slides(10);
    }
    if (live) engine.add_track(0, input, 0, name.empty() ? std::string(i18n::tr("vizfx.engine.live")) : name);
    else if (!silence)
        for (size_t i = 0; i < inputs.size(); ++i) engine.add_track(ss + starts[i], inputs[i], i == 0 ? ss : 0.0);
    // analyses "now" and 2 s ahead (upcoming beats) – live sources only 0.4 s: every second of look-ahead
    // is a second of delay between the PC and the TV
    // live: the look-ahead per kind of source (options) – every second of it is a second more delay
    double look = 2.0;
    if (live) {
        look = starts_with(lower(input), "http") ? lookRadio : starts_with(input, "phone:") ? lookPhone : lookPc;
        look = std::clamp(look, 0.6, 30.0);
    }
    PcmFeeder feeder(look, 44100, sens);
    // internet radio: the stream's titles (ICY), shown when they are heard (after the look-ahead) and – with
    // --songinfo-online – looked up for their genre. Declared after the engine: stops before it goes away.
    IcyWatcher icy;
    if (live && starts_with(lower(input), "http")) icy.start(input, [&engine, look](const std::string& t) { engine.live_song(t, look); });
    // files: the whole song is analysed first (cached) – the first one before the picture starts
    std::vector<std::pair<std::future<std::shared_ptr<const SongMap>>, std::pair<double, double>>> pendingMaps;
    if (!live && !silence) {
        for (size_t i = 0; i < inputs.size(); ++i) {
            const std::string path = inputs[i];
            auto fut = std::async(std::launch::async, [path]() -> std::shared_ptr<const SongMap> {
                auto f = song_features(path);
                if (!f) return nullptr;
                return std::make_shared<const SongMap>(segment(*f, 0, true));
            });
            pendingMaps.emplace_back(std::move(fut), std::make_pair(ss + starts[i], i == 0 ? ss : 0.0));
        }
        if (!pendingMaps.empty()) pendingMaps.front().first.wait_for(std::chrono::seconds(6));
    }
    auto collectMaps = [&] {
        for (auto& p : pendingMaps)
            if (p.first.valid() && p.first.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                if (auto m = p.first.get()) feeder.add_song_map(p.second.first, p.second.second, m);
    };
    collectMaps();
    Analysis an;
    const double spf = 44100.0 / fps, dt = 1.0 / fps;
    std::vector<uint8_t> yuv;
    std::unique_ptr<FrameWriter> writer;
    if (bench <= 0 && !analyze) writer = std::make_unique<FrameWriter>(out_fd);
    std::vector<char> rd(1 << 16);
    size_t carry = 0;
    bool eof = false;
    long frame = 0;
    auto t0 = std::chrono::steady_clock::now();

    SpeedControl speed(fps, live, raw || bench > 0 || analyze || !out_file.empty());
    long collectAt = 0;

    while (!g_quit) {
        const int step = speed.repeat();  // slow computer: one picture for several frames of the stream
        long long need = (long long)((frame + step) * spf);
        // decode until the look-ahead is filled (or the music ends)
        while (!eof && !g_quit && feeder.buffered() < (need - (long long)(frame * spf)) + feeder.lookahead_frames()) {
            const auto r0 = std::chrono::steady_clock::now();
            ssize_t n = ::read(pcm_fd, rd.data() + carry, rd.size() - carry);
            speed.waited_for_sound(std::chrono::steady_clock::now() - r0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) { eof = true; break; }
            size_t bytes = carry + size_t(n), frames = bytes / 8;
            feeder.append(reinterpret_cast<const float*>(rd.data()), frames);
            if (audioOut) audioOut->push(rd.data(), frames * 8);
            carry = bytes - frames * 8;
            if (carry) std::memmove(rd.data(), rd.data() + frames * 8, carry);
        }
        if (duration > 0 && frame * dt >= duration) break;
        double t = ss + frame * dt;
        if (frame >= collectAt) { collectMaps(); collectAt = frame + 30; }
        if (!feeder.step(need, dt * step, t, an)) break;  // no audio left
        if (analyze) {  // calibration aid: one line per frame
            std::printf("%.3f bass=%.5f rms=%.4f beat=%d energy=%.2f section=%d tension=%.2f%s", t, an.bass_raw, an.rms_raw,
                        int(an.beat), an.energy, an.section, an.tension, an.accent ? " accent" : "");
            for (int i = 0; i < an.drops_n; ++i) std::printf(" drop%d=%.2f>%.2f", an.drop_kind[i], an.drop_break[i], an.drop_impact[i]);
            if (an.pause_impact >= 0) std::printf(" pause=%.2f>%.2f", an.pause_break, an.pause_impact);
            std::printf("\n");
            ++frame;
            continue;
        }
        const Canvas& c = engine.render(an, t, dt * step);
        frame += step;
        if (bench > 0) {
            if (frame * dt >= bench) break;
            continue;
        }
        if (raw) {
            const uint8_t* b = reinterpret_cast<const uint8_t*>(c.px.data());
            yuv.assign(b, b + c.px.size() * sizeof(Pixel));
        } else {
            to_yuv420(c, yuv);
        }
        const auto w0 = std::chrono::steady_clock::now();
        bool ok = true;
        std::vector<uint8_t> copy;
        for (int i = 1; i < step && ok; ++i) {
            copy = yuv;
            ok = writer->push(copy);
        }
        if (!ok || !writer->push(yuv)) break;
        speed.waited_for_output(std::chrono::steady_clock::now() - w0);
        if (speed.update(frame * dt)) engine.set_render_scale(speed.scale());
    }

    if (bench > 0) {
        double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%s %dx%d: %ld frames in %.2fs = %.1f fps (realtime factor %.1fx)\n", engine.current().c_str(), es.width,
                    es.height, frame, secs, frame / secs, frame / secs / fps);
    }
    if (writer) writer->finish();
    if (audioOut) audioOut->finish();
#ifndef _WIN32
    if (!fifo.empty()) ::unlink(fifo.c_str());  // (a Windows named pipe disappears by itself)
#endif
    if (out_fd != STDOUT_FILENO) close(out_fd);
    close(pcm_fd);
    terminate_process(dec_pid);
    wait_process(dec_pid);
    if (enc_pid > 0) {
        if (g_quit) terminate_process(enc_pid);
        wait_process(enc_pid);
    }
    return 0;
}
