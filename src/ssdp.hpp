// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <optional>
#include <string>
#include <vector>

namespace visualtv {

struct DeviceInfo {
    std::string location;       // URL of the device description
    std::string ip;
    std::string friendly_name;
    std::string model;
    std::string av_control;     // AVTransport control URL (absolute)
    std::string rc_control;     // RenderingControl control URL (absolute)
    std::string cm_control;     // ConnectionManager control URL (absolute)
};

// Search the LAN for UPnP/DLNA MediaRenderers.
std::vector<DeviceInfo> discover(int timeout_ms = 2500);
// Load a renderer directly from its description URL.
std::optional<DeviceInfo> load_device(const std::string& location, int timeout_ms = 3000);

// Find a renderer at a known address without network-wide search (other subnet, VPN, multicast blocked):
// IP, host name, "host:port" or a description URL. Asks the device itself (unicast SSDP), then tries the
// description URLs of common TVs. On failure `error` says why (German, for the user).
struct ProbeResult {
    std::optional<DeviceInfo> device;
    std::string error;
};
ProbeResult probe_device(const std::string& address, int timeout_ms = 2000);

}  // namespace visualtv
