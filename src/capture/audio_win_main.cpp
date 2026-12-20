// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// visualtv-audio.exe – PC sound on Windows (the counterpart of PulseAudio's "monitor" on Linux).
//
// Records what the PC plays via WASAPI loopback (built into Windows, nothing to install) and hands it out as
// raw PCM (32-bit float, stereo, the device's sample rate) over named pipes, which ffmpeg reads like a file:
//
//   \\.\pipe\visualtv-pcsound        PC keeps playing
//   \\.\pipe\visualtv-pcsound-mute   PC speakers muted while at least one such reader is connected
//
// Loopback taps the mix *before* the master volume/mute, so the TV still gets full sound while the PC is muted.
// Each reader gets its own capture (TV stream and the preview in the window can read at the same time).
// While nothing plays Windows delivers no data – silence is filled in so the stream to the TV keeps going.
//
//   visualtv-audio --serve     run the pipe server (started by VisualTV on demand; one instance per user session)
//   visualtv-audio --format    print the sample rate ffmpeg has to be told ("48000")
//   visualtv-audio --unmute    undo a mute left behind by a crash (marker file in the cache)
#include <windows.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

template <class T> struct Com {  // tiny COM smart pointer
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

std::wstring marker_path() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, DWORD(std::size(buf)));
    std::wstring dir = (n > 0 && n < std::size(buf)) ? std::wstring(buf, n) : L".";
    dir += L"\\visualtv";
    CreateDirectoryW(dir.c_str(), nullptr);
    dir += L"\\cache";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\pcsound-muted";
}

bool endpoint_volume(Com<IAudioEndpointVolume>& vol) {
    Com<IMMDeviceEnumerator> en;
    Com<IMMDevice> dev;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)))
        return false;
    if (FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev))) return false;
    return SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&vol));
}

// ---- muting the PC while "-mute" readers are connected ----
std::mutex g_mute_mu;
int g_mute_readers = 0;
BOOL g_was_muted = FALSE;

void mute_reader(bool add) {
    std::lock_guard<std::mutex> lk(g_mute_mu);
    Com<IAudioEndpointVolume> vol;
    if (add) {
        if (g_mute_readers++ == 0 && endpoint_volume(vol)) {
            vol->GetMute(&g_was_muted);
            if (!g_was_muted) {
                vol->SetMute(TRUE, nullptr);
                // marker: if VisualTV is ended hard now, the next start gives the PC its sound back
                HANDLE f = CreateFileW(marker_path().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
                if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
            }
        }
    } else if (g_mute_readers > 0 && --g_mute_readers == 0) {
        if (!g_was_muted && endpoint_volume(vol)) vol->SetMute(FALSE, nullptr);
        DeleteFileW(marker_path().c_str());
    }
}

void unmute_if_left_behind() {
    const std::wstring m = marker_path();
    if (GetFileAttributesW(m.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    Com<IAudioEndpointVolume> vol;
    if (endpoint_volume(vol)) vol->SetMute(FALSE, nullptr);
    DeleteFileW(m.c_str());
}

// ---- capture ----
struct Format {
    int rate = 48000, channels = 2, bits = 32;
    bool is_float = true;
};

Format describe(const WAVEFORMATEX* wf) {
    Format f;
    f.rate = int(wf->nSamplesPerSec);
    f.channels = wf->nChannels;
    f.bits = wf->wBitsPerSample;
    f.is_float = wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf);
        // KSDATAFORMAT_SUBTYPE_IEEE_FLOAT (only declared in MinGW's headers)
        static const GUID kFloat = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
        f.is_float = IsEqualGUID(ext->SubFormat, kFloat);
        if (ext->Samples.wValidBitsPerSample) f.bits = wf->wBitsPerSample;  // container size decides the layout
    }
    return f;
}

float sample(const BYTE* p, const Format& f) {
    if (f.is_float) return f.bits == 64 ? float(*reinterpret_cast<const double*>(p)) : *reinterpret_cast<const float*>(p);
    switch (f.bits) {
    case 16: return *reinterpret_cast<const int16_t*>(p) / 32768.f;
    case 24: return float(int32_t(uint32_t(p[0]) << 8 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 24)) / 2147483648.f;
    case 32: return *reinterpret_cast<const int32_t*>(p) / 2147483648.f;
    default: return 0.f;
    }
}

bool write_all(HANDLE pipe, const void* data, size_t len) {
    const char* p = static_cast<const char*>(data);
    while (len > 0) {
        DWORD n = 0;
        if (!WriteFile(pipe, p, DWORD(std::min<size_t>(len, 1 << 16)), &n, nullptr) || n == 0) return false;
        p += n;
        len -= n;
    }
    return true;
}

// one reader: capture until the pipe breaks (the reader closed it)
void serve_reader(HANDLE pipe, bool mute) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    {
        Com<IMMDeviceEnumerator> en;
        Com<IMMDevice> dev;
        Com<IAudioClient> client;
        Com<IAudioCaptureClient> cap;
        WAVEFORMATEX* wf = nullptr;
        // step by step, so the log (pcsound.log) says what failed
        const char* step = "";
        auto check = [&](HRESULT hr, const char* what) {
            if (FAILED(hr)) { step = what; std::fprintf(stderr, "visualtv-audio: %s failed (0x%08lx)\n", what, (unsigned long)hr); }
            return SUCCEEDED(hr);
        };
        bool ok = check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en), "MMDeviceEnumerator") &&
                  check(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev), "default output device") &&
                  check(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client), "IAudioClient") &&
                  check(client->GetMixFormat(&wf), "GetMixFormat") &&
                  check(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000 /* 200 ms */, 0, wf, nullptr), "Initialize (Loopback)") &&
                  check(client->GetService(__uuidof(IAudioCaptureClient), (void**)&cap), "IAudioCaptureClient") &&
                  check(client->Start(), "Start");
        (void)step;
        if (ok) {
            const Format f = describe(wf);
            const int bpf = wf->nBlockAlign, bps = f.bits / 8;
            if (mute) mute_reader(true);
            std::vector<float> out;
            const auto t0 = std::chrono::steady_clock::now();
            long long written = 0;  // frames handed out so far (real + filled-in silence)
            bool alive = true;
            while (alive) {
                UINT32 packet = 0;
                bool got = false;
                while (alive && SUCCEEDED(cap->GetNextPacketSize(&packet)) && packet > 0) {
                    BYTE* data = nullptr;
                    UINT32 frames = 0;
                    DWORD flags = 0;
                    if (FAILED(cap->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) { alive = false; break; }
                    out.assign(size_t(frames) * 2, 0.f);
                    if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT))
                        for (UINT32 i = 0; i < frames; ++i) {  // to stereo float: first two channels (mono → both)
                            const BYTE* fr = data + size_t(i) * bpf;
                            const float l = sample(fr, f), r = f.channels > 1 ? sample(fr + bps, f) : l;
                            out[2 * i] = l;
                            out[2 * i + 1] = r;
                        }
                    cap->ReleaseBuffer(frames);
                    alive = write_all(pipe, out.data(), out.size() * sizeof(float));
                    written += frames;
                    got = true;
                }
                if (!alive) break;
                // nothing playing: Windows sends nothing – fill in silence so the stream keeps its pace
                const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                const long long expected = (long long)(secs * f.rate), lag = expected - written;
                if (!got && lag > f.rate / 25) {  // > 40 ms behind
                    out.assign(size_t(lag) * 2, 0.f);
                    alive = write_all(pipe, out.data(), out.size() * sizeof(float));
                    written += lag;
                }
                Sleep(10);
            }
            client->Stop();
            if (mute) mute_reader(false);
        }
        else if (GetEnvironmentVariableA("VISUALTV_AUDIO_FAKE", nullptr, 0) > 0) {
            // test aid (e.g. under Wine, which has no loopback): 440 Hz tone at real-time pace, same format
            std::vector<float> out(480 * 2);
            const auto t0 = std::chrono::steady_clock::now();
            long long written = 0;
            for (bool alive = true; alive;) {
                const long long expected = (long long)(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 48000);
                while (alive && written + 480 <= expected) {
                    for (int i = 0; i < 480; ++i) out[2 * i] = out[2 * i + 1] = 0.3f * float(std::sin(2 * 3.14159265 * 440 * double(written + i) / 48000));
                    alive = write_all(pipe, out.data(), out.size() * sizeof(float));
                    written += 480;
                }
                Sleep(10);
            }
        }
        if (wf) CoTaskMemFree(wf);
    }
    FlushFileBuffers(pipe);
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    CoUninitialize();
}

// accept readers on one pipe name forever; false if another visualtv-audio already serves it
bool serve_pipe(const wchar_t* name, bool mute) {
    bool first = true;
    for (;;) {
        HANDLE h = CreateNamedPipeW(name, PIPE_ACCESS_OUTBOUND | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                                    PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, PIPE_UNLIMITED_INSTANCES,
                                    1 << 16, 1 << 16, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            if (first) return false;
            Sleep(200);
            continue;
        }
        first = false;
        if (ConnectNamedPipe(h, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED) std::thread(serve_reader, h, mute).detach();
        else CloseHandle(h);
    }
}

int mix_rate() {
    Com<IMMDeviceEnumerator> en;
    Com<IMMDevice> dev;
    Com<IAudioClient> client;
    WAVEFORMATEX* wf = nullptr;
    int rate = 48000;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)) &&
        SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) &&
        SUCCEEDED(dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client)) && SUCCEEDED(client->GetMixFormat(&wf))) {
        rate = int(wf->nSamplesPerSec);
        CoTaskMemFree(wf);
    }
    return rate;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (mode == "--format") {
        std::printf("%d\n", mix_rate());
        return 0;
    }
    if (mode == "--unmute") {
        unmute_if_left_behind();
        return 0;
    }
    if (mode != "--serve") {
        std::fprintf(stderr, "visualtv-audio --serve | --format | --unmute\n");
        return 2;
    }
    // already served (another VisualTV / CLI started it)? then this instance is not needed
    if (WaitNamedPipeW(L"\\\\.\\pipe\\visualtv-pcsound", 1) || GetLastError() == ERROR_SEM_TIMEOUT) return 0;
    unmute_if_left_behind();
    std::thread muted([] { serve_pipe(L"\\\\.\\pipe\\visualtv-pcsound-mute", true); });
    const bool ok = serve_pipe(L"\\\\.\\pipe\\visualtv-pcsound", false);
    if (!ok) {  // another instance serves already
        TerminateProcess(GetCurrentProcess(), 0);
    }
    muted.join();
    return 0;
}
