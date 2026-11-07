// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "cast.hpp"
#include "group_sync.hpp"
#include "net.hpp"
#include "util.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace lgcast {

// SetAVTransportURI (some renderers refuse a new URI while busy: stop and try again)
static Renderer::Result load_uri(Renderer& tv, const std::string& url, const std::string& didl) {
    auto r = tv.set_uri(url, didl);
    if (!r.ok) {
        tv.stop();
        usleep(500 * 1000);
        r = tv.set_uri(url, didl);
    }
    return r;
}

// Play – while the TV still opens the stream it answers 701 "Transition not available"; live sources need a
// moment for their first data (screen capture, radio). Keep asking for up to ~12 s.
static Renderer::Result start_play(Renderer& tv) {
    auto r = tv.play();
    for (int i = 0; !r.ok && i < 24; ++i) {
        if (i > 0 && r.error.find("701") == std::string::npos) break;
        usleep(500 * 1000);
        r = tv.play();
    }
    return r;
}

Renderer::Result cast_plan(Renderer& tv, HttpServer& server, const std::string& host_ip, const Plan& plan,
                           double offset, std::string* url_out) {
    Plan p = plan;
    std::string url = "http://" + host_ip + ":" + std::to_string(server.port()) + server.add(p);
    if (is_streamed(p) && offset > 0) {
        url += "?ss=" + std::to_string((long)offset);
        if (p.duration > 0) p.duration = std::max(0.0, p.duration - offset);
    }
    if (url_out) *url_out = url;
    std::string didl = didl_metadata(p, url, display_name(p.source));
    auto r = load_uri(tv, url, didl);
    if (!r.ok) return r;
    return start_play(tv);
}

std::vector<Renderer::Result> cast_group(const std::vector<Renderer*>& tvs, HttpServer& server, const Plan& plan,
                                         double offset, std::string* url_out) {
    static std::atomic<int> group_id{0};
    Plan p = plan;
    const std::string path = server.add(p);
    std::string query;
    if (is_streamed(p)) {
        if (offset > 0) query = "ss=" + std::to_string((long)offset);
        if (p.duration > 0 && offset > 0) p.duration = std::max(0.0, p.duration - offset);
        query += std::string(query.empty() ? "" : "&") + "grp=" + std::to_string(++group_id);  // one shared process
    }
    std::vector<std::string> urls;
    for (Renderer* tv : tvs)
        urls.push_back("http://" + local_ip_for(tv->device().ip) + ":" + std::to_string(server.port()) + path +
                       (query.empty() ? "" : "?" + query));
    if (url_out && !urls.empty()) *url_out = urls[0];
    std::vector<Renderer::Result> res(tvs.size());
    auto each = [&](auto fn) {  // the same step on every TV at the same time
        std::vector<std::thread> th;
        for (size_t i = 0; i < tvs.size(); ++i) th.emplace_back([&, i] { fn(i); });
        for (auto& t : th) t.join();
    };
    // first every TV gets the URI (that is when they connect and buffer), then all start together
    each([&](size_t i) {
        // a device that is still playing may start the new URI right away (gmediarender and some TVs do):
        // stop it first, so that every device really waits for Play
        const std::string st = tvs[i]->transport_state();
        if (st == "PLAYING" || st == "PAUSED_PLAYBACK" || st == "TRANSITIONING") tvs[i]->stop();
        res[i] = load_uri(*tvs[i], urls[i], didl_metadata(p, urls[i], display_name(p.source)));
    });
    // devices that start faster get Play later (learned offsets), so all reach position 0 together
    const bool live = is_streamed(p);
    std::vector<double> delay(tvs.size(), 0);
    for (size_t i = 0; i < tvs.size(); ++i)
        if (res[i].ok) delay[i] = start_offset(tvs[i]->device().friendly_name, live).value_or(0);
    const double t0 = sync_clock();
    each([&](size_t i) {
        if (!res[i].ok) return;
        if (delay[i] > 0) std::this_thread::sleep_for(std::chrono::duration<double>(std::max(0.0, t0 + delay[i] - sync_clock())));
        res[i] = start_play(*tvs[i]);
        if (res[i].ok) note_play_sent(tvs[i]->device().friendly_name, live);
    });
    return res;
}

std::vector<std::string> expand_media_paths(const std::vector<std::string>& paths) {
    std::vector<std::string> out;
    for (const auto& path : paths) {
        if (is_live_source(path)) {  // radio URL / PC sound: as is
            out.push_back(path);
            continue;
        }
        struct stat st{};
        if (::stat(path.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            std::vector<std::string> files;
            if (DIR* d = opendir(path.c_str())) {
                while (dirent* e = readdir(d)) {
                    std::string name = e->d_name;
                    if (name.empty() || name[0] == '.') continue;
                    std::string full = path + (ends_with(path, "/") ? "" : "/") + name;
                    struct stat fst{};
                    if (::stat(full.c_str(), &fst) == 0 && S_ISREG(fst.st_mode) && is_media_file(full))
                        files.push_back(full);
                }
                closedir(d);
            }
            std::sort(files.begin(), files.end(), [](const std::string& a, const std::string& b) {
                return lower(a) < lower(b);
            });
            out.insert(out.end(), files.begin(), files.end());
        } else if (S_ISREG(st.st_mode)) {
            out.push_back(path);
        }
    }
    return out;
}

std::string fetch_problem_hint(const std::string& tv_name, const std::string& pc_ip, int port) {
    return tv_name + " holt den Stream nicht ab – er erreicht den PC unter " + pc_ip + ":" + std::to_string(port) +
           " nicht. Vermutlich blockiert die Firewall des PCs den Port " + std::to_string(port) +
           "/TCP, ein VPN sperrt den Zugriff aufs lokale Netz, oder das Firmennetz trennt Fernseher und PC.";
}

}  // namespace lgcast
