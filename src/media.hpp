// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <optional>
#include <initializer_list>
#include <set>
#include <string>
#include <vector>

namespace visualtv {

enum class Kind { Image, Video, Audio };
enum class Mode {
    Direct,     // file is sent as-is (seekable)
    Converted,  // image converted once to a cached JPEG
    Remux,      // video copied, audio re-encoded, streamed as MPEG-TS
    Transcode,  // full live transcode to H.264/AAC MPEG-TS (or MP3 for audio)
    Visualize,  // audio rendered as music visualization video (visualtv-viz)
};
// What a renderer accepts: its DLNA protocol list (ConnectionManager::GetProtocolInfo) plus known quirks.
// The list is reliable for containers/MIME types, not for codecs or resolutions (a 2013 LG lists only a
// tiny MP4 profile but plays Full-HD MP4) – HEVC/4K are only assumed when the profile names say so.
struct DeviceCaps {
    bool known = false;             // false: conservative defaults (what a 2013 LG NetCast plays)
    std::set<std::string> mimes;    // lower-case, without parameters
    bool hevc = false, uhd = false; // hints from profile names (HEVC…, …UHD…, …2160…)
    bool mkv_stutters = false;      // quirk: LG NetCast's own MKV reader runs at 0.96x → always remux
    bool has(const std::string& mime) const { return mimes.count(mime) > 0; }
    std::string first(std::initializer_list<const char*> candidates) const;  // the variant the device names, "" if none
    std::string summary() const;    // "Video: … · Audio: … · Bilder: …"
};
DeviceCaps parse_protocol_info(const std::string& sink, const std::string& model);
// what *both* devices play (several TVs at once: the stream must suit every one of them)
DeviceCaps common_caps(const DeviceCaps& a, const DeviceCaps& b);

enum class TranscodePolicy { Auto, Always, Never };

struct PlanOptions {
    TranscodePolicy policy = TranscodePolicy::Auto;
    int audio_track = -1;     // index among the audio streams, -1 = default track
    int subtitle_track = -1;  // index among the subtitle tracks, -1 = off, -2 = automatic (external file if there is one)
    int sub_size = 1;         // plain subtitles (SRT/VTT): 0 small, 1 medium, 2 large, 3 very large
    int sub_pos = 0;          // 0 bottom, 1 a bit higher, 2 higher
    int max_width = 1920;
    int max_height = 1080;
    // visualtv-viz options for audio files; empty = visualization disabled (plain audio)
    std::vector<std::string> viz_args;
    std::string encoder = "auto";  // H.264 encoder for live transcoding: auto | nvenc | igpu | cpu
    bool normalize = false;        // music: loudness normalisation (EBU R128)
    bool night = false;            // films: night mode (dynamic range compression, dialogue emphasis)
    DeviceCaps caps;               // what the TV accepts (unknown = conservative defaults)
    bool photo_captions = false;   // photos: date + place from EXIF burned in / shown in slideshows
    bool places_online = false;    // place names via OpenStreetMap (else only cached ones)
    bool screen_audio = true;      // screen mirroring: send the PC's sound along
};

struct Track {
    int index = 0;        // absolute stream index in the file
    std::string label;    // e.g. "Deutsch · AAC 5.1 (Standard)"
    bool is_default = false;
    bool text = true;     // subtitles: text (ASS/SRT) vs. bitmap (PGS/DVD)
    std::string codec;    // e.g. "subrip", "ass"
    std::string file;     // external subtitle file ("" = stream inside the media file)
    std::string charenc;  // external file not in UTF-8: its encoding for libass
};

// Subtitle files belonging to a video: next to it ("Film.de.srt", …) and downloaded ones in the cache.
std::vector<Track> external_subtitles(const std::string& video);
// Cache folder for downloaded subtitles of a video.
std::string subtitle_cache_dir(const std::string& video);

struct Chapter {
    double start = 0;
    std::string title;
};

struct Plan {
    Kind kind = Kind::Video;
    Mode mode = Mode::Direct;
    std::string source;      // original file
    std::string serve_path;  // file actually served (Direct / Converted)
    std::string mime;
    std::string dlna_pn;     // DLNA profile name, may be empty
    std::string upnp_class;
    std::vector<std::string> stream_args;  // streamed modes: ffmpeg codec/output args / visualtv-viz options
    // video files: tracks and what was selected (stream_command builds -map / filters from these)
    std::vector<Track> audio_tracks, subtitle_tracks;
    std::vector<Chapter> chapters;
    int sub_size = 1, sub_pos = 0;  // style for plain subtitles  // video chapters (MKV/MP4), sorted by start
    int audio_sel = -1, subtitle_sel = -1;  // indices into the vectors above
    int video_stream = -1, audio_stream = -1, subtitle_stream = -1;  // absolute indices for -map
    std::string vfilter;                    // scaling filter for Transcode
    std::string encoder_pref = "auto";      // Transcode: H.264 encoder preference (auto | nvenc | igpu | cpu)
    // crossfade session: several audio files played as one continuous stream (first = source)
    std::vector<std::string> session_files;
    std::vector<double> session_durations;
    std::vector<double> gains;  // loudness gain in dB per file (session) or for the single file; empty = none
    bool live = false;          // endless live source (radio / PC sound): no duration, no seeking
    std::vector<std::string> slides;  // photo slideshow as a music video (session_files = background music)
    double slide_seconds = 8;
    bool slide_captions = false, places_online = false;
    double crossfade = 0;
    double speed = 1.0;         // playback speed from plugin filters (stream time × speed = media time)
    std::string afilter;        // audio filters from plugins (ffmpeg chain) – applied to crossfade sessions after the mix
    double duration = -1;
    long long size = -1;
    std::string summary;  // human-readable codec info
    std::string reason;   // why it is not played directly
};

bool is_media_file(const std::string& path);
Kind guess_kind(const std::string& path);  // by file extension only
std::optional<Plan> plan_media(const std::string& path, const PlanOptions& opts, std::string* err);

// --- live sources: internet radio (http/https URL) and the PC's own sound ("pulse:default") ---
// A playlist entry for a live source may carry a display name: "<url>#lgname=<name>".
bool is_live_source(const std::string& src);
std::string live_url(const std::string& entry);                                // without the name
std::string make_live_entry(const std::string& url, const std::string& name);
std::string display_name(const std::string& entry);  // station name / "PC-Ton" / file name
// ffmpeg input options incl. "-i" for a live source (reconnect for radio, PulseAudio monitor for PC sound)
std::vector<std::string> live_input_args(const std::string& src);

// --- series: "Show S01E02", "show.s1e2", "1x02" -------------------------------------
struct Episode {
    std::string show;  // normalised series name (from the file name, else from the folder)
    int season = 0, episode = 0;
};
std::optional<Episode> parse_episode(const std::string& path);
// The following episode: same folder first, then neighbouring folders (next season); "" if none.
std::string next_episode(const std::string& path);

// --- loudness normalisation (EBU R128) ----------------------------------------------
constexpr double kTargetLufs = -16.0;
std::optional<double> cached_loudness(const std::string& path);   // integrated loudness in LUFS, if measured
std::optional<double> measure_loudness(const std::string& path);  // measures (≈1 s per song) and caches
void prefetch_loudness(const std::vector<std::string>& paths);    // measures in the background
double loudness_gain(double lufs);                                // dB towards the target, limited to −12 … +9
// ffmpeg audio filter for a gain (with a limiter so raised songs don't clip); "" for ~0 dB
std::string gain_filter(double db);

// --- crossfade sessions ---------------------------------------------------------
// Overlap between file i and i+1 (never more than 40 % of either file).
std::vector<double> session_overlaps(const std::vector<double>& durations, double crossfade, double ss);
// Start time of every file within the session stream; the first file starts at `ss` (local),
// i.e. at stream time 0. The last element is the total stream length.
std::vector<double> session_starts(const std::vector<double>& durations, double crossfade, double ss);
// ffmpeg arguments: one -i per file (-ss on the first) and a -filter_complex that crossfades
// them into the label [mix] (44.1 kHz stereo float). `first_input` = index of the first file
// among all inputs of the ffmpeg call (e.g. 1 when input 0 is a video pipe).
// `gains` (dB per file, optional) are applied before mixing.
std::vector<std::string> session_decoder_args(const std::vector<std::string>& files, const std::vector<double>& durations,
                                              double crossfade, double ss, int first_input = 0,
                                              const std::vector<double>& gains = {}, const std::string& post = "");

// --- H.264 encoder: CPU (x264), NVIDIA NVENC or the processor's graphics (Intel Quick Sync / VAAPI) ---
// `pref` auto | nvenc | igpu | cpu → "nvenc", "qsv", "vaapi", "vaapi_lp" or "x264". Hardware is only chosen when a
// tiny test encode works right now (result cached for 2 minutes) – e.g. not when the GPU memory is full.
// The hardware encoders can't write the 3D frame-packing SEI, so `need_frame_packing` forces x264 in auto mode.
struct H264Params;
std::string choose_h264_encoder(const std::string& pref, const H264Params& p, bool need_frame_packing = false);
struct H264Params {
    std::string quality = "balanced";  // fast | balanced | high
    int width = 1920, height = 1080, fps = 30;
    std::string level = "4.1", maxrate = "20M", bufsize = "40M";
    std::string profile = "high";  // Miracast: "baseline" (constrained baseline is mandatory there)
    int gop = 60;
    bool film = false;
    bool low_latency = false;   // live sources: no look-ahead / B-frames in the encoder (~7 s instead of ~14 s to the TV)
    int ramp_frames = 0;        // x264 only: start at lower quality and ramp up over this many frames (like web video)
    std::string frame_packing;  // x264 only: "3" side-by-side, "4" top-and-bottom
};
std::vector<std::string> h264_args(const std::string& encoder, const H264Params& p);
// what has to be at the end of the video filter chain for this encoder ("" = nothing)
std::string h264_upload_filter(const std::string& encoder);
std::string mode_name(Mode m);
bool is_streamed(const Plan& p);           // produced live by ffmpeg / visualtv-viz
// Full command line producing the live stream on stdout, starting at `ss` seconds.
std::vector<std::string> stream_command(const Plan& p, double ss);
std::string content_features(const Plan& p);  // value for contentFeatures.dlna.org / 4th protocolInfo field
std::string didl_metadata(const Plan& p, const std::string& url, const std::string& title);

}  // namespace visualtv
