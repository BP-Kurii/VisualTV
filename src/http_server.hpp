// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include "media.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <sys/types.h>
#include <chrono>
#include <thread>

namespace visualtv {

// Minimal multi-threaded HTTP/1.1 media server for the TV:
//  - plain files with Range support (seekable)
//  - live ffmpeg streams, optionally starting at an offset (?ss=SECONDS)
//  - shared live streams (?grp=N, several TVs at once): *one* ffmpeg/visualtv-viz process whose output is fanned
//    out to every TV that requests the same item/offset/group – one transcoding, identical bytes everywhere
// Requests outside /media/ (e.g. the phone remote) go to an application handler.
struct AppRequest {
    std::string method, path, query, body, peer;
    std::map<std::string, std::string> headers;  // lower-case keys
};
struct AppResponse {
    int status = 200;
    std::string type = "application/json; charset=utf-8";
    std::string body;
};
using AppHandler = std::function<std::optional<AppResponse>(const AppRequest&)>;

class HttpServer {
public:
    void set_app_handler(AppHandler h) {
        std::lock_guard<std::mutex> lk(mu_);
        app_ = std::move(h);
    }
    ~HttpServer() { stop(); }
    bool start(int port, std::string* err);
    void stop();
    int port() const { return port_; }

    // Registers a playable item, returns the URL path ("/media/<id>/<name>").
    std::string add(const Plan& plan);
    // How many media requests came from this IP so far – tells whether a TV could reach us at all.
    long media_requests_from(const std::string& ip) {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = hits_.find(ip);
        return it == hits_.end() ? 0 : it->second;
    }

private:
    struct Request {
        std::string method, path, query;
        std::map<std::string, std::string> headers;
    };
    void accept_loop();
    void handle(int fd);
    void serve_file(int fd, const Request& rq, const Plan& p);
    void serve_stream(int fd, const Request& rq, const Plan& p);
    // one producer process, many readers; each reader starts at the oldest byte still kept
    struct Shared {
        std::mutex m;
        std::condition_variable cv;
        std::deque<std::vector<char>> chunks;
        long long base = 0, end = 0;  // absolute byte offsets: first kept byte, bytes produced so far
        bool eof = false, dead = false;
        std::map<int, long long> readers;  // reader id → next byte
        int next_reader = 1;
        std::chrono::steady_clock::time_point created, last_left;
    };
    void serve_shared(int fd, const Plan& p, double ss, const std::string& key);
    void produce(std::shared_ptr<Shared> sh, std::vector<std::string> args, std::string key);
    std::map<std::string, std::shared_ptr<Shared>> shared_;
    int producers_ = 0;
    int handlers_ = 0;   // running connection threads (stop() waits for them)
    std::condition_variable producers_cv_;
    std::string common_headers(const Plan& p) const;

    int listen_fd_ = -1;
    int port_ = 0;
    std::atomic<bool> running_{false};
    std::thread thread_;
    std::mutex mu_;
    std::map<std::string, long> hits_;  // client IP → media requests
    std::map<std::string, Plan> items_;
    std::set<pid_t> children_;
    std::set<int> clients_;
    int next_id_ = 1;
    AppHandler app_;
    void serve_app(int fd, const Request& rq, const std::string& rest, const std::string& peer);
};

}  // namespace visualtv
