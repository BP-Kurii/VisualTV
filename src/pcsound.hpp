// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// PC sound as an ffmpeg input. Linux: monitor of the default PulseAudio/PipeWire output (pactl).
// Windows: visualtv-audio.exe (WASAPI loopback) over a named pipe – started on demand.
#include <string>
#include <vector>

namespace visualtv {

std::vector<std::string> pc_sound_input_args();
// Windows: mute the PC speakers while the TV gets the PC sound (the TV still gets full sound). Linux: no effect.
void set_pc_sound_mute(bool on);
bool pc_sound_mute_supported();
// Windows: give the PC its sound back if a crash left it muted (call at start and at quit). Linux: nothing.
void pc_sound_restore();

}  // namespace visualtv
