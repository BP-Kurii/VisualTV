// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "group_sync.hpp"
#include "renderer.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <thread>

namespace lgcast {

namespace {
using Clock = std::chrono::steady_clock;
double now_s() { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); }

// sleep that a cancel request cuts short
void wait_s(double secs, const std::atomic<bool>* cancel) {
    const double until = now_s() + secs;
    while (now_s() < until && !(cancel && *cancel))
        std::this_thread::sleep_for(std::chrono::duration<double>(std::min(0.02, std::max(0.0, until - now_s()))));
}

// When (on our clock) did this TV's position 0 pass? position(t) = t - start. With whole-second reports the
// smallest (t - rel) is reached right after the counter ticks, so the minimum over ~1.5 s of samples is the start.
std::optional<double> measure_start(const DeviceInfo& dev, double window, const std::atomic<bool>* cancel) {
    Renderer tv(dev);
    double best = 1e18, first_rel = -1, last_rel = -1;
    int n = 0;
    const double until = now_s() + window;
    while (now_s() < until) {
        if (cancel && *cancel) return std::nullopt;
        const double a = now_s();
        auto p = tv.position();
        const double b = now_s();
        if (!p || p->rel < 0) { std::this_thread::sleep_for(std::chrono::milliseconds(100)); continue; }
        if (b - a > 0.4) continue;  // a slow answer says little about *when* the position was taken
        if (first_rel < 0) first_rel = p->rel;
        last_rel = p->rel;
        best = std::min(best, 0.5 * (a + b) - p->rel);
        ++n;
        std::this_thread::sleep_for(std::chrono::milliseconds(35));
    }
    // the position must have moved (paused / still buffering TVs can't be measured)
    if (n < 5 || last_rel <= first_rel) return std::nullopt;
    return best;
}

std::vector<std::optional<double>> measure_all(const std::vector<DeviceInfo>& tvs, const std::atomic<bool>* cancel) {
    std::vector<std::optional<double>> start(tvs.size());
    std::vector<std::thread> th;
    for (size_t i = 0; i < tvs.size(); ++i) th.emplace_back([&, i] { start[i] = measure_start(tvs[i], 1.6, cancel); });
    for (auto& t : th) t.join();
    return start;
}

std::mutex g_lat_mu;
std::map<std::string, double> g_offset;  // "name|live" / "name|file" → seconds to send Play later
std::map<std::string, std::string> g_fresh;  // device name → key, for devices just started by cast_group
std::string lat_key(const std::string& name, bool live) { return name + (live ? "|live" : "|file"); }
}  // namespace

double sync_clock() { return now_s(); }

std::optional<double> start_offset(const std::string& device_name, bool live) {
    std::lock_guard<std::mutex> lk(g_lat_mu);
    auto it = g_offset.find(lat_key(device_name, live));
    if (it == g_offset.end()) return std::nullopt;
    return it->second;
}

void set_start_offset(const std::string& device_name, bool live, double seconds) {
    std::lock_guard<std::mutex> lk(g_lat_mu);
    g_offset[lat_key(device_name, live)] = seconds;
}

void note_play_sent(const std::string& device_name, bool live) {
    std::lock_guard<std::mutex> lk(g_lat_mu);
    g_fresh[device_name] = lat_key(device_name, live);
}

void forget_play_times() {
    std::lock_guard<std::mutex> lk(g_lat_mu);
    g_fresh.clear();
}

SyncReport sync_group(const std::vector<DeviceInfo>& tvs, double tolerance, int max_rounds, const std::atomic<bool>* cancel) {
    SyncReport rep;
    rep.lag.assign(tvs.size(), -1);
    for (int round = 0; round <= max_rounds; ++round) {
        auto start = measure_all(tvs, cancel);
        if (cancel && *cancel) { rep.note = "abgebrochen"; return rep; }
        // the TV that started last is the reference: the others are ahead and wait for it
        double latest = -1e18;
        int measured = 0;
        for (auto& s : start) if (s) { latest = std::max(latest, *s); ++measured; }
        if (measured < 2) {
            rep.note = "Synchronisation nicht möglich – die Fernseher melden keine laufende Position";
            return rep;
        }
        double earliest = latest;
        for (size_t i = 0; i < tvs.size(); ++i)
            if (start[i]) {
                rep.lag[i] = latest - *start[i];  // here: lead ahead of the latest TV
                earliest = std::min(earliest, *start[i]);
            }
        rep.spread = latest - earliest;
        if (round == 0) {  // right after a fresh start: whoever is ahead gets Play that much later next time
            std::lock_guard<std::mutex> lk(g_lat_mu);
            bool all_fresh = true;
            for (auto& d : tvs) all_fresh = all_fresh && g_fresh.count(d.friendly_name);
            if (all_fresh) {
                double lo = 1e18;
                for (size_t i = 0; i < tvs.size(); ++i) {
                    double& o = g_offset[g_fresh[tvs[i].friendly_name]];
                    if (start[i]) {
                        const double lead = latest - *start[i];  // big: take it fully; small: damped (TVs jitter)
                        o = std::min(8.0, std::max(0.0, o + (lead > 1.0 ? 1.0 : 0.6) * lead));
                    }
                    lo = std::min(lo, o);
                }
                for (auto& d : tvs) g_offset[g_fresh[d.friendly_name]] -= lo;  // the slowest one gets Play first
            }
            for (auto& d : tvs) g_fresh.erase(d.friendly_name);
        }
        if (rep.spread <= tolerance || round == max_rounds) break;

        // pause every TV that is ahead for exactly its lead, all at the same time
        std::vector<std::thread> th;
        for (size_t i = 0; i < tvs.size(); ++i) {
            if (!start[i]) continue;
            const double lead = std::min(15.0, latest - *start[i]);
            if (lead <= tolerance * 0.5) continue;
            th.emplace_back([dev = tvs[i], lead, cancel] {
                Renderer tv(dev);
                const double t0 = now_s();
                if (!tv.pause().ok) return;
                // the time the pause request took counts towards the wait (play takes about as long again)
                const double left = lead - (now_s() - t0) * 0.5;
                if (left > 0) wait_s(left, cancel);
                tv.play();  // (also when cancelled: never leave a TV paused)
            });
        }
        for (auto& t : th) t.join();
        rep.rounds = round + 1;
        wait_s(1.5, cancel);  // let them settle before measuring again
    }
    // report: seconds each TV is behind the earliest
    rep.ok = rep.spread >= 0 && rep.spread <= tolerance;
    double maxLead = 0;
    for (double l : rep.lag) maxLead = std::max(maxLead, l);
    for (double& l : rep.lag) if (l >= 0) l = maxLead - l;
    char b[160];
    if (rep.ok) std::snprintf(b, sizeof b, "Synchron: %zu Geräte, Abweichung %.2f s", tvs.size(), rep.spread);
    else std::snprintf(b, sizeof b, "Nicht ganz synchron: Abweichung %.2f s", rep.spread);
    rep.note = b;
    return rep;
}

}  // namespace lgcast
