// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Amazon Fire TV (and other Android TV devices) remote control over ADB (network debugging, port 5555).
// Needs the `adb` tool and "ADB debugging" switched on at the device; the first connection has to be
// confirmed on the TV ("Allow USB debugging?"). Found in the LAN via DIAL (SSDP).
#include <string>
#include <utility>
#include <vector>

namespace visualtv::firetv {

struct Device {
    std::string ip, name, model;
};
std::vector<Device> discover(int timeout_ms = 2500);  // Amazon devices announcing DIAL

// "device" (ready), "unauthorized" (confirm on the TV), "offline", "" (not connected / no adb)
std::string connect(const std::string& ip);
bool adb_available();

bool key(const std::string& ip, const std::string& keycode);  // e.g. "KEYCODE_DPAD_UP"
bool text(const std::string& ip, const std::string& s);       // types into the focused field
bool launch(const std::string& ip, const std::string& package);
bool sleep(const std::string& ip);
bool wake(const std::string& ip);
std::string screenshot_png(const std::string& ip);  // PNG bytes ("" on error; protected video is black)
// highest picture height the connected TV accepts (from the TV's HDMI data as the stick reports it), 0 = unknown
int tv_max_height(const std::string& ip);

// HDMI-CEC as the stick sees it (read from its CEC log – sends nothing to the TV).
// tv_answers: the TV (CEC address 0) answered the stick's latest queries → SIMPLINK / Anynet+ / Bravia Sync … is on
struct Cec {
    bool enabled = false;     // CEC switched on at the stick
    bool tv_answers = false;
    std::string vendor;       // TV maker from its CEC vendor id ("LG", "Samsung", …; "" = unknown)
    int hdmi_port = 0;        // TV input the stick is plugged into (from its physical address), 0 = unknown
};
Cec cec_status(const std::string& ip);

// known streaming apps that are installed: (package, display name)
std::vector<std::pair<std::string, std::string>> apps(const std::string& ip);

}  // namespace visualtv::firetv
