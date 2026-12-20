// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "icy.hpp"

#include "util.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <unistd.h>
#include <vector>

namespace visualtv {

std::string icy_stream_title(const std::string& block) {
    const std::string key = "StreamTitle='";
    const auto a = block.find(key);
    if (a == std::string::npos) return "";
    const auto start = a + key.size();
    // the value ends at "';" (titles may contain single quotes themselves)
    auto e = block.find("';", start);
    if (e == std::string::npos) e = block.find('\'', start);
    if (e == std::string::npos) e = block.size();
    std::string t = block.substr(start, e - start);
    while (!t.empty() && (t.back() == '\0' || t.back() == ' ')) t.pop_back();
    return trim(t);
}

void IcyWatcher::start(const std::string& url, Callback cb) {
    stop();
    if (!starts_with(lower(url), "http://") && !starts_with(lower(url), "https://")) return;
    stop_ = false;
    th_ = std::thread([this, url, cb] { run(url, cb); });
}

void IcyWatcher::stop() {
    stop_ = true;
    if (const long long p = pid_.exchange(-1); p > 0) terminate_process(pid_t(p));
    if (th_.joinable()) th_.join();
}

void IcyWatcher::run(std::string url, Callback cb) {
    std::string last;
    for (int attempt = 0; !stop_ && attempt < 20; ++attempt) {
        int fd = -1;
        // -D -: the response headers come first on stdout (one block per redirect), then the stream
        const pid_t pid = spawn_reader({"curl", "-s", "-N", "-L", "-H", "Icy-MetaData: 1", "-D", "-", "-A",
                                        "VisualTV/1.0 (DLNA media streamer)", url},
                                       fd, cache_dir() + "/icy.log");
        if (pid < 0) return;
        pid_ = (long long)pid;
        std::string head;          // header bytes until the stream starts
        long metaint = -1;         // audio bytes between two metadata blocks (-1: still in the headers)
        long toMeta = 0;           // audio bytes until the next metadata block
        int metaLen = -1;          // size of the block being read (-1: next byte is its length)
        std::string meta;
        bool streamed = false, noTitles = false;
        auto feed = [&](const char* p, size_t n) {  // stream bytes: skip the audio, collect the metadata blocks
            for (size_t k = 0; k < n;) {
                if (toMeta > 0) { const size_t s = std::min<size_t>(size_t(toMeta), n - k); toMeta -= long(s); k += s; continue; }
                if (metaLen < 0) {
                    metaLen = (unsigned char)p[k++] * 16;
                    meta.clear();
                    if (metaLen == 0) { metaLen = -1; toMeta = metaint; }
                    continue;
                }
                const size_t s = std::min<size_t>(size_t(metaLen) - meta.size(), n - k);
                meta.append(p + k, s);
                k += s;
                if (meta.size() == size_t(metaLen)) {
                    const std::string t = icy_stream_title(meta);
                    if (!t.empty() && t != last) { last = t; cb(t); }
                    metaLen = -1;
                    toMeta = metaint;
                }
            }
        };
        std::vector<char> buf(1 << 14);
        while (!stop_ && !noTitles) {
            const ssize_t r = ::read(fd, buf.data(), buf.size());
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) break;
            if (metaint >= 0) { streamed = true; feed(buf.data(), size_t(r)); continue; }
            head.append(buf.data(), size_t(r));
            for (auto end = head.find("\r\n\r\n"); end != std::string::npos && metaint < 0; end = head.find("\r\n\r\n")) {
                const std::string block = lower(head.substr(0, end));
                head.erase(0, end + 4);
                const auto sp = block.find(' ');  // "HTTP/1.1 302 …", "HTTP/2 302"
                const bool redirect = block.rfind("http/", 0) == 0 && sp != std::string::npos && sp + 1 < block.size() && block[sp + 1] == '3';
                if (redirect) continue;
                const auto mi = block.find("icy-metaint:");
                if (mi == std::string::npos) { noTitles = true; break; }  // this stream sends no titles
                metaint = std::atol(block.c_str() + mi + 12);
                toMeta = metaint;
                streamed = true;
                feed(head.data(), head.size());  // what came after the headers is already stream data
                head.clear();
            }
        }
        if (pid_.exchange(-1) > 0) terminate_process(pid);
        ::close(fd);
        wait_process(pid);
        if (!streamed || noTitles) return;  // no stream / no titles: don't retry
    }
}

}  // namespace visualtv
