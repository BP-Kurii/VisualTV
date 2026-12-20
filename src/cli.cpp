// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// visualtv – command line helper (diagnostics / scripting). The desktop app is visualtv-gui.
#include "cast.hpp"
#include "group_sync.hpp"
#include "remote.hpp"
#include "net.hpp"
#include "plugins.hpp"
#include "ssdp.hpp"
#include "util.hpp"
#include "i18n.hpp"
#include "plugins.hpp"

#include <atomic>
#include <csignal>
#include <memory>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

using namespace visualtv;

static volatile sig_atomic_t g_quit = 0;

static void usage() {
    std::puts(i18n::tr("cli.usage"));
}

// --tv: IP / host name / description URL → asked directly (works without network search, e.g. other subnet
// or VPN); otherwise a name from the search (part of it is enough)
static std::optional<DeviceInfo> pick_device(const std::string& tv) {
    static std::optional<std::vector<DeviceInfo>> found;
    auto search = [&]() -> std::optional<DeviceInfo> {
        if (!found) found = discover();
        for (auto& d : *found)
            if (tv.empty() || d.ip == tv || lower(d.friendly_name).find(lower(tv)) != std::string::npos) return d;
        return std::nullopt;
    };
    const bool address = !tv.empty() && (starts_with(lower(tv), "http") || tv.find('.') != std::string::npos ||
                                         tv.find(':') != std::string::npos);
    if (!address) {
        if (auto d = search()) return d;
        if (tv.empty()) return std::nullopt;
    }
    auto pr = probe_device(tv);  // (a plain word may still be a host name)
    if (pr.device) return pr.device;
    if (address && !starts_with(lower(tv), "http"))
        if (auto d = search()) return d;
    std::fprintf(stderr, "%s\n", pr.error.c_str());
    return std::nullopt;
}

static int remote_cmd(int argc, char** argv) {
    if (argc < 4) { usage(); return 1; }
    const std::string ip = argv[2], what = argv[3], arg = argc > 4 ? argv[4] : "", arg2 = argc > 5 ? argv[5] : "";
    if (what == "detect") {
        RemoteInfo r = detect_remote(ip);
        std::puts(i18n::fmt("cli.remote.detect", {r.kind == RemoteKind::None ? i18n::tr("cli.remote.none") : remote_kind_name(r.kind),
                                                  i18n::tr(r.needs_pairing ? "cli.yes" : "cli.no"),
                                                  i18n::tr(r.can_power_off ? "cli.yes" : "cli.no"), mac_for_ip(ip)}).c_str());
        return r.kind == RemoteKind::None ? 1 : 0;
    }
    if (what == "show-code") return netcast_show_key(ip) ? 0 : 1;
    if (what == "pair") { bool ok = netcast_pair(ip, arg); std::puts(i18n::tr(ok ? "cli.remote.paired" : "cli.remote.code_rejected")); return ok ? 0 : 1; }
    if (what == "screenshot") {
        std::string jpg = netcast_screenshot(ip, arg2);
        if (jpg.empty()) return 1;
        std::FILE* f = std::fopen(arg.c_str(), "wb");
        if (!f) return 1;
        std::fwrite(jpg.data(), 1, jpg.size(), f);
        std::fclose(f);
        return 0;
    }
    if (what == "off") return power_off(ip, detect_remote(ip).kind, arg) ? 0 : 1;
    if (what == "mac") { std::puts(mac_for_ip(ip).c_str()); return 0; }
    if (what == "wake") { std::string mac = arg.empty() ? mac_for_ip(ip) : arg; return wake_on_lan(mac) ? 0 : 1; }
    usage();
    return 1;
}

int main(int argc, char** argv) {
    visualtv::use_tools_dir();  // VisualTV's own ffmpeg (set up from the GUI) comes first
    visualtv::i18n::init();      // language: configured / system (language/<code>.json)
    visualtv::plugins::all();    // load plugins (and their translations) once, before threads start
    if (argc < 2) { usage(); return 1; }
    if (std::string(argv[1]) == "remote") return remote_cmd(argc, argv);
    std::string cmd = argv[1];
    std::vector<std::string> tvs;  // several --tv: the same playback on all of them, kept in sync
    int port = kDefaultPort;
    PlanOptions opts;
    std::vector<std::string> files;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--tv" && i + 1 < argc) tvs.push_back(argv[++i]);
        else if (a == "--port" && i + 1 < argc) port = std::atoi(argv[++i]);
        else if (a == "--transcode" && i + 1 < argc) {
            std::string v = argv[++i];
            opts.policy = v == "always" ? TranscodePolicy::Always : v == "never" ? TranscodePolicy::Never : TranscodePolicy::Auto;
        } else if (a == "--audio" && i + 1 < argc) {
            opts.audio_track = std::atoi(argv[++i]) - 1;
        } else if (a == "--sub" && i + 1 < argc) {
            opts.subtitle_track = std::atoi(argv[++i]) - 1;
        } else if (a == "--resolution" && i + 1 < argc) {  // (after --viz) e.g. 1920x1080
            const std::string r = argv[++i];
            const auto x = r.find('x');
            if (x != std::string::npos)
                opts.viz_args.insert(opts.viz_args.end(), {"--width", r.substr(0, x), "--height", r.substr(x + 1)});
        } else if (a == "--quality" && i + 1 < argc) {  // (after --viz) fast | balanced | high, like the app's setting
            opts.viz_args.insert(opts.viz_args.end(), {"--quality", argv[++i]});
        } else if (a == "--ramp" && i + 1 < argc) {  // (after --viz) soft start in seconds, 0 = off
            opts.viz_args.insert(opts.viz_args.end(), {"--ramp", argv[++i]});
        } else if (a == "--songinfo-online") {  // (after --viz) genre / year from MusicBrainz, radio titles included
            opts.viz_args.push_back("--songinfo-online");
        } else if (a == "--3d") {
            opts.viz_args.insert(opts.viz_args.end(), {"--stereo", "tab", "--depth", "0.7", "--width", "1920", "--height", "1080"});
        } else if (a == "--viz") {
            opts.viz_args = {"--width", "1280", "--height", "720", "--mode", "cycle", "--cycle", "20", "--title"};
            if (i + 1 < argc && argv[i + 1][0] != '-' && std::string(argv[i + 1]).find('.') == std::string::npos)
                opts.viz_args.insert(opts.viz_args.end(), {"--mode", "fixed", "--preset", argv[++i]});
        } else files.push_back(a);
    }

    if (cmd == "plugins") {
        std::string dirs;
        for (auto& d : plugins::app_dirs()) dirs += d + ", ";
        std::printf("%s\n\n", i18n::fmt("cli.plugins.dirs", {dirs, plugins::user_dir()}).c_str());
        for (const auto& p : plugins::all()) {
            std::printf("%s  %s %s  [%s]%s%s\n", p.id.c_str(), p.name.c_str(), p.version.c_str(),
                        i18n::tr(!p.loaded ? "cli.plugins.not_loaded" : p.shadowed ? "cli.plugins.shadowed" : p.enabled ? "cli.on" : "cli.off"),
                        p.user ? (std::string("  (") + i18n::tr("cli.plugins.own") + ")").c_str() : "",
                        p.error.empty() ? "" : ("  – " + p.error).c_str());
            std::printf("    %s\n", p.file.c_str());
            for (const auto& x : p.ext) {
                std::printf("    %-3s %-20s %s", i18n::tr(x.enabled ? "cli.on" : "cli.off"), plugins::type_name(x.type), x.name.c_str());
                for (const auto& q : x.params) std::printf("  %s=%s", q.id.c_str(), plugins::format_value(q, plugins::param_value(q)).c_str());
                std::printf("\n");
            }
        }
        return 0;
    }
    if (cmd == "discover") {
        auto devs = discover();
        if (devs.empty()) { std::puts(i18n::tr("cli.no_tv_found")); return 1; }
        for (auto& d : devs) std::printf("%-16s %s  (%s)\n", d.ip.c_str(), d.friendly_name.c_str(), d.model.c_str());
        return 0;
    }
    if (cmd == "info") {
        for (auto& f : expand_media_paths(files)) {
            std::string err;
            auto p = plan_media(f, opts, &err);
            if (!p) { std::printf("%s\n", i18n::fmt("cli.info.error", {f, err}).c_str()); continue; }
            std::printf("%s\n  %s\n  -> %s%s%s\n", f.c_str(), p->summary.c_str(), mode_name(p->mode).c_str(),
                        p->reason.empty() ? "" : ": ", p->reason.c_str());
            for (size_t i = 0; i < p->audio_tracks.size(); ++i)
                std::printf("  %s %s\n", int(i) == p->audio_sel ? "*" : " ",
                            i18n::fmt("cli.info.audio_track", {std::to_string(i + 1), p->audio_tracks[i].label}).c_str());
            for (size_t i = 0; i < p->subtitle_tracks.size(); ++i)
                std::printf("  %s %s\n", int(i) == p->subtitle_sel ? "*" : " ",
                            i18n::fmt("cli.info.subtitle_track", {std::to_string(i + 1), p->subtitle_tracks[i].label}).c_str());
        }
        return 0;
    }
    if (cmd != "play" && cmd != "stop") { usage(); return 1; }

    if (tvs.empty()) tvs.push_back("");
    std::vector<std::unique_ptr<Renderer>> group;
    for (auto& tv : tvs) {
        auto dev = pick_device(tv);
        if (!dev) { std::fprintf(stderr, "%s\n", i18n::fmt("cli.tv_not_found", {tv.empty() ? i18n::tr("cli.any_tv") : tv}).c_str()); return 1; }
        group.push_back(std::make_unique<Renderer>(*dev));
    }
    Renderer& r = *group[0];
    if (cmd == "stop") {
        bool ok = true;
        for (auto& g : group) ok = g->stop().ok && ok;
        return ok ? 0 : 1;
    }

    HttpServer server;
    std::string err;
    if (!server.start(port, &err) && !server.start(0, &err)) { std::fprintf(stderr, "Server: %s\n", err.c_str()); return 1; }
    std::string host = local_ip_for(r.device().ip);
    std::signal(SIGINT, [](int) { g_quit = 1; });
    std::signal(SIGTERM, [](int) { g_quit = 1; });
#ifdef SIGPIPE
    std::signal(SIGPIPE, SIG_IGN);  // (Windows has no SIGPIPE)
#endif

    auto playable = expand_media_paths(files);
    if (playable.empty()) { std::fprintf(stderr, "%s\n", i18n::tr("cli.no_playable")); return 1; }
    std::vector<Renderer*> all;
    std::vector<DeviceInfo> devs;
    for (auto& g : group) { all.push_back(g.get()); devs.push_back(g->device()); }
    if (group.size() > 1) {  // what every TV plays: the common subset of their formats
        for (size_t i = 0; i < group.size(); ++i) {
            auto pr = group[i]->action(Renderer::Service::ConnectionManager, "GetProtocolInfo", {});
            DeviceCaps c = parse_protocol_info(pr.ok ? xml_unescape(xml_tag(pr.body, "Sink").value_or("")) : "", devs[i].model);
            opts.caps = i == 0 ? c : common_caps(opts.caps, c);
        }
        std::printf("%s ", i18n::fmt("cli.tv_count", {std::to_string(group.size())}).c_str());
        for (auto& d : devs) std::printf("%s (%s)  ", d.friendly_name.c_str(), d.ip.c_str());
        std::puts("");
    }
    for (auto& f : playable) {
        if (g_quit) break;
        auto p = plan_media(f, opts, &err);
        if (!p) { std::fprintf(stderr, "%s: %s\n", f.c_str(), err.c_str()); continue; }
        std::printf("▶ %s  [%s%s%s]\n", basename_of(f).c_str(), mode_name(p->mode).c_str(), p->reason.empty() ? "" : ": ",
                    p->reason.c_str());
        std::vector<long> hits;  // media requests per TV before this item – does each TV fetch it?
        for (auto& d : devs) hits.push_back(server.media_requests_from(d.ip));
        Renderer::Result res;
        if (group.size() > 1) {
            auto rs = cast_group(all, server, *p);
            for (size_t i = 1; i < rs.size(); ++i)
                if (!rs[i].ok) hits[i] = -1;  // (not playing along: don't check)
            for (size_t i = 1; i < rs.size(); ++i)
                if (!rs[i].ok) std::fprintf(stderr, "  %s: %s\n", devs[i].friendly_name.c_str(), rs[i].error.c_str());
            res = rs[0];
        } else {
            res = cast_plan(r, server, host, *p);
        }
        if (!res.ok) { std::fprintf(stderr, "  %s\n", res.error.c_str()); continue; }
        bool started = false, synced = group.size() < 2 || p->kind == Kind::Image;
        int waited = 0, playing = 0;
        std::thread syncer;
        std::atomic<bool> stopSync{false};
        while (!g_quit) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            ++waited;
            std::string st = r.transport_state();
            if (st == "PLAYING" || st == "PAUSED_PLAYBACK") started = true;
            playing = st == "PLAYING" ? playing + 1 : 0;
            if (!synced && playing >= 2) {  // all TVs running for a moment: align them (in the background)
                synced = true;
                syncer = std::thread([devs, &stopSync, p] {
                    auto rep = sync_group(devs, 0.12, 4, &stopSync);
                    std::printf("\n  %s\n", i18n::fmt("cli.sync.report", {rep.note, std::to_string(rep.rounds + 1)}).c_str());
                    for (size_t i = 0; i < devs.size(); ++i)
                        if (rep.lag[i] >= 0) {
                            auto o = start_offset(devs[i].friendly_name, is_streamed(*p)).value_or(0);
                            char lag[32], later[32];
                            std::snprintf(lag, sizeof lag, "%+.2f", rep.lag[i]);
                            std::snprintf(later, sizeof later, "%.2f", o);
                            std::printf("    %-28s %s\n", devs[i].friendly_name.c_str(),
                                        i18n::fmt("cli.sync.offset", {lag, later}).c_str());
                        }
                });
            }
            if (waited == 8)
                for (size_t i = 0; i < devs.size(); ++i)
                    if (server.media_requests_from(devs[i].ip) == hits[i])
                        std::fprintf(stderr, "\n  %s\n", fetch_problem_hint(devs[i].friendly_name, local_ip_for(devs[i].ip),
                                                                           server.port()).c_str());
            if (p->kind == Kind::Image) { if (waited >= 8 && files.size() > 1) break; continue; }
            auto pos = r.position();
            std::printf("\r  %-16s %s / %s   ", st.c_str(), fmt_time(pos ? pos->rel : -1).c_str(),
                        fmt_time(p->duration).c_str());
            std::fflush(stdout);
            if (started && (st == "STOPPED" || st == "NO_MEDIA_PRESENT")) break;
            if (!started && waited > 45) { std::fprintf(stderr, "\n  %s\n", i18n::tr("cli.not_started")); break; }
        }
        stopSync = true;
        if (syncer.joinable()) syncer.join();
        std::puts("");
    }
    for (size_t i = 1; i < group.size(); ++i) group[i]->stop();
    r.stop();
    server.stop();
    return 0;
}
