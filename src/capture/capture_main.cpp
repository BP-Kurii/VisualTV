// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// visualtv-capture – the PC screen (and optionally its sound) as an MPEG-TS live stream on stdout.
//
// Linux: screen via the xdg-desktop-portal ScreenCast API + PipeWire. The permission dialog appears
// only once; the portal's restore token (persist mode 2) is kept in ~/.config/visualtv/screencast.token.
// Sound from the PulseAudio/PipeWire monitor of the default output. Encoding with ffmpeg.
// (Windows, later: ffmpeg's ddagrab + WASAPI loopback can replace this whole helper.)
//
//   visualtv-capture --setup                         ask for / renew the permission, then exit (exit code 0 = ok)
//   visualtv-capture [--width 1920] [--height 1080] [--fps 30] [--audio 1] [--encoder auto|nvenc|cpu]
#include "media.hpp"
#include "util.hpp"
#include "i18n.hpp"
#include "plugins.hpp"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QEventLoop>
#include <QFile>
#include <QRandomGenerator>
#include <QTimer>
#include <QVariantMap>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#ifdef VISUALTV_HAVE_PIPEWIRE
#include <pipewire/pipewire.h>
#include <spa/debug/types.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/video/type-info.h>
#endif

using namespace visualtv;

namespace {
std::atomic<bool> g_quit{false};

QString tokenFile() { return QString::fromStdString(config_dir()) + QStringLiteral("/screencast.token"); }

// ---------------------------------------------------------------- portal ---
// Every portal call returns a Request object; the result arrives as its Response signal.
class Portal : public QObject {
    Q_OBJECT
public:
    QVariantMap results;
    uint response = 2;

    bool call(const QString& method, const QList<QVariant>& args) {
        const QString token = QStringLiteral("visualtv%1").arg(QRandomGenerator::global()->generate());
        QString sender = QDBusConnection::sessionBus().baseService().mid(1).replace('.', '_');
        const QString requestPath = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
        QDBusConnection::sessionBus().connect("org.freedesktop.portal.Desktop", requestPath, "org.freedesktop.portal.Request",
                                              "Response", this, SLOT(onResponse(uint, QVariantMap)));
        QList<QVariant> a = args;
        QVariantMap opts = a.last().toMap();
        opts["handle_token"] = token;
        a.last() = opts;
        QDBusMessage m = QDBusMessage::createMethodCall("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                                        "org.freedesktop.portal.ScreenCast", method);
        m.setArguments(a);
        QDBusMessage r = QDBusConnection::sessionBus().call(m);
        if (r.type() == QDBusMessage::ErrorMessage) {
            std::fprintf(stderr, "visualtv-capture: %s: %s\n", qPrintable(method), qPrintable(r.errorMessage()));
            return false;
        }
        QEventLoop loop;
        connect(this, &Portal::done, &loop, &QEventLoop::quit);
        QTimer::singleShot(180000, &loop, &QEventLoop::quit);  // the user may take a while in the dialog
        response = 2;
        loop.exec();
        return response == 0;
    }
signals:
    void done();
public slots:
    void onResponse(uint code, const QVariantMap& res) {
        response = code;
        results = res;
        emit done();
    }
};

struct Screen {
    uint node = 0;
    int fd = -1;
    QString session;
};

std::optional<Screen> open_screen(Portal& p) {
    Screen s;
    if (!p.call("CreateSession", {QVariantMap{{"session_handle_token", QStringLiteral("visualtv%1").arg(getpid())}}})) return std::nullopt;
    s.session = p.results.value("session_handle").toString();
    QVariantMap sel{{"types", 1u /* monitor */}, {"multiple", false}, {"cursor_mode", 2u /* embedded */}, {"persist_mode", 2u}};
    QFile tf(tokenFile());
    if (tf.open(QIODevice::ReadOnly)) sel["restore_token"] = QString::fromUtf8(tf.readAll()).trimmed();
    if (!p.call("SelectSources", {QVariant::fromValue(QDBusObjectPath(s.session)), sel})) return std::nullopt;
    if (!p.call("Start", {QVariant::fromValue(QDBusObjectPath(s.session)), QString(), QVariantMap{}})) return std::nullopt;
    if (const QString tok = p.results.value("restore_token").toString(); !tok.isEmpty()) {  // a new token every time
        QFile out(tokenFile());
        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) out.write(tok.toUtf8());
    }
    // streams: a(ua{sv}) – node id of the first (only) stream
    const QDBusArgument streams = p.results.value("streams").value<QDBusArgument>();
    streams.beginArray();
    if (!streams.atEnd()) {
        streams.beginStructure();
        QVariantMap props;
        streams >> s.node >> props;
        streams.endStructure();
    }
    streams.endArray();
    QDBusMessage m = QDBusMessage::createMethodCall("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                                    "org.freedesktop.portal.ScreenCast", "OpenPipeWireRemote");
    m.setArguments({QVariant::fromValue(QDBusObjectPath(s.session)), QVariantMap{}});
    QDBusReply<QDBusUnixFileDescriptor> fd = QDBusConnection::sessionBus().call(m);
    if (!fd.isValid() || s.node == 0) return std::nullopt;
    s.fd = ::dup(fd.value().fileDescriptor());
    return s;
}

void close_session(const Screen& s) {
    if (s.session.isEmpty()) return;
    QDBusMessage m = QDBusMessage::createMethodCall("org.freedesktop.portal.Desktop", s.session, "org.freedesktop.portal.Session", "Close");
    QDBusConnection::sessionBus().call(m);
}

// -------------------------------------------------------------- pipewire ---
// The newest frame (BGRx/BGRA) – the writer sends it at a steady frame rate, also when nothing changes.
struct Latest {
    std::mutex mu;
    std::vector<uint8_t> px;  // tightly packed, 4 bytes per pixel
    int w = 0, h = 0;
    bool rgb_order = false;   // RGBx instead of BGRx
    long frames = 0;
};

#ifdef VISUALTV_HAVE_PIPEWIRE
struct PwState {
    pw_thread_loop* loop = nullptr;
    pw_stream* stream = nullptr;
    spa_hook listener{};
    spa_video_info_raw format{};
    Latest* latest = nullptr;
};

void on_param_changed(void* data, uint32_t id, const spa_pod* param) {
    auto* st = static_cast<PwState*>(data);
    if (!param || id != SPA_PARAM_Format) return;
    spa_format_video_raw_parse(param, &st->format);
    // ask for buffers in normal memory (no DMA-BUF: we read the pixels on the CPU)
    uint8_t buf[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof buf);
    const spa_pod* params[1];
    params[0] = static_cast<const spa_pod*>(spa_pod_builder_add_object(
        &b, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers, SPA_PARAM_BUFFERS_dataType,
        SPA_POD_CHOICE_FLAGS_Int((1 << SPA_DATA_MemPtr) | (1 << SPA_DATA_MemFd))));
    pw_stream_update_params(st->stream, params, 1);
}

void on_process(void* data) {
    auto* st = static_cast<PwState*>(data);
    pw_buffer* b = nullptr;
    while (pw_buffer* n = pw_stream_dequeue_buffer(st->stream)) {  // only the newest one counts
        if (b) pw_stream_queue_buffer(st->stream, b);
        b = n;
    }
    if (!b) return;
    spa_buffer* sb = b->buffer;
    const spa_data& d = sb->datas[0];
    const int w = int(st->format.size.width), h = int(st->format.size.height);
    if (d.data && w > 0 && h > 0 && d.chunk->size > 0) {
        const int stride = d.chunk->stride > 0 ? d.chunk->stride : w * 4;
        const uint8_t* src = static_cast<const uint8_t*>(d.data) + d.chunk->offset;
        std::lock_guard<std::mutex> lk(st->latest->mu);
        st->latest->w = w;
        st->latest->h = h;
        st->latest->rgb_order = st->format.format == SPA_VIDEO_FORMAT_RGBx || st->format.format == SPA_VIDEO_FORMAT_RGBA;
        st->latest->px.resize(size_t(w) * h * 4);
        for (int y = 0; y < h; ++y) std::memcpy(&st->latest->px[size_t(y) * w * 4], src + size_t(y) * stride, size_t(w) * 4);
        ++st->latest->frames;
    }
    pw_stream_queue_buffer(st->stream, b);
}

const pw_stream_events kEvents = [] {
    pw_stream_events e{};
    e.version = PW_VERSION_STREAM_EVENTS;
    e.param_changed = on_param_changed;
    e.process = on_process;
    return e;
}();

bool start_pipewire(PwState& st, int fd, uint32_t node) {
    pw_init(nullptr, nullptr);
    st.loop = pw_thread_loop_new("visualtv-capture", nullptr);
    pw_context* ctx = pw_context_new(pw_thread_loop_get_loop(st.loop), nullptr, 0);
    pw_thread_loop_lock(st.loop);
    pw_thread_loop_start(st.loop);
    pw_core* core = pw_context_connect_fd(ctx, fd, nullptr, 0);
    if (!core) {
        pw_thread_loop_unlock(st.loop);
        return false;
    }
    st.stream = pw_stream_new(core, "visualtv-screen",
                              pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "Screen", nullptr));
    pw_stream_add_listener(st.stream, &st.listener, &kEvents, &st);
    uint8_t buf[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof buf);
    spa_rectangle def{1920, 1080}, mn{1, 1}, mx{8192, 8192};
    spa_fraction fdef{30, 1}, fmn{0, 1}, fmx{144, 1};
    const spa_pod* params[1];
    params[0] = static_cast<const spa_pod*>(spa_pod_builder_add_object(
        &b, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat, SPA_FORMAT_mediaType, SPA_POD_Id(SPA_MEDIA_TYPE_video),
        SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw),
        SPA_FORMAT_VIDEO_format,
        SPA_POD_CHOICE_ENUM_Id(5, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRx, SPA_VIDEO_FORMAT_BGRA, SPA_VIDEO_FORMAT_RGBx,
                               SPA_VIDEO_FORMAT_RGBA),
        SPA_FORMAT_VIDEO_size, SPA_POD_CHOICE_RANGE_Rectangle(&def, &mn, &mx), SPA_FORMAT_VIDEO_framerate,
        SPA_POD_CHOICE_RANGE_Fraction(&fdef, &fmn, &fmx)));
    const int rc = pw_stream_connect(st.stream, PW_DIRECTION_INPUT, node,
                                     static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS), params, 1);
    pw_thread_loop_unlock(st.loop);
    return rc == 0;
}
#endif

bool write_all(int fd, const char* d, size_t n) {
    while (n > 0) {
        ssize_t w = ::write(fd, d, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return false;
        d += w;
        n -= size_t(w);
    }
    return true;
}

std::string default_monitor() {
    std::string sink;
    run_capture({"pactl", "get-default-sink"}, sink);
    return trim(sink).empty() ? "default" : trim(sink) + ".monitor";
}
}  // namespace

int main(int argc, char** argv) {
    visualtv::use_tools_dir();  // VisualTV's own ffmpeg (set up from the GUI) comes first
    visualtv::i18n::init();      // language: configured / system (language/<code>.json)
    QCoreApplication app(argc, argv);
    bool setup = false, audio = true;
    int W = 1920, H = 1080, fps = 30;
    std::string enc = "auto";
    std::string rtp;  // Miracast: send MPEG-TS over RTP to this address (rtp://ip:port) instead of stdout
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--setup") setup = true;
        else if (a == "--width") W = std::max(320, std::atoi(next().c_str())) & ~1;
        else if (a == "--height") H = std::max(240, std::atoi(next().c_str())) & ~1;
        else if (a == "--fps") fps = std::clamp(std::atoi(next().c_str()), 5, 60);
        else if (a == "--audio") audio = next() != "0";
        else if (a == "--encoder") enc = next();
        else if (a == "--rtp") rtp = next();
    }
    std::signal(SIGPIPE, SIG_IGN);
    struct sigaction sa{};
    sa.sa_handler = [](int) { g_quit = true; };
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);

    Portal portal;
    auto screen = open_screen(portal);
    if (!screen) {
        std::fprintf(stderr, "visualtv-capture: no screen share (refused or portal missing)\n");
        return 2;
    }
    if (setup) {
        close_session(*screen);
        std::puts("ok");
        return 0;
    }
#ifndef VISUALTV_HAVE_PIPEWIRE
    std::fprintf(stderr, "visualtv-capture: built without PipeWire support (libpipewire-0.3-dev was missing)\n");
    close_session(*screen);
    return 3;
#else
    Latest latest;
    PwState pw;
    pw.latest = &latest;
    if (!start_pipewire(pw, screen->fd, screen->node)) {
        std::fprintf(stderr, "visualtv-capture: could not open the PipeWire stream\n");
        close_session(*screen);
        return 4;
    }
    // wait for the first frame: its size defines the raw input of the encoder
    for (int i = 0; i < 100 && !g_quit; ++i) {
        {
            std::lock_guard<std::mutex> lk(latest.mu);
            if (latest.frames > 0) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    int sw, sh;
    bool rgb;
    {
        std::lock_guard<std::mutex> lk(latest.mu);
        sw = latest.w;
        sh = latest.h;
        rgb = latest.rgb_order;
    }
    if (sw <= 0) {
        std::fprintf(stderr, "visualtv-capture: no picture from the screen\n");
        close_session(*screen);
        return 5;
    }
    H264Params hp;
    hp.width = W;
    hp.height = H;
    hp.fps = fps;
    hp.gop = fps;  // a key frame every second: the TV starts quickly
    hp.low_latency = true;  // no B-frames / look-ahead: ~7 s to the TV instead of ~14 s
    if (!rtp.empty()) {     // Miracast: constrained baseline, steady bitrate, small buffer
        hp.profile = "baseline";
        hp.maxrate = "10M";
        hp.bufsize = "2M";
        hp.gop = fps / 2;
    }
    const std::string encoder = choose_h264_encoder(enc, hp);
    std::vector<std::string> args = {"ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", rgb ? "rgb0" : "bgr0",
                                     "-video_size", std::to_string(sw) + "x" + std::to_string(sh), "-framerate", std::to_string(fps),
                                     "-thread_queue_size", "64"};
    // the pictures get real-time timestamps like the sound from PulseAudio: one clock for both, no drift
    // (counted timestamps made the picture hang more often on the TV)
    args.insert(args.end(), {"-use_wallclock_as_timestamps", "1"});
    args.insert(args.end(), {"-i", "pipe:0"});
    if (audio) args.insert(args.end(), {"-f", "pulse", "-fragment_size", "4096", "-thread_queue_size", "1024", "-i", default_monitor()});
    args.insert(args.end(), {"-map", "0:v"});
    args.insert(args.end(), {"-fps_mode", "cfr", "-r", std::to_string(fps)});
    if (audio) args.insert(args.end(), {"-map", "1:a"});
    // fit into the output size, black bars for other aspect ratios
    args.insert(args.end(), {"-vf", "scale=" + std::to_string(W) + ":" + std::to_string(H) +
                                        ":force_original_aspect_ratio=decrease,pad=" + std::to_string(W) + ":" + std::to_string(H) +
                                        ":(ow-iw)/2:(oh-ih)/2" +
                                        // test aid: the wall clock burned in (measures the delay to the TV picture)
                                        (std::getenv("VISUALTV_CAPTURE_CLOCK") ? std::string(",drawtext=font=Sans:fontsize=h/9:fontcolor=yellow:box=1:boxcolor=black:x=40:y=40:text='%{localtime\\:%T}'") : std::string()) +
                                        (std::getenv("VISUALTV_CAPTURE_LABEL") ? std::string(",drawtext=font=Sans:fontsize=h/7:fontcolor=white:box=1:boxcolor=red:x=(w-tw)/2:y=h-th-60:text='") + std::getenv("VISUALTV_CAPTURE_LABEL") + "'" : std::string()) +
                                        (h264_upload_filter(encoder).empty() ? std::string(",format=yuv420p") : "," + h264_upload_filter(encoder))});
    auto va = h264_args(encoder, hp);
    args.insert(args.end(), va.begin(), va.end());
    if (audio) args.insert(args.end(), {"-c:a", "aac", "-b:a", "192k", "-ac", "2", "-ar", "48000"});
    args.insert(args.end(), {"-flush_packets", "1"});
    if (!rtp.empty())  // SPS/PPS before every key frame (a sink joining late can decode); 7 TS packets per RTP packet
        args.insert(args.end(), {"-bsf:v", "dump_extra=freq=keyframe", "-muxdelay", "0.1", "-f", "rtp_mpegts", rtp + (rtp.find('?') == std::string::npos ? "?" : "&") + "pkt_size=1328"});
    else
        args.insert(args.end(), {"-f", "mpegts", "pipe:1"});
    std::fprintf(stderr, "visualtv-capture: %dx%d → %dx%d @%d fps, H.264 %s, sound %s\n", sw, sh, W, H, fps, encoder.c_str(), audio ? "on" : "off");
    int in_fd = -1;
    pid_t ff = spawn_writer(args, in_fd, cache_dir() + "/ffmpeg.log");
    if (ff <= 0) return 6;

    // steady frame rate from the newest frame
    std::thread writer([&] {
        std::vector<uint8_t> frame;
        auto next = std::chrono::steady_clock::now();
        const auto step = std::chrono::microseconds(1000000 / fps);
        while (!g_quit) {
            {
                std::lock_guard<std::mutex> lk(latest.mu);
                if (latest.w == sw && latest.h == sh) frame = latest.px;  // (a resolution change keeps the last frame)
            }
            if (!frame.empty() && !write_all(in_fd, reinterpret_cast<const char*>(frame.data()), frame.size())) break;
            next += step;
            std::this_thread::sleep_until(next);
        }
        g_quit = true;
    });
    QTimer poll;  // keeps the D-Bus session alive while we stream; ends on SIGTERM
    QObject::connect(&poll, &QTimer::timeout, &app, [&] {
        if (g_quit) app.quit();
    });
    poll.start(200);
    app.exec();
    g_quit = true;
    writer.join();
    ::close(in_fd);
    pw_thread_loop_stop(pw.loop);
    close_session(*screen);
    ::kill(ff, SIGTERM);
    int status = 0;
    waitpid(ff, &status, 0);
    return 0;
#endif
}

#include "capture_main.moc"
