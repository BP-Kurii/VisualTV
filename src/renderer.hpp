// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include "ssdp.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace visualtv {

// Thin UPnP/SOAP client for a DLNA MediaRenderer (AVTransport + RenderingControl).
class Renderer {
public:
    explicit Renderer(DeviceInfo dev) : dev_(std::move(dev)) {}
    const DeviceInfo& device() const { return dev_; }

    struct Result {
        bool ok = false;
        std::string body;
        std::string error;
    };
    enum class Service { AVTransport, RenderingControl, ConnectionManager };

    Result action(Service svc, const std::string& name,
                  const std::vector<std::pair<std::string, std::string>>& args);

    Result set_uri(const std::string& uri, const std::string& didl_metadata);
    Result play();
    Result pause();
    Result stop();
    Result seek(double seconds);

    struct Position {
        double rel = -1;
        double duration = -1;
        std::string uri;  // what the TV is actually playing (TrackURI)
    };
    std::optional<Position> position();
    std::string transport_state();  // PLAYING, PAUSED_PLAYBACK, STOPPED, TRANSITIONING, NO_MEDIA_PRESENT, "" on error

    std::optional<int> volume();
    Result set_volume(int v);
    std::optional<bool> mute();
    Result set_mute(bool m);

private:
    DeviceInfo dev_;
};

}  // namespace visualtv
