// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include "ssdp.hpp"

#include <atomic>
#include <optional>
#include <string>
#include <vector>

namespace visualtv {

// Keeps several TVs that play the same stream in step.
//
// DLNA has no clock sync, and most TVs report their position (GetPositionInfo) in whole seconds only. So each
// TV is polled quickly for ~1.5 s: the moment its counter ticks over gives its start time to within a few
// hundredths of a second (plus network jitter). TVs that are ahead are then paused for exactly their lead and
// resumed; this is repeated until all are within `tolerance`.
struct SyncReport {
    bool ok = false;               // all measured TVs within tolerance at the end
    int rounds = 0;                // correction rounds done
    double spread = -1;            // remaining difference between the earliest and the latest TV (seconds)
    std::vector<double> lag;       // per TV: seconds behind the earliest one (-1 = not measurable)
    std::string note;              // German summary for the user
};

// Start offsets: devices take different times from Play to really playing (connect, buffer, react – and that
// depends on how long they had loaded). cast_group sends Play to each device `start_offset` seconds after the
// first, sync_group measures after a fresh start who was still ahead and adds that lead to its offset – a
// feedback loop, so from the second item on all start in step. Per device and kind of item (live / file).
double sync_clock();  // seconds, the clock all of this uses
std::optional<double> start_offset(const std::string& device_name, bool live);
void set_start_offset(const std::string& device_name, bool live, double seconds);  // e.g. restored from settings
void note_play_sent(const std::string& device_name, bool live);                     // cast_group: a fresh start
void forget_play_times();  // the user paused or jumped: the next sync measures no fresh start

SyncReport sync_group(const std::vector<DeviceInfo>& tvs, double tolerance = 0.12, int max_rounds = 4,
                      const std::atomic<bool>* cancel = nullptr);

}  // namespace visualtv
