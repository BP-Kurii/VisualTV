// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "pcsound.hpp"

#include "util.hpp"

#include <atomic>
#include <chrono>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <mutex>
#endif

namespace visualtv {

#ifdef _WIN32
namespace {
std::atomic<bool> g_mute{true};
const char* kPipe = "\\\\.\\pipe\\visualtv-pcsound";
const char* kPipeMute = "\\\\.\\pipe\\visualtv-pcsound-mute";

bool pipe_exists() {
    if (WaitNamedPipeA(kPipe, 1)) return true;
    return GetLastError() == ERROR_SEM_TIMEOUT;  // exists, just no free instance at this moment
}

void ensure_server() {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    if (pipe_exists()) return;
    int fd = -1;
    if (spawn_reader({sibling_executable("visualtv-audio"), "--serve"}, fd, cache_dir() + "/pcsound.log") <= 0) return;
    if (fd >= 0) _close(fd);
    for (int i = 0; i < 60 && !pipe_exists(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
}

std::string mix_rate() {
    static std::string rate;
    static std::once_flag once;
    std::call_once(once, [] {
        std::string out;
        run_capture({sibling_executable("visualtv-audio"), "--format"}, out);
        rate = std::atoi(out.c_str()) > 0 ? trim(out) : "48000";
    });
    return rate;
}
}  // namespace

std::vector<std::string> pc_sound_input_args() {
    ensure_server();
    return {"-f", "f32le", "-ar", mix_rate(), "-ac", "2", "-i", g_mute ? kPipeMute : kPipe};
}
void set_pc_sound_mute(bool on) { g_mute = on; }
bool pc_sound_mute_supported() { return true; }
void pc_sound_restore() {
    std::string out;
    run_capture({sibling_executable("visualtv-audio"), "--unmute"}, out);
}
#else
std::vector<std::string> pc_sound_input_args() {
    std::string sink;
    run_capture({"pactl", "get-default-sink"}, sink);  // monitor of the default output = everything the PC plays
    const std::string mon = trim(sink).empty() ? "default" : trim(sink) + ".monitor";
    return {"-f", "pulse", "-fragment_size", "4096", "-i", mon};
}
void set_pc_sound_mute(bool) {}
bool pc_sound_mute_supported() { return false; }
void pc_sound_restore() {}
#endif

}  // namespace visualtv
