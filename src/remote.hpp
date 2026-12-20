// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Switching devices on/off and other remote-control functions beyond DLNA.
//  - LG NetCast 2012/13 (UDAP, port 8080): pairing code on the TV, keys (power off), screenshot
//  - Panasonic Viera (port 55000, SOAP): power key, no pairing (older, unencrypted models)
//  - LG webOS (3000/3001) and Samsung Tizen (8001/8002): recognised, not implemented yet (WebSocket)
//  - Wake-on-LAN for switching on (only if the device keeps its network alive in standby)
#include <string>

namespace visualtv {

enum class RemoteKind { None, VtNetcast, VtWebos, Samsung, Panasonic };

struct RemoteInfo {
    RemoteKind kind = RemoteKind::None;
    bool needs_pairing = false;  // a code has to be confirmed once
    bool can_power_off = false;  // implemented here
};

RemoteInfo detect_remote(const std::string& ip);   // probes the known ports (≈1–2 s if nothing answers)
std::string remote_kind_name(RemoteKind k);
RemoteKind remote_kind_from_name(const std::string& name);

// LG NetCast (UDAP)
bool netcast_show_key(const std::string& ip);                          // TV shows its pairing code
bool netcast_pair(const std::string& ip, const std::string& code);     // true = code accepted
bool netcast_key(const std::string& ip, const std::string& code, int key);  // re-pairs (hello) if needed
std::string netcast_screenshot(const std::string& ip, const std::string& code);  // JPEG bytes, "" on error
bool netcast_unpair(const std::string& ip);
constexpr int kNetcastPower = 1;

// Panasonic Viera
bool panasonic_key(const std::string& ip, const std::string& key);  // e.g. "NRC_POWER-ONOFF"

// Wake-on-LAN
std::string mac_for_ip(const std::string& ip);  // from the ARP table ("" if unknown)
bool wake_on_lan(const std::string& mac);       // magic packet as broadcast
bool power_off(const std::string& ip, RemoteKind kind, const std::string& code);

}  // namespace visualtv
