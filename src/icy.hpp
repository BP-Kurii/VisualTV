// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// ICY ("Shoutcast") metadata of internet radio streams: the title playing now ("Artist - Title"). A second,
// light connection to the stream (curl with "Icy-MetaData: 1") reads the metadata blocks and reports every change.
#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace visualtv {

class IcyWatcher {
public:
    using Callback = std::function<void(const std::string& streamTitle)>;
    ~IcyWatcher() { stop(); }
    // Starts watching (http/https URLs only); the callback runs on the watcher's thread.
    void start(const std::string& url, Callback cb);
    void stop();

private:
    void run(std::string url, Callback cb);
    std::thread th_;
    std::atomic<bool> stop_{false};
    std::atomic<long long> pid_{-1};
};

// The StreamTitle of a metadata block ("StreamTitle='Artist - Title';StreamUrl='';"), "" if none.
std::string icy_stream_title(const std::string& block);

}  // namespace visualtv
