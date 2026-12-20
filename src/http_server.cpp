// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "http_server.hpp"
#include "net.hpp"
#include "util.hpp"

#include "sockets.hpp"

#include <cerrno>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#else
#include <sys/sendfile.h>
#include <unistd.h>
#endif
#include <chrono>
#include <cstdio>
#include <ctime>

namespace visualtv {

// One line per request in ~/.cache/visualtv/http.log (how the TV reads the stream).
static void http_log(const std::string& line) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    static std::string path = cache_dir() + "/http.log";
    if (FILE* f = std::fopen(path.c_str(), "a")) {
        char ts[32];
        std::time_t now = std::time(nullptr);
        std::strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
        std::fprintf(f, "%s %s\n", ts, line.c_str());
        std::fclose(f);
    }
}

bool HttpServer::start(int port, std::string* err) {
    listen_fd_ = sock_open(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ < 0) { if (err) *err = std::strerror(errno); return false; }
    int one = 1;
#ifdef _WIN32
    // Windows: SO_REUSEADDR would let a second program grab the same port – exclusive use instead
    setsockopt(listen_fd_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&one), sizeof one);
#else
    setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons((uint16_t)port);
    if (bind(listen_fd_, (sockaddr*)&a, sizeof a) != 0 || listen(listen_fd_, 16) != 0) {
        if (err) *err = std::string("Port ") + std::to_string(port) + ": " + std::strerror(errno);
        sock_close(listen_fd_);
        listen_fd_ = -1;
        return false;
    }
    socklen_t len = sizeof a;
    getsockname(listen_fd_, (sockaddr*)&a, &len);
    port_ = ntohs(a.sin_port);
    running_ = true;
    thread_ = std::thread(&HttpServer::accept_loop, this);
    return true;
}

void HttpServer::stop() {
    if (!running_.exchange(false)) return;
    if (thread_.joinable()) thread_.join();
    if (listen_fd_ >= 0) sock_close(listen_fd_);
    listen_fd_ = -1;
    std::unique_lock<std::mutex> lk(mu_);
    for (pid_t pid : children_) terminate_process(pid);
    for (int fd : clients_) shutdown(fd, SHUT_RDWR);
    for (auto& [k, sh] : shared_) {
        std::lock_guard<std::mutex> sl(sh->m);
        sh->dead = true;
        sh->cv.notify_all();
    }
    // shared-stream producers and connection threads touch this object: wait until they are gone
    producers_cv_.wait_for(lk, std::chrono::seconds(5), [this] { return producers_ == 0 && handlers_ == 0; });
}

std::string HttpServer::add(const Plan& plan) {
    std::lock_guard<std::mutex> lk(mu_);
    std::string id = std::to_string(next_id_++);
    items_[id] = plan;
    std::string ext = plan.mime == "image/jpeg" ? "jpg"
                    : plan.mime == "video/mp4" ? "mp4"
                    : plan.mime == "video/x-matroska" ? "mkv"
                    : plan.mime == "video/avi" ? "avi"
                    : plan.mime == "audio/mpeg" ? "mp3"
                    : plan.mime == "audio/wav" ? "wav"
                    : "mpg";
    return "/media/" + id + "/item." + ext;
}

void HttpServer::accept_loop() {
    while (running_) {
        pollfd p{decltype(pollfd::fd)(listen_fd_), POLLIN, 0};
        if (sock_poll(&p, 1, 200) <= 0) continue;
        int fd = sock_accept(listen_fd_);
        if (fd < 0) continue;
        {
            std::lock_guard<std::mutex> lk(mu_);
            clients_.insert(fd);
            ++handlers_;
        }
        std::thread([this, fd] {
            handle(fd);
            {
                std::lock_guard<std::mutex> lk(mu_);
                clients_.erase(fd);
            }
            sock_close(fd);
            std::lock_guard<std::mutex> lk(mu_);  // last access to this object (stop() waits for it)
            --handlers_;
            producers_cv_.notify_all();
        }).detach();
    }
}

std::string HttpServer::common_headers(const Plan& p) const {
    std::string h;
    h += "Server: Linux/1.0 UPnP/1.0 DLNADOC/1.50 visualtv/1.0\r\n";
    h += "Content-Type: " + p.mime + "\r\n";
    h += "contentFeatures.dlna.org: " + content_features(p) + "\r\n";
    h += std::string("transferMode.dlna.org: ") + (p.kind == Kind::Image ? "Interactive" : "Streaming") + "\r\n";
    h += "Cache-Control: no-cache\r\n";
    h += "Connection: close\r\n";
    return h;
}

static void send_simple(int fd, int code, const std::string& text);

void HttpServer::serve_app(int fd, const Request& rq, const std::string& rest, const std::string& peer) {
    AppHandler h;
    {
        std::lock_guard<std::mutex> lk(mu_);
        h = app_;
    }
    if (!h) { send_simple(fd, 404, "Not Found"); return; }
    AppRequest ar{rq.method, rq.path, rq.query, rest, peer, rq.headers};
    auto cl = rq.headers.find("content-length");
    size_t want = cl != rq.headers.end() ? size_t(std::max(0L, std::atol(cl->second.c_str()))) : 0;
    if (want > 65536) { send_simple(fd, 413, "Payload Too Large"); return; }
    char tmp[4096];
    while (ar.body.size() < want) {
        const auto n = recv(fd, tmp, sizeof tmp, 0);
        if (n < 0 && sock_interrupted()) continue;
        if (n <= 0) break;
        ar.body.append(tmp, size_t(n));
    }
    if (ar.body.size() > want) ar.body.resize(want);
    auto res = h(ar);
    if (!res) { send_simple(fd, 404, "Not Found"); return; }
    static const std::map<int, const char*> reason = {{200, "OK"}, {400, "Bad Request"}, {401, "Unauthorized"},
                                                      {403, "Forbidden"}, {404, "Not Found"}, {429, "Too Many Requests"}};
    auto rs = reason.find(res->status);
    std::string head = "HTTP/1.1 " + std::to_string(res->status) + " " + (rs != reason.end() ? rs->second : "OK") +
                       "\r\nContent-Type: " + res->type + "\r\nContent-Length: " + std::to_string(res->body.size()) +
                       "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n";
    if (send_all(fd, head.data(), head.size()) && rq.method != "HEAD") send_all(fd, res->body.data(), res->body.size());
}

static void send_simple(int fd, int code, const std::string& text) {
    std::string r = "HTTP/1.1 " + std::to_string(code) + " " + text + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    send_all(fd, r.data(), r.size());
}

void HttpServer::handle(int fd) {
    sock_timeout(fd, SO_RCVTIMEO, 15000);
    std::string buf;
    char tmp[4096];
    while (buf.find("\r\n\r\n") == std::string::npos && buf.size() < 32768) {
        const auto n = recv(fd, tmp, sizeof tmp, 0);
        if (n < 0 && sock_interrupted()) continue;
        if (n <= 0) return;
        buf.append(tmp, (size_t)n);
    }
    auto lines = split(buf.substr(0, buf.find("\r\n\r\n")), '\n');
    auto first = split(trim(lines[0]), ' ');
    if (first.size() < 2) { send_simple(fd, 400, "Bad Request"); return; }
    Request rq;
    rq.method = first[0];
    std::string target = first[1];
    size_t q = target.find('?');
    rq.path = target.substr(0, q);
    if (q != std::string::npos) rq.query = target.substr(q + 1);
    for (size_t i = 1; i < lines.size(); ++i) {
        size_t c = lines[i].find(':');
        if (c != std::string::npos) rq.headers[lower(trim(lines[i].substr(0, c)))] = trim(lines[i].substr(c + 1));
    }

    sockaddr_in peer{};
    socklen_t plen = sizeof peer;
    char pip[INET_ADDRSTRLEN] = "?";
    if (getpeername(fd, (sockaddr*)&peer, &plen) == 0) inet_ntop(AF_INET, &peer.sin_addr, pip, sizeof pip);
    if (!starts_with(rq.path, "/media/")) {  // phone remote & co. (not logged: the page polls every second)
        serve_app(fd, rq, buf.substr(buf.find("\r\n\r\n") + 4), pip);
        return;
    }
    auto rit = rq.headers.find("range");
    auto tit = rq.headers.find("timeseekrange.dlna.org");
    std::string desc = std::string(pip) + " " + rq.method + " " + rq.path + (rq.query.empty() ? "" : "?" + rq.query) +
                       (rit != rq.headers.end() ? " Range:" + rit->second : "") +
                       (tit != rq.headers.end() ? " TimeSeek:" + tit->second : "");
    http_log("> " + desc);
    {
        std::lock_guard<std::mutex> lk(mu_);
        ++hits_[pip];
    }
    auto t0 = std::chrono::steady_clock::now();
    struct Done {
        std::string d;
        std::chrono::steady_clock::time_point t0;
        ~Done() {
            double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            char b[64];
            std::snprintf(b, sizeof b, " (%.1fs)", secs);
            http_log("< " + d + b);
        }
    } done{desc, t0};

    if (rq.method != "GET" && rq.method != "HEAD") { send_simple(fd, 405, "Method Not Allowed"); return; }
    std::string id = rq.path.substr(7, rq.path.find('/', 7) - 7);
    Plan plan;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = items_.find(id);
        if (it == items_.end()) { send_simple(fd, 404, "Not Found"); return; }
        plan = it->second;
    }
    // larger send timeout while streaming: the TV may pause reading for a long time
    sock_timeout(fd, SO_SNDTIMEO, 3600 * 1000);
    if (is_streamed(plan)) serve_stream(fd, rq, plan);
    else serve_file(fd, rq, plan);
}

void HttpServer::serve_file(int fd, const Request& rq, const Plan& p) {
#ifdef _WIN32
    int file = ::_open(p.serve_path.c_str(), _O_RDONLY | _O_BINARY | _O_NOINHERIT);  // UTF-8 path (manifest)
    if (file < 0) { send_simple(fd, 404, "Not Found"); return; }
    struct _stat64 st{};
    _fstat64(file, &st);
#else
    int file = open(p.serve_path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) { send_simple(fd, 404, "Not Found"); return; }
    struct stat st{};
    fstat(file, &st);
#endif
    long long size = st.st_size, start = 0, end = size - 1;
    bool partial = false;

    auto it = rq.headers.find("range");
    if (it != rq.headers.end() && starts_with(lower(it->second), "bytes=")) {
        std::string spec = it->second.substr(6);
        spec = spec.substr(0, spec.find(','));
        size_t dash = spec.find('-');
        if (dash != std::string::npos) {
            std::string a = trim(spec.substr(0, dash)), b = trim(spec.substr(dash + 1));
            if (a.empty() && !b.empty()) {
                start = size - std::atoll(b.c_str());
                if (start < 0) start = 0;
            } else {
                start = std::atoll(a.c_str());
                if (!b.empty()) end = std::min(end, std::atoll(b.c_str()));
            }
            partial = true;
        }
        if (start >= size || start > end) {
            std::string r = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" + std::to_string(size) +
                            "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            send_all(fd, r.data(), r.size());
            close(file);
            return;
        }
    }
    long long len = end - start + 1;
    std::string h = partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
    h += common_headers(p);
    h += "Accept-Ranges: bytes\r\n";
    h += "Content-Length: " + std::to_string(len) + "\r\n";
    if (partial)
        h += "Content-Range: bytes " + std::to_string(start) + "-" + std::to_string(end) + "/" + std::to_string(size) + "\r\n";
    h += "\r\n";
    if (!send_all(fd, h.data(), h.size()) || rq.method == "HEAD") { close(file); return; }

#ifdef _WIN32
    // no sendfile: read + send in 1 MiB pieces (64-bit offsets for big videos)
    _lseeki64(file, start, SEEK_SET);
    std::vector<char> chunk(1 << 20);
    while (len > 0 && running_) {
        const int n = ::_read(file, chunk.data(), unsigned(std::min<long long>(len, (long long)chunk.size())));
        if (n <= 0 || !send_all(fd, chunk.data(), size_t(n))) break;
        len -= n;
    }
    ::_close(file);
#else
    off_t off = start;
    while (len > 0 && running_) {
        ssize_t n = sendfile(fd, file, &off, (size_t)std::min<long long>(len, 1 << 20));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        len -= n;
    }
    close(file);
#endif
}

// Live sources are produced in real time. The TV treats them like a broadcast (no duration) and slaves its
// clock to how fast the data arrives: any burst or catching up (faster than real time) speeds it up, the sound
// stutters and later its buffer runs dry (LG NetCast, measured 2026-11-13). So the cushion against hiccups
// (radio server, Wi-Fi, renderer) is kept here: the first seconds are held back, then everything goes out at
// exactly real time by the stream's clock (TsPacer, speed 1.0) in small slices. Radio: 8 s (the delay doesn't
// matter there); PC sound / phone: 1.5 s (they should stay close to the PC).
namespace {
// Paces an MPEG-TS stream by its clock (PCR): a lead of `lead` seconds right away, then at most `speed` times
// real time. Streams made from files are produced 5–10× faster than real time; an old TV that is flooded at full
// network speed during its first minute stutters in the sound until its buffer is full (LG NetCast, measured
// 2026-11-13). Only live sources are paced: streams made from files go out as fast as the TV takes them. Paced
// at real time (even with every frame ~0.6 s ahead of its decode time) the TV showed heavy decoding fragments in
// the picture – smeared blocks until the next keyframe – that vanished at once when sent unpaced (measured on the
// LG 55LA9659 2026-11-13, 720p and 1080p); it wants a far bigger cushion than a broadcast gives.
constexpr size_t kSlice = 188 * 64;  // ~12 KB: paced streams go out in slices this small

struct TsPacer {
    bool on = false;
    double lead = 0.3, speed = 1.0;
    bool started = false;
    double pcr0 = 0, last = 0;
    std::chrono::steady_clock::time_point t0;
    unsigned char pkt[188];
    size_t have = 0;  // bytes of the current packet collected

    void packet() {
        if (pkt[0] != 0x47) return;
        const int afc = (pkt[3] >> 4) & 3;
        if (!(afc & 2) || pkt[4] < 7 || !(pkt[5] & 0x10)) return;  // no adaptation field / no PCR
        const double base = double((uint64_t(pkt[6]) << 25) | (uint64_t(pkt[7]) << 17) | (uint64_t(pkt[8]) << 9) |
                                   (uint64_t(pkt[9]) << 1) | (pkt[10] >> 7));
        const double t = base / 90000.0;
        if (!started) { started = true; pcr0 = last = t; t0 = std::chrono::steady_clock::now(); return; }
        if (t < last - 1 || t > last + 10) pcr0 += t - last;  // discontinuity: keep the pace, not the jump
        last = t;
    }
    void scan(const char* d, size_t n) {
        if (!on) return;
        for (size_t i = 0; i < n;) {
            if (have == 0 && (unsigned char)d[i] != 0x47) { ++i; continue; }  // resync on the sync byte
            const size_t k = std::min(n - i, sizeof pkt - have);
            std::memcpy(pkt + have, d + i, k);
            have += k;
            i += k;
            if (have == sizeof pkt) { packet(); have = 0; }
        }
    }
    // waits until the data scanned so far may go out; false if `running` went off meanwhile
    bool wait(const std::atomic<bool>& running) const {
        if (!on || !started) return true;
        for (;;) {
            const double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            const double ahead = (last - pcr0) - (lead + speed * el);
            if (ahead <= 0) return true;
            if (!running) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(std::min(200, int(ahead / speed * 1000) + 1)));
        }
    }
};
}  // namespace

static double live_prebuffer(const Plan& p) {
    if (!p.live) return 0;
    return starts_with(lower(p.source), "http") ? 8.0 : 1.5;
}

void HttpServer::serve_stream(int fd, const Request& rq, const Plan& p) {
    double ss = 0;
    for (auto& kv : split(rq.query, '&'))
        if (starts_with(kv, "ss=")) ss = std::atof(kv.c_str() + 3);
    // DLNA time-seek request (some renderers seek this way)
    auto ts = rq.headers.find("timeseekrange.dlna.org");
    if (ts != rq.headers.end()) {
        std::string v = lower(ts->second);
        size_t npt = v.find("npt=");
        if (npt != std::string::npos) {
            std::string from = v.substr(npt + 4, v.find('-', npt + 4) - npt - 4);
            double t = from.find(':') != std::string::npos ? parse_time(from) : std::atof(from.c_str());
            if (t >= 0) ss = t;
        }
    }

    std::string grp;
    for (auto& kv : split(rq.query, '&'))
        if (starts_with(kv, "grp=")) grp = kv.substr(4);

    std::string h = "HTTP/1.1 200 OK\r\n" + common_headers(p);
    if (ts != rq.headers.end() && p.duration > 0)
        h += "TimeSeekRange.dlna.org: npt=" + fmt_time(ss) + "-" + fmt_time(p.duration) + "/" + fmt_time(p.duration) + "\r\n";
    h += "\r\n";
    if (!send_all(fd, h.data(), h.size()) || rq.method == "HEAD") return;
    if (!grp.empty()) {
        char key[96];
        std::snprintf(key, sizeof key, "%s|%.3f|%s", rq.path.c_str(), ss, grp.c_str());
        serve_shared(fd, p, ss, key);
        return;
    }

    std::vector<std::string> args = stream_command(p, ss);

    int out = -1;
    pid_t pid = spawn_reader(args, out, cache_dir() + "/ffmpeg.log");
    if (pid < 0) return;
    {
        std::lock_guard<std::mutex> lk(mu_);
        children_.insert(pid);
    }
    // A reader thread keeps the producer going while the sender holds back / paces (bounded queue).
    struct Queue {
        std::mutex m;
        std::condition_variable cv;
        std::deque<std::vector<char>> d;
        size_t bytes = 0;
        bool eof = false, stop = false;
    } q;
    std::thread reader([&] {
        std::vector<char> b(64 * 1024);
        for (;;) {
            const ssize_t n = read(out, b.data(), b.size());
            if (n < 0 && errno == EINTR) continue;
            std::unique_lock<std::mutex> l(q.m);
            if (n <= 0) break;
            q.cv.wait(l, [&] { return q.bytes < (64u << 20) || q.stop; });
            if (q.stop) break;
            q.d.emplace_back(b.begin(), b.begin() + n);
            q.bytes += size_t(n);
            q.cv.notify_all();
        }
        std::lock_guard<std::mutex> l(q.m);
        q.eof = true;
        q.cv.notify_all();
    });
    const double hold = live_prebuffer(p);  // live: seconds held back before the first byte goes out
    const auto t0 = std::chrono::steady_clock::now();
    TsPacer pacer;  // exactly real time, like a broadcast (live: after the hold, see live_prebuffer)
    pacer.on = p.live && p.mime == "video/mpeg";  // files: as fast as the TV takes them (see TsPacer)
    while (running_) {
        std::vector<char> chunk;
        {
            std::unique_lock<std::mutex> l(q.m);
            q.cv.wait_for(l, std::chrono::milliseconds(200), [&] { return !q.d.empty() || q.eof; });
            if (q.d.empty()) {
                if (q.eof) break;
                continue;
            }
            if (hold > 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < hold) {
                l.unlock();
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                continue;
            }
            chunk = std::move(q.d.front());
            q.d.pop_front();
            q.bytes -= chunk.size();
            q.cv.notify_all();
        }
        bool ok = true;
        for (size_t o = 0; o < chunk.size() && ok; o += kSlice) {  // small slices: an even flow, not bursts
            const size_t n = std::min(kSlice, chunk.size() - o);
            pacer.scan(chunk.data() + o, n);
            ok = pacer.wait(running_) && send_all(fd, chunk.data() + o, n);
        }
        if (!ok) break;  // stopped / TV closed the connection
    }
    {
        std::lock_guard<std::mutex> l(q.m);
        q.stop = true;
        q.cv.notify_all();
    }
    terminate_process(pid);  // (ends a blocking read in the reader)
    reader.join();
    close(out);
    wait_process(pid);
    std::lock_guard<std::mutex> lk(mu_);
    children_.erase(pid);
}

// ------------------------------------------------------------------ shared streams (several TVs) ---
namespace {
constexpr long long kChunk = 256 * 1024;
constexpr long long kKeepHistory = 48ll << 20;  // bytes kept from the start so late joiners still get the beginning
constexpr long long kMaxAhead = 96ll << 20;     // producer waits when the slowest TV lags this much behind
constexpr auto kJoinWindow = std::chrono::seconds(20);  // TVs connecting this long after the start get byte 0
constexpr auto kLinger = std::chrono::seconds(6);       // keep the process this long after the last TV left (reconnects)
}  // namespace

void HttpServer::serve_shared(int fd, const Plan& p, double ss, const std::string& key) {
    std::shared_ptr<Shared> sh;
    int me = 0;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = shared_.find(key);
        if (it != shared_.end()) {
            std::lock_guard<std::mutex> sl(it->second->m);
            if (!it->second->dead) sh = it->second;
        }
        bool fresh = !sh;
        if (fresh) {
            sh = std::make_shared<Shared>();
            sh->created = std::chrono::steady_clock::now();
            shared_[key] = sh;
        }
        std::lock_guard<std::mutex> sl(sh->m);
        me = sh->next_reader++;
        sh->readers[me] = sh->base;
        if (fresh) {
            ++producers_;
            std::thread(&HttpServer::produce, this, sh, stream_command(p, ss), key).detach();
        }
    }
    http_log("  shared stream " + key + ": reader " + std::to_string(me));

    std::vector<char> out;
    TsPacer pacer;  // exactly real time, like a broadcast (live: after the hold, see live_prebuffer)
    pacer.on = p.live && p.mime == "video/mpeg";  // files: as fast as the TV takes them (see TsPacer)
    std::unique_lock<std::mutex> sl(sh->m);
    long long pos = sh->readers[me];
    // live: hold back the first seconds (see live_prebuffer) – they collect in the shared chunks meanwhile
    if (const double pre = live_prebuffer(p); pre > 0)
        sh->cv.wait_until(sl, sh->created + std::chrono::milliseconds(long(pre * 1000)), [&] { return sh->dead || !running_; });
    while (running_) {
        sh->cv.wait(sl, [&] { return pos < sh->end || sh->eof || sh->dead || !running_; });
        if (pos >= sh->end) break;  // finished or stopped
        if (pos < sh->base) pos = sh->base;  // (fell out of the kept range – cannot happen while registered)
        // locate the chunk holding `pos`
        long long off = sh->base;
        size_t i = 0;
        while (i < sh->chunks.size() && off + (long long)sh->chunks[i].size() <= pos) off += (long long)sh->chunks[i++].size();
        if (i >= sh->chunks.size()) break;
        const auto& c = sh->chunks[i];
        out.assign(c.begin() + (pos - off), c.end());
        sl.unlock();
        bool ok = true;
        for (size_t o = 0; o < out.size() && ok; o += kSlice) {  // small slices: an even flow, not bursts
            const size_t n = std::min(kSlice, out.size() - o);
            pacer.scan(out.data() + o, n);
            ok = pacer.wait(running_) && send_all(fd, out.data() + o, n);
        }
        sl.lock();
        if (!ok) break;  // this TV closed the connection
        pos += (long long)out.size();
        sh->readers[me] = pos;
        sh->cv.notify_all();  // the producer may wait for the slowest reader
    }
    sh->readers.erase(me);
    sh->last_left = std::chrono::steady_clock::now();
    sh->cv.notify_all();
}

void HttpServer::produce(std::shared_ptr<Shared> sh, std::vector<std::string> args, std::string key) {
    int out = -1;
    pid_t pid = spawn_reader(args, out, cache_dir() + "/ffmpeg.log");
    if (pid >= 0) {
        std::lock_guard<std::mutex> lk(mu_);
        children_.insert(pid);
    }
    std::vector<char> buf((size_t)kChunk);
    while (pid >= 0 && running_) {
        {   // back-pressure: wait for the slowest TV; with no TV at all, give up after the linger time
            std::unique_lock<std::mutex> sl(sh->m);
            for (;;) {
                if (sh->dead || !running_) break;
                if (sh->readers.empty()) {
                    auto now = std::chrono::steady_clock::now();
                    if (now - sh->last_left > kLinger && now - sh->created > kLinger) { sh->dead = true; break; }
                    sh->cv.wait_for(sl, std::chrono::milliseconds(500));
                    continue;
                }
                long long slowest = sh->end;
                for (auto& [id, p] : sh->readers) slowest = std::min(slowest, p);
                if (sh->end - slowest < kMaxAhead) break;
                sh->cv.wait_for(sl, std::chrono::milliseconds(500));
            }
            if (sh->dead) break;
        }
        ssize_t n = read(out, buf.data(), buf.size());
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        std::lock_guard<std::mutex> sl(sh->m);
        sh->chunks.emplace_back(buf.begin(), buf.begin() + n);
        sh->end += n;
        // drop what every TV has read – but keep the beginning for TVs that are still about to connect
        const bool joining = std::chrono::steady_clock::now() - sh->created < kJoinWindow;
        long long slowest = sh->end;
        for (auto& [id, p] : sh->readers) slowest = std::min(slowest, p);
        while (!sh->chunks.empty() && sh->base + (long long)sh->chunks.front().size() <= slowest &&
               (!joining || sh->end - sh->base > kKeepHistory)) {
            sh->base += (long long)sh->chunks.front().size();
            sh->chunks.pop_front();
        }
        sh->cv.notify_all();
    }
    if (pid >= 0) {
        close(out);
        terminate_process(pid);
        wait_process(pid);
    }
    {
        std::lock_guard<std::mutex> sl(sh->m);
        sh->eof = true;
        sh->dead = true;
        sh->cv.notify_all();
    }
    http_log("  shared stream " + key + " ended");
    std::lock_guard<std::mutex> lk(mu_);
    if (pid >= 0) children_.erase(pid);
    auto it = shared_.find(key);
    if (it != shared_.end() && it->second == sh) shared_.erase(it);
    --producers_;
    producers_cv_.notify_all();
}

}  // namespace visualtv
