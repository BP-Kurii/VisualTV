// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "media.hpp"
#include "i18n.hpp"

#include "plugins.hpp"
#include "pcsound.hpp"
#include "exif.hpp"
#include "util.hpp"

#include <functional>
#include <regex>
#include <dirent.h>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <thread>
#include <map>
#include <mutex>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace visualtv {

namespace {

const std::set<std::string> kImageExt = {"jpg", "jpeg", "jpe", "png", "webp", "avif", "bmp", "gif", "tif", "tiff", "heic", "heif", "jxl"};
const std::set<std::string> kAudioExt = {"mp3", "wav", "wave", "flac", "ogg", "oga", "opus", "m4a", "aac", "wma", "aif", "aiff"};
const std::set<std::string> kVideoExt = {"mp4", "m4v", "mkv", "avi", "mov", "webm", "mpg", "mpeg", "mpe", "m2v", "ts", "m2ts", "mts",
                                         "vob", "wmv", "asf", "flv", "3gp", "ogv", "divx", "xvid"};

struct Stream {
    std::map<std::string, std::string> f;
    std::string get(const std::string& k) const {
        auto it = f.find(k);
        return it == f.end() ? "" : it->second;
    }
    int num(const std::string& k) const { return std::atoi(get(k).c_str()); }
};

struct Probe {
    std::map<std::string, std::string> format;
    std::vector<Stream> streams;
    std::vector<std::map<std::string, std::string>> chapters;
};

std::optional<Probe> ffprobe(const std::string& path) {
    std::string out;
    int rc = run_capture({"ffprobe", "-v", "error", "-show_chapters", "-show_entries",
                          "format=format_name,duration:stream=index,codec_type,codec_name,profile,level,width,height,"
                          "pix_fmt,channels,channel_layout:stream_tags=language,title:stream_disposition=attached_pic,default,forced",
                          "-of", "default", path},
                         out);
    if (rc != 0) return std::nullopt;
    Probe p;
    std::map<std::string, std::string>* cur = nullptr;
    for (auto& raw : split(out, '\n')) {
        std::string line = trim(raw);
        if (line == "[STREAM]") { p.streams.emplace_back(); cur = &p.streams.back().f; }
        else if (line == "[FORMAT]") cur = &p.format;
        else if (line == "[CHAPTER]") { p.chapters.emplace_back(); cur = &p.chapters.back(); }
        else if (starts_with(line, "[/")) cur = nullptr;
        else if (cur) {
            size_t eq = line.find('=');
            if (eq != std::string::npos) (*cur)[line.substr(0, eq)] = line.substr(eq + 1);
        }
    }
    return p;
}

long long file_size(const std::string& path) {
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0 ? (long long)st.st_size : -1;
}

std::string scale_filter(const PlanOptions& o) {
    std::string w = std::to_string(o.max_width), h = std::to_string(o.max_height);
    // fit inside the box, never upscale, keep even dimensions for the encoder
    return "scale=w='min(" + w + ",iw)':h='min(" + h + ",ih)':force_original_aspect_ratio=decrease:force_divisible_by=2";
}

std::string jpeg_profile(int w, int h) {
    if (w <= 640 && h <= 480) return "JPEG_SM";
    if (w <= 1024 && h <= 768) return "JPEG_MED";
    return "JPEG_LRG";
}

std::optional<Plan> plan_image(const std::string& path, const Probe& pr, const PlanOptions& o, std::string* err) {
    Plan p;
    p.kind = Kind::Image;
    p.source = path;
    p.upnp_class = "object.item.imageItem.photo";
    p.mime = "image/jpeg";
    const Stream* v = nullptr;
    for (auto& s : pr.streams)
        if (s.get("codec_type") == "video") { v = &s; break; }
    if (!v) { if (err) *err = i18n::tr("core.media.no_image_data"); return std::nullopt; }
    int w = v->num("width"), h = v->num("height");
    std::string codec = v->get("codec_name");
    p.summary = codec + " " + std::to_string(w) + "x" + std::to_string(h);

    bool jpeg = codec == "mjpeg";
    bool fits = w <= o.max_width && h <= o.max_height;
    // EXIF: photos stored sideways (the TV may ignore the orientation tag) and the caption "date · place"
    const auto exif = read_exif(path);
    const bool rotate = exif && exif->orientation != 1;
    const std::string caption = o.photo_captions ? photo_caption(path, o.places_online) : "";
    // rotated or captioned photos are converted (ffmpeg turns them upright by itself)
    if (jpeg && fits && !rotate && caption.empty() && o.policy != TranscodePolicy::Always) {
        p.mode = Mode::Direct;
        p.serve_path = path;
        p.dlna_pn = jpeg_profile(w, h);
        p.size = file_size(path);
        return p;
    }
    // PNG/GIF directly to devices that name them
    const bool png = codec == "png" && o.caps.has("image/png"), gif = codec == "gif" && o.caps.has("image/gif");
    if ((png || gif) && fits && o.policy != TranscodePolicy::Always) {
        p.mode = Mode::Direct;
        p.serve_path = path;
        p.mime = png ? "image/png" : "image/gif";
        p.dlna_pn = png ? "PNG_LRG" : "GIF_LRG";
        p.size = file_size(path);
        return p;
    }
    if (o.policy == TranscodePolicy::Never && !jpeg) {
        if (err) *err = i18n::fmt("core.media.image_unsupported", {codec});
        return std::nullopt;
    }
    if (o.policy == TranscodePolicy::Never) {  // JPEG but large: let the TV try
        p.mode = Mode::Direct;
        p.serve_path = path;
        p.dlna_pn = "JPEG_LRG";
        p.size = file_size(path);
        return p;
    }

    p.reason = rotate ? i18n::tr("core.media.reason.rotated") : !caption.empty() ? i18n::tr("core.media.reason.caption") : jpeg ? i18n::fmt("core.media.reason.larger_than", {std::to_string(o.max_width) + "x" + std::to_string(o.max_height)}) : codec + " → JPEG";
    if (!caption.empty()) p.summary += " · " + caption;
    struct stat st{};
    ::stat(path.c_str(), &st);
    size_t key = std::hash<std::string>{}(path + "|" + std::to_string(st.st_mtime) + "|" + std::to_string(st.st_size) +
                                         "|" + std::to_string(o.max_width) + "x" + std::to_string(o.max_height) + "|" + caption);
    char name[32];
    std::snprintf(name, sizeof name, "%016zx.jpg", key);
    std::string out = cache_dir() + "/" + name;

    struct stat cst{};
    if (::stat(out.c_str(), &cst) != 0 || cst.st_size == 0) {
        std::string tmp = out + ".part.jpg", dummy;
        std::string vf = scale_filter(o);
        std::string textfile;
        if (!caption.empty()) {  // caption bottom left, size relative to the picture
            textfile = out + ".txt";
            std::ofstream(textfile) << caption;
            vf += ",drawtext=" + drawtext_font_option() + ":textfile=" + filter_path(textfile) + ":expansion=none:fontsize=h/30:fontcolor=white"
                  ":borderw=2:bordercolor=black@0.55:shadowcolor=black@0.6:shadowx=2:shadowy=2:x=h/30:y=h-th-h/30";
        }
        int rc = run_capture({"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-y", "-i", path, "-frames:v", "1",
                              "-vf", vf + ",format=yuvj420p", "-q:v", "2", tmp},
                             dummy);
        if (!textfile.empty()) ::unlink(textfile.c_str());
        if (rc != 0 || ::rename(tmp.c_str(), out.c_str()) != 0) {
            ::unlink(tmp.c_str());
            if (err) *err = i18n::fmt("core.media.jpeg_failed", {codec});
            return std::nullopt;
        }
    }
    p.mode = Mode::Converted;
    p.serve_path = out;
    p.size = file_size(out);
    p.dlna_pn = "JPEG_LRG";
    return p;
}

static void read_chapters(const Probe& pr, Plan& p) {
    for (const auto& c : pr.chapters) {  // chapters; unnamed ones are numbered
        Chapter ch;
        ch.start = std::atof(c.count("start_time") ? c.at("start_time").c_str() : "0");
        ch.title = c.count("TAG:title") ? trim(c.at("TAG:title")) : "";
        if (p.duration > 0 && ch.start >= p.duration - 2) continue;  // empty end markers
        p.chapters.push_back(ch);
    }
    std::sort(p.chapters.begin(), p.chapters.end(), [](const Chapter& a, const Chapter& b) { return a.start < b.start; });
    for (size_t i = 0; i < p.chapters.size(); ++i)
        if (p.chapters[i].title.empty() || std::regex_match(p.chapters[i].title, std::regex(R"(^(Chapter|Kapitel)?\s*0*\d+$|^\d\d:\d\d:\d\d.*)")))
            p.chapters[i].title = i18n::fmt("core.media.chapter", {std::to_string(i + 1)});
    if (p.chapters.size() == 1) p.chapters.clear();  // a single chapter says nothing
}

std::optional<Plan> plan_audio(const std::string& path, const Probe& pr, const PlanOptions& o, std::string* err) {
    Plan p;
    p.kind = Kind::Audio;
    p.source = path;
    p.upnp_class = "object.item.audioItem.musicTrack";
    p.duration = std::atof(pr.format.count("duration") ? pr.format.at("duration").c_str() : "-1");
    const Stream* a = nullptr;
    for (auto& s : pr.streams)
        if (s.get("codec_type") == "audio") { a = &s; break; }
    if (!a) { if (err) *err = i18n::tr("core.media.no_audio"); return std::nullopt; }
    std::string codec = a->get("codec_name");
    std::string fmt = pr.format.count("format_name") ? pr.format.at("format_name") : "";
    p.summary = codec + ", " + i18n::fmt("core.media.channels", {a->get("channels")});

    // loudness normalisation: measured once per song (cached), applied as a gain
    double gain = 0;
    if (o.normalize) {
        if (auto lufs = measure_loudness(path)) {
            gain = loudness_gain(*lufs);
            char b[64];
            std::snprintf(b, sizeof b, ", %.1f LUFS → %+.1f dB", *lufs, gain);
            p.summary += b;
        }
    }
    std::string gf = gain_filter(gain);
    if (!gf.empty()) p.gains = {gain};
    // audio filters from plugins (equalizer, speed, …)
    const plugins::Filters pf = plugins::media_filters(false);
    p.speed = pf.speed;
    p.afilter = pf.audio;
    if (!pf.audio.empty()) p.summary += std::string(" · ") + i18n::tr("core.media.plugin_filter");

    if (!o.viz_args.empty()) {  // music visualization as video
        p.mode = Mode::Visualize;
        p.mime = "video/mpeg";
        p.upnp_class = "object.item.videoItem";
        p.stream_args = o.viz_args;
        if (!pf.audio.empty()) p.stream_args.insert(p.stream_args.end(), {"--af", pf.audio});
        return p;
    }
    const bool gainOnly = !gf.empty();
    if (!pf.audio.empty()) gf += (gf.empty() ? "" : ",") + pf.audio;
    bool mp3 = codec == "mp3" && fmt.find("mp3") != std::string::npos;
    bool wav = fmt == "wav" && starts_with(codec, "pcm_s16");
    // further formats only for devices that name them in their protocol list
    std::string mime = mp3 ? "audio/mpeg" : wav ? "audio/wav" : "";
    const DeviceCaps& cap = o.caps;
    if (cap.known) {
        if (mp3 && !cap.first({"audio/mpeg", "audio/mp3", "audio/mpeg3"}).empty()) mime = cap.first({"audio/mpeg", "audio/mp3", "audio/mpeg3"});
        else if (wav) mime = cap.first({"audio/wav", "audio/x-wav", "audio/l16"}).empty() ? "" : cap.first({"audio/wav", "audio/x-wav"});
        else if (codec == "flac" && fmt == "flac") mime = cap.first({"audio/flac", "audio/x-flac"});
        else if (codec == "aac" && fmt.find("mp4") != std::string::npos) mime = cap.first({"audio/mp4", "audio/x-m4a", "audio/aac"});
        else if (codec == "vorbis" && fmt == "ogg") mime = cap.first({"audio/ogg", "audio/x-ogg", "application/ogg"});
        else if (codec.rfind("wma", 0) == 0 && fmt == "asf") mime = cap.first({"audio/x-ms-wma"});
        if (wav && mime.empty() && cap.has("audio/l16")) mime = "audio/wav";
    }
    if (!mime.empty() && o.policy != TranscodePolicy::Always && gf.empty()) {
        p.mode = Mode::Direct;
        p.serve_path = path;
        p.mime = mime;
        p.dlna_pn = mp3 ? "MP3" : "";
        p.size = file_size(path);
        return p;
    }
    if (o.policy == TranscodePolicy::Never) {
        if (err) *err = i18n::fmt("core.media.audio_unsupported", {codec});
        return std::nullopt;
    }
    p.mode = Mode::Transcode;
    p.reason = gf.empty() ? codec + " → MP3" : !pf.audio.empty() ? std::string(i18n::tr("core.media.plugin_filter")) : gainOnly ? std::string(i18n::tr("core.media.reason.loudness")) : codec + " → MP3";
    p.mime = "audio/mpeg";
    p.dlna_pn = "MP3";
    p.stream_args = {"-map", "0:a:0", "-vn"};
    if (!gf.empty()) p.stream_args.insert(p.stream_args.end(), {"-af", gf});
    p.stream_args.insert(p.stream_args.end(), {"-c:a", "libmp3lame", "-b:a", "320k", "-ar", "44100", "-f", "mp3"});
    return p;
}

std::string language_name(const std::string& code) {
    static const std::map<std::string, const char*> names = {  // language code → text id
        {"ger", "core.lang.de"}, {"deu", "core.lang.de"}, {"de", "core.lang.de"}, {"eng", "core.lang.en"}, {"en", "core.lang.en"},
        {"jpn", "core.lang.ja"}, {"ja", "core.lang.ja"}, {"fre", "core.lang.fr"}, {"fra", "core.lang.fr"}, {"fr", "core.lang.fr"},
        {"spa", "core.lang.es"}, {"es", "core.lang.es"}, {"ita", "core.lang.it"}, {"it", "core.lang.it"}, {"rus", "core.lang.ru"},
        {"por", "core.lang.pt"}, {"kor", "core.lang.ko"}, {"chi", "core.lang.zh"}, {"zho", "core.lang.zh"},
        {"pol", "core.lang.pl"}, {"tur", "core.lang.tr"}, {"dut", "core.lang.nl"}, {"nld", "core.lang.nl"}};
    auto it = names.find(lower(code));
    return it != names.end() ? std::string(i18n::tr(it->second)) : (code.empty() || code == "und" ? "" : code);
}

std::string codec_label(const std::string& c) {
    static const std::map<std::string, std::string> names = {
        {"aac", "AAC"}, {"ac3", "Dolby Digital"}, {"eac3", "Dolby Digital+"}, {"dts", "DTS"}, {"truehd", "Dolby TrueHD"},
        {"mp3", "MP3"}, {"opus", "Opus"}, {"vorbis", "Vorbis"}, {"flac", "FLAC"}, {"ass", "ASS"}, {"ssa", "SSA"},
        {"subrip", "SRT"}, {"mov_text", "Text"}, {"webvtt", "WebVTT"}, {"hdmv_pgs_subtitle", "PGS"},
        {"dvd_subtitle", "DVD"}, {"dvb_subtitle", "DVB"}};
    auto it = names.find(c);
    return it != names.end() ? it->second : c;
}

Track make_track(const Stream& s, int number) {
    Track t;
    t.index = s.num("index");
    t.codec = s.get("codec_name");
    t.is_default = s.get("DISPOSITION:default") == "1";
    std::string codec = s.get("codec_name");
    t.text = !(codec == "hdmv_pgs_subtitle" || codec == "dvd_subtitle" || codec == "dvb_subtitle" || codec == "xsub");
    std::string lang = language_name(s.get("TAG:language")), title = s.get("TAG:title");
    // titles often repeat the language in English ("German [Forced]") – keep only the rest
    static const char* english[] = {"german", "english", "japanese", "french", "spanish", "italian", "russian",
                                    "portuguese", "korean", "chinese", "polish", "turkish", "dutch", "deutsch"};
    std::string rest = trim(title);
    for (const char* e : english)
        if (starts_with(lower(rest), e)) { rest = trim(rest.substr(std::strlen(e))); break; }
    if (!lang.empty() && lower(rest) == lower(lang)) rest.clear();
    std::string label = !lang.empty() ? lang : i18n::fmt("core.media.track.number", {std::to_string(number)});
    if (!rest.empty()) label += lang.empty() ? " – " + rest : " " + rest;
    label += " · " + codec_label(codec);
    if (s.get("codec_type") == "audio") {
        int ch = s.num("channels");
        label += ch == 1 ? " Mono" : ch == 2 ? " Stereo" : ch == 6 ? " 5.1" : ch == 8 ? " 7.1" : " " + i18n::fmt("core.media.channels", {std::to_string(ch)});
    }
    if (s.get("DISPOSITION:forced") == "1") label += std::string(" (") + i18n::tr("core.media.forced") + ")";
    if (t.is_default) label += std::string(" (") + i18n::tr("core.media.track.default") + ")";
    t.label = label;
    return t;
}

// ------------------------------------------------------- external subtitles ---

static bool valid_utf8(const std::string& s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (n < 0 || i + size_t(n) >= s.size() + (n == 0 ? 1 : 0)) return false;
        for (int k = 1; k <= n; ++k)
            if (((unsigned char)s[i + size_t(k)] >> 6) != 2) return false;
        i += size_t(n) + 1;
    }
    return true;
}

std::string subtitle_cache_dir(const std::string& video) {
    char name[32];
    std::snprintf(name, sizeof name, "%016zx", std::hash<std::string>{}(video));
    return cache_dir() + "/subs/" + name;
}

std::vector<Track> external_subtitles(const std::string& video) {
    static const std::set<std::string> exts = {"srt", "ass", "ssa", "vtt"};
    static const std::map<std::string, std::string> lang_words = {
        {"de", "ger"}, {"deu", "ger"}, {"ger", "ger"}, {"german", "ger"}, {"deutsch", "ger"},
        {"en", "eng"}, {"eng", "eng"}, {"english", "eng"}, {"englisch", "eng"},
        {"ja", "jpn"}, {"jpn", "jpn"}, {"japanese", "jpn"}, {"fr", "fre"}, {"fre", "fre"}, {"fra", "fre"}, {"french", "fre"},
        {"es", "spa"}, {"spa", "spa"}, {"spanish", "spa"}, {"it", "ita"}, {"ita", "ita"}, {"italian", "ita"},
        {"nl", "dut"}, {"dut", "dut"}, {"pl", "pol"}, {"pol", "pol"}, {"tr", "tur"}, {"tur", "tur"}, {"ru", "rus"}, {"rus", "rus"}};
    std::string dir = video.substr(0, video.find_last_of('/'));
    std::string stem = basename_of(video);
    stem = lower(stem.substr(0, stem.find_last_of('.')));
    std::vector<std::pair<std::string, std::string>> found;  // file, the part between stem and extension
    auto scan = [&](const std::string& d, bool any) {
        if (DIR* dp = opendir(d.c_str())) {
            while (dirent* e = readdir(dp)) {
                std::string n = e->d_name;
                std::string ext = extension_of(n);
                if (!exts.count(ext)) continue;
                std::string ln = lower(n.substr(0, n.size() - ext.size() - 1));
                if (!any && !starts_with(ln, stem)) continue;
                found.push_back({d + "/" + n, any ? ln : ln.substr(stem.size())});
            }
            closedir(dp);
        }
    };
    scan(dir, false);
    scan(subtitle_cache_dir(video), true);  // downloaded
    std::sort(found.begin(), found.end());
    std::vector<Track> out;
    for (auto& [file, middle] : found) {
        Track t;
        t.file = file;
        t.index = -1;
        t.codec = extension_of(file) == "srt" ? "subrip" : extension_of(file) == "vtt" ? "webvtt" : "ass";
        std::string lang, extra;
        for (auto& w : split(middle, '.')) {  // "Film.German.forced.srt" → German, forced
            std::string tok = lower(trim(w));
            if (tok.empty()) continue;
            if (lang.empty() && lang_words.count(tok)) lang = lang_words.at(tok);
            else if (tok == "forced" || tok == "erzwungen") extra += std::string(" (") + i18n::tr("core.media.forced") + ")";
            else if (tok == "sdh" || tok == "cc" || tok == "hi") extra += std::string(" (") + i18n::tr("core.media.track.sdh") + ")";
        }
        std::string head;
        if (std::FILE* f = std::fopen(file.c_str(), "rb")) {  // encoding check on the first 64 KiB
            char buf[65536];
            size_t n = std::fread(buf, 1, sizeof buf, f);
            std::fclose(f);
            head.assign(buf, n);
            while (!head.empty() && ((unsigned char)head.back() & 0xC0) == 0x80) head.pop_back();  // cut UTF-8 sequence
            if (!head.empty() && (unsigned char)head.back() >= 0xC0) head.pop_back();
        }
        if (!valid_utf8(head)) t.charenc = "CP1252";
        std::string name = lang.empty() ? std::string(i18n::tr("core.media.track.external_name")) : language_name(lang);
        t.label = name + extra + " · " + (t.codec == "subrip" ? "SRT" : t.codec == "webvtt" ? "VTT" : "ASS") + " (" +
                  i18n::tr(starts_with(file, cache_dir()) ? "core.media.track.external_downloaded" : "core.media.track.external") + ")";
        out.push_back(t);
    }
    return out;
}

// Night mode: dialogue up, explosions down. Surround is mixed to stereo with the centre channel (speech)
// emphasised, then a compressor evens out the dynamics and a limiter catches what is left.
static std::string night_filter(const std::string& layout, int channels) {
    std::string f;
    if (channels >= 6) {
        const std::string l = lower(layout);
        std::string sl, sr;  // surround share per side (the names differ between 5.1, 5.1(side), 7.1)
        if (l.rfind("7.1", 0) == 0) { sl = "+0.25*BL+0.25*SL"; sr = "+0.25*BR+0.25*SR"; }
        else if (l.find("side") != std::string::npos) { sl = "+0.35*SL"; sr = "+0.35*SR"; }
        else if (l.rfind("5.1", 0) == 0) { sl = "+0.35*BL"; sr = "+0.35*BR"; }
        if (!sl.empty()) f = "pan=stereo|FL<1.0*FC+0.55*FL" + sl + "|FR<1.0*FC+0.55*FR" + sr + ",";
    }
    return f + "aformat=channel_layouts=stereo,acompressor=threshold=0.04:ratio=5:attack=8:release=350:knee=4:makeup=2.5,"
               "alimiter=limit=0.89:level=disabled";
}

std::optional<Plan> plan_video(const std::string& path, const Probe& pr, const PlanOptions& o, std::string* err) {
    Plan p;
    p.kind = Kind::Video;
    p.source = path;
    p.upnp_class = "object.item.videoItem";
    std::string fmt = pr.format.count("format_name") ? pr.format.at("format_name") : "";
    p.duration = std::atof(pr.format.count("duration") ? pr.format.at("duration").c_str() : "-1");
    read_chapters(pr, p);

    const Stream* v = nullptr;
    std::vector<const Stream*> audios, subs;
    for (auto& s : pr.streams) {
        std::string type = s.get("codec_type");
        if (type == "video" && s.get("DISPOSITION:attached_pic") != "1" && !v) v = &s;
        if (type == "audio") audios.push_back(&s);
        if (type == "subtitle") subs.push_back(&s);
    }
    if (!v && !audios.empty()) return plan_audio(path, pr, o, err);
    if (!v) { if (err) *err = i18n::tr("core.media.no_video"); return std::nullopt; }

    for (size_t i = 0; i < audios.size(); ++i) p.audio_tracks.push_back(make_track(*audios[i], int(i) + 1));
    for (size_t i = 0; i < subs.size(); ++i) p.subtitle_tracks.push_back(make_track(*subs[i], int(i) + 1));
    const auto external = external_subtitles(path);
    p.subtitle_tracks.insert(p.subtitle_tracks.end(), external.begin(), external.end());
    p.sub_size = o.sub_size;
    p.sub_pos = o.sub_pos;
    // audio: explicit choice, else the track flagged "default", else the first
    if (!audios.empty()) {
        p.audio_sel = 0;
        if (o.audio_track >= 0 && size_t(o.audio_track) < audios.size()) p.audio_sel = o.audio_track;
        else
            for (size_t i = 0; i < p.audio_tracks.size(); ++i)
                if (p.audio_tracks[i].is_default) { p.audio_sel = int(i); break; }
    }
    if (o.subtitle_track >= 0 && size_t(o.subtitle_track) < p.subtitle_tracks.size()) p.subtitle_sel = o.subtitle_track;
    if (o.subtitle_track == -2 && !external.empty()) {  // automatic: an external file (non-forced first)
        p.subtitle_sel = int(subs.size());
        for (size_t i = 0; i < external.size(); ++i)
            if (external[i].label.find(i18n::tr("core.media.forced")) == std::string::npos) { p.subtitle_sel = int(subs.size() + i); break; }
    }
    const Stream* a = p.audio_sel >= 0 ? audios[size_t(p.audio_sel)] : nullptr;
    p.video_stream = v->num("index");
    p.audio_stream = a ? a->num("index") : -1;
    if (p.subtitle_sel >= 0 && size_t(p.subtitle_sel) < subs.size()) p.subtitle_stream = subs[size_t(p.subtitle_sel)]->num("index");

    std::string vc = v->get("codec_name"), ac = a ? a->get("codec_name") : "";
    int w = v->num("width"), h = v->num("height");
    p.summary = vc + " " + std::to_string(w) + "x" + std::to_string(h) + (a ? ", Audio " + ac : std::string(", ") + i18n::tr("core.media.no_sound")) + " [" + fmt + "]";

    // What the LG NetCast 4 (2013) generation plays reliably.
    std::string why;
    bool container_ok = fmt.find("mp4") != std::string::npos || fmt.find("matroska") != std::string::npos ||
                        fmt == "avi" || fmt == "mpegts" || fmt == "mpeg";
    bool video_ok = false;
    if (vc == "h264") {
        std::string prof = v->get("profile");
        int level = v->num("level");
        std::string pix = v->get("pix_fmt");
        video_ok = (pix == "yuv420p" || pix == "yuvj420p") && level <= (o.caps.uhd ? 51 : 42) && prof.find("10") == std::string::npos &&
                   prof.find("4:2:2") == std::string::npos && prof.find("4:4:4") == std::string::npos;
        if (!video_ok) why = "H.264 " + prof + " Level " + std::to_string(level) + " " + pix;
    } else if (vc == "mpeg4" || vc == "mpeg2video" || vc == "mpeg1video") {
        video_ok = true;
    } else {
        why = vc;
    }
    const DeviceCaps& cap = o.caps;
    if (vc == "hevc" && cap.hevc) { video_ok = v->get("pix_fmt").find("12") == std::string::npos; if (!video_ok) why = "HEVC 12 bit"; }
    const int maxW = cap.uhd ? 3840 : 1920, maxH = cap.uhd ? 2176 : 1088;
    if (video_ok && (w > maxW || h > maxH)) { video_ok = false; why = std::to_string(w) + "x" + std::to_string(h) + (cap.uhd ? " > 4K" : " > 1080p"); }

    static const std::set<std::string> audio_ok_codecs = {"aac", "mp3", "ac3", "mp2"};
    bool audio_ok = !a || audio_ok_codecs.count(ac) > 0;
    bool first_audio = p.audio_sel <= 0;   // the TV itself plays the first audio track
    bool burn_subs = p.subtitle_sel >= 0;  // subtitles have to be burned into the picture

    // The TV's own MKV reader stalls (measured 0.96x speed → audio drop-outs) and renders embedded
    // ASS subtitles with their raw {\tags}: MKV is always repacked losslessly into MPEG-TS instead.
    bool mkv = fmt.find("matroska") != std::string::npos;
    if (cap.known) {  // what this device names in its protocol list
        const bool mp4 = fmt.find("mp4") != std::string::npos, avi = fmt == "avi", ts = fmt == "mpegts" || fmt == "mpeg";
        container_ok = (mp4 && cap.has("video/mp4")) || (mkv && !cap.first({"video/x-matroska", "video/x-mkv"}).empty()) ||
                       (avi && !cap.first({"video/avi", "video/x-msvideo", "video/x-ms-avi"}).empty()) ||
                       (ts && !cap.first({"video/mpeg", "video/vnd.dlna.mpeg-tts", "video/mp2t"}).empty());
        mkv = mkv && (cap.mkv_stutters || !container_ok);  // "mkv" = must be repacked
    }
    const bool night = o.night && a;  // the sound is re-encoded with the night filter
    // filters from plugins (equalizer, speed, sharpening, …): the sound / picture has to be re-encoded
    const plugins::Filters pf = plugins::media_filters(true);
    p.speed = pf.speed;
    const bool pfa = a && !pf.audio.empty(), pfv = !pf.video.empty();
    std::string af = night ? night_filter(a->get("channel_layout"), a->num("channels")) : "";
    if (pfa) af += (af.empty() ? "" : ",") + pf.audio;
    const std::vector<std::string> aenc = !af.empty() ? std::vector<std::string>{"-af", af, "-c:a", "aac", "-b:a", "256k", "-ac", "2"}
                                                      : std::vector<std::string>{"-c:a", "aac", "-b:a", "256k", "-ac", "2"};
    if (night) p.summary += std::string(" · ") + i18n::tr("core.media.night_mode");
    if (pfa || pfv) p.summary += std::string(" · ") + i18n::tr("core.media.plugin_filter");
    bool can_direct = container_ok && !mkv && video_ok && audio_ok && first_audio && !burn_subs && !night && !pfa && !pfv;
    if (o.policy == TranscodePolicy::Never || (o.policy == TranscodePolicy::Auto && can_direct)) {
        if (!can_direct && o.policy == TranscodePolicy::Never)
            p.reason = i18n::fmt("core.media.reason.incompatible_direct", {why.empty() ? (audio_ok ? fmt : ac) : why});
        p.mode = Mode::Direct;
        p.serve_path = path;
        p.size = file_size(path);
        if (fmt.find("mp4") != std::string::npos) p.mime = "video/mp4";
        else if (fmt.find("matroska") != std::string::npos) p.mime = o.caps.first({"video/x-matroska", "video/x-mkv"}).empty() ? "video/x-matroska" : o.caps.first({"video/x-matroska", "video/x-mkv"});
        else if (fmt == "avi") p.mime = "video/avi";
        else p.mime = "video/mpeg";
        return p;
    }

    p.mime = "video/mpeg";
    if (video_ok && !burn_subs && !pfv && o.policy == TranscodePolicy::Auto) {
        // Video is fine, only container/audio needs fixing: cheap remux.
        p.mode = Mode::Remux;
        p.reason = pfa              ? std::string(i18n::tr("core.media.reason.plugin_audio"))
                 : night            ? std::string(i18n::tr("core.media.reason.night"))
                 : !audio_ok        ? "Audio " + ac + " → AAC"
                 : !container_ok    ? "Container " + fmt + " → MPEG-TS"
                 : mkv              ? std::string(i18n::tr("core.media.reason.mkv_lossless"))
                                    : std::string(i18n::tr("core.media.reason.audio_track"));
        p.stream_args = {"-c:v", "copy"};
        if (a) {
            if (audio_ok && af.empty()) p.stream_args.insert(p.stream_args.end(), {"-c:a", "copy"});
            else p.stream_args.insert(p.stream_args.end(), aenc.begin(), aenc.end());
        }
        p.stream_args.insert(p.stream_args.end(), {"-sn", "-dn", "-f", "mpegts"});
        return p;
    }

    p.mode = Mode::Transcode;
    p.reason = pfv ? std::string(i18n::tr("core.media.reason.plugin_video"))
             : burn_subs ? std::string(i18n::tr("core.media.reason.burned_subs"))
             : why.empty() ? (o.policy == TranscodePolicy::Always ? std::string(i18n::tr("core.media.forced")) : "Container " + fmt)
                           : why + " → H.264";
    p.vfilter = scale_filter(o) + ",format=yuv420p";
    if (pfv) p.vfilter = pf.video + "," + p.vfilter;
    p.encoder_pref = o.encoder;
    p.stream_args.clear();  // video codec: see stream_command (NVENC or x264, chosen per stream)
    if (a) p.stream_args.insert(p.stream_args.end(), aenc.begin(), aenc.end());
    p.stream_args.insert(p.stream_args.end(), {"-sn", "-dn", "-f", "mpegts"});
    return p;
}

}  // namespace

bool is_media_file(const std::string& path) {
    std::string e = extension_of(path);
    return kImageExt.count(e) || kAudioExt.count(e) || kVideoExt.count(e);
}

Kind guess_kind(const std::string& path) {
    if (is_live_source(path)) return Kind::Audio;
    std::string e = extension_of(path);
    if (kImageExt.count(e)) return Kind::Image;
    if (kAudioExt.count(e)) return Kind::Audio;
    return Kind::Video;
}

// ---------------------------------------------------------- device caps ---

std::string DeviceCaps::first(std::initializer_list<const char*> candidates) const {
    for (const char* c : candidates)
        if (has(c)) return c;
    return "";
}

DeviceCaps parse_protocol_info(const std::string& sink, const std::string& model) {
    DeviceCaps c;
    c.mkv_stutters = model.find("NetCast") != std::string::npos;
    for (const std::string& raw : split(sink, ',')) {
        auto f = split(trim(raw), ':');  // protocol:network:mime:info
        if (f.size() < 4 || (f[0] != "http-get" && f[0] != "*")) continue;
        std::string mime = lower(trim(f[2]));
        mime = trim(mime.substr(0, mime.find(';')));
        if (mime.empty() || mime == "*") continue;
        c.mimes.insert(mime);
        const std::string up = f[3];
        if (up.find("HEVC") != std::string::npos || mime == "video/hevc" || mime == "video/h265") c.hevc = true;
        if (up.find("UHD") != std::string::npos || up.find("2160") != std::string::npos || up.find("_4K") != std::string::npos) c.uhd = true;
    }
    c.known = !c.mimes.empty();
    if (c.hevc) c.uhd = true;  // devices that decode HEVC are 4K-generation sets
    return c;
}

DeviceCaps common_caps(const DeviceCaps& a, const DeviceCaps& b) {
    if (!a.known || !b.known) {  // one unknown: the conservative defaults apply to the group
        DeviceCaps c;
        c.mkv_stutters = a.mkv_stutters || b.mkv_stutters;
        return c;
    }
    DeviceCaps c;
    c.known = true;
    for (const auto& m : a.mimes) if (b.has(m)) c.mimes.insert(m);
    c.hevc = a.hevc && b.hevc;
    c.uhd = a.uhd && b.uhd;
    c.mkv_stutters = a.mkv_stutters || b.mkv_stutters;
    return c;
}

std::string DeviceCaps::summary() const {
    if (!known) return i18n::tr("core.caps.unknown");
    auto any = [&](std::initializer_list<const char*> m) { return !first(m).empty(); };
    std::vector<std::string> video, audio, img;
    if (any({"video/mpeg", "video/vnd.dlna.mpeg-tts", "video/mp2t"})) video.push_back("MPEG-TS");
    if (any({"video/mp4"})) video.push_back("MP4");
    if (any({"video/x-matroska", "video/x-mkv"})) video.push_back(mkv_stutters ? i18n::tr("core.caps.mkv_remuxed") : "MKV");
    if (any({"video/avi", "video/x-msvideo", "video/x-ms-avi"})) video.push_back("AVI");
    if (any({"video/x-ms-wmv", "video/x-ms-asf"})) video.push_back("WMV");
    if (any({"video/webm"})) video.push_back("WebM");
    if (any({"video/quicktime"})) video.push_back("MOV");
    if (hevc) video.push_back("HEVC");
    if (uhd) video.push_back("4K");
    if (any({"audio/mpeg", "audio/mp3", "audio/mpeg3"})) audio.push_back("MP3");
    if (any({"audio/mp4", "audio/x-m4a", "audio/aac", "audio/vnd.dlna.adts"})) audio.push_back("AAC");
    if (any({"audio/flac", "audio/x-flac"})) audio.push_back("FLAC");
    if (any({"audio/wav", "audio/x-wav", "audio/l16"})) audio.push_back("WAV/LPCM");
    if (any({"audio/x-ms-wma"})) audio.push_back("WMA");
    if (any({"audio/ogg", "audio/x-ogg", "application/ogg"})) audio.push_back("OGG");
    if (any({"image/jpeg"})) img.push_back("JPEG");
    if (any({"image/png"})) img.push_back("PNG");
    if (any({"image/gif"})) img.push_back("GIF");
    if (any({"image/mpo", "image/jps", "image/x-jps"})) img.push_back(i18n::tr("core.caps.photos_3d"));
    auto join = [](const std::vector<std::string>& v) {
        std::string s;
        for (auto& x : v) s += (s.empty() ? "" : ", ") + x;
        return s.empty() ? std::string("–") : s;
    };
    return i18n::fmt("core.caps.summary", {join(video), join(audio), join(img)});
}

// Internet radio / PC sound: endless, no duration, always streamed live.
// The capture helper next to this program (visualtv-capture). Platform specific: on Windows this would
// become an ffmpeg ddagrab/WASAPI command line instead.
static std::string capture_executable() { return sibling_executable("visualtv-capture"); }

static Plan plan_live(const std::string& entry, const PlanOptions& o) {
    if (starts_with(entry, "screen:")) {  // PC screen (+ sound) – the helper delivers a finished MPEG-TS stream
        Plan p;
        p.kind = Kind::Video;
        p.source = entry;
        p.live = true;
        p.duration = -1;
        p.mode = Mode::Transcode;
        p.mime = "video/mpeg";
        p.upnp_class = "object.item.videoItem";
        p.summary = i18n::tr(o.screen_audio ? "core.media.screen_with_sound" : "core.media.screen_no_sound");
        p.reason = i18n::tr("core.media.reason.screen");
        p.stream_args = {"--width", std::to_string(o.max_width), "--height", std::to_string(o.max_height), "--fps", "30",
                         "--audio", o.screen_audio ? "1" : "0", "--encoder", o.encoder};
        return p;
    }
    Plan p;
    p.kind = Kind::Audio;
    p.source = entry;
    p.live = true;
    p.duration = -1;
    const bool pc = starts_with(entry, "pulse:") || starts_with(entry, "phone:");
    p.summary = starts_with(entry, "phone:") ? std::string(i18n::tr("core.media.phone_sound"))
              : pc ? std::string(i18n::tr("core.media.pc_sound_all")) : i18n::fmt("core.media.radio", {live_url(entry)});
    p.upnp_class = "object.item.audioItem.musicTrack";
    // audio filters from plugins (equalizer, …; no speed changes on a live source)
    const plugins::Filters pf = plugins::media_filters(false, true);
    p.afilter = pf.audio;
    if (!pf.audio.empty()) p.summary += std::string(" · ") + i18n::tr("core.media.plugin_filter");
    if (!o.viz_args.empty()) {
        p.mode = Mode::Visualize;
        p.mime = "video/mpeg";
        p.upnp_class = "object.item.videoItem";
        p.stream_args = o.viz_args;
        if (!pf.audio.empty()) p.stream_args.insert(p.stream_args.end(), {"--af", pf.audio});
        return p;
    }
    p.mode = Mode::Transcode;
    if (false && o.caps.has("audio/l16")) {  // the LG lists L16 but answers "file type not supported" – kept for reference
        // uncompressed PCM (1.4 Mbit/s instead of 256 kbit/s MP3): the TV's start-up buffer is full ~5x sooner
        p.reason = i18n::tr(pc ? "core.media.reason.pc_pcm" : "core.media.reason.radio_pcm");
        p.mime = "audio/L16;rate=44100;channels=2";
        p.dlna_pn = "LPCM";
        p.stream_args = {"-map", "0:a:0", "-vn", "-c:a", "pcm_s16be", "-ar", "44100", "-ac", "2", "-flush_packets", "1", "-f", "s16be"};
        return p;
    }
    p.reason = i18n::tr(pc ? "core.media.reason.pc_mp3" : "core.media.reason.radio_mp3");
    p.mime = "audio/mpeg";
    p.dlna_pn = "MP3";
    p.stream_args = {"-map", "0:a:0", "-vn", "-c:a", "libmp3lame", "-b:a", "256k", "-ar", "44100", "-flush_packets", "1", "-f", "mp3"};
    if (!pf.audio.empty()) p.stream_args.insert(p.stream_args.begin() + 3, {"-af", pf.audio});
    return p;
}

std::optional<Plan> plan_media(const std::string& path, const PlanOptions& opts, std::string* err) {
    if (is_live_source(path)) return plan_live(path, opts);
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        if (err) *err = i18n::tr("core.media.file_not_found");
        return std::nullopt;
    }
    auto pr = ffprobe(path);
    if (!pr) {
        if (err) {
            std::string v;
            const bool haveProbe = run_capture({"ffprobe", "-version"}, v) == 0;  // missing tool vs. unreadable file
            *err = i18n::tr(haveProbe ? "core.media.ffprobe_unreadable" : "core.media.ffmpeg_missing");
        }
        return std::nullopt;
    }
    std::string ext = extension_of(path);
    std::string fmt = pr->format.count("format_name") ? pr->format.at("format_name") : "";
    bool image = kImageExt.count(ext) || fmt.find("_pipe") != std::string::npos || fmt == "image2";
    if (ext == "gif") image = true;  // animated GIFs: TV shows the first frame
    if (image) return plan_image(path, *pr, opts, err);
    bool has_video = false;
    for (auto& s : pr->streams)
        if (s.get("codec_type") == "video" && s.get("DISPOSITION:attached_pic") != "1") has_video = true;
    if (kAudioExt.count(ext) || !has_video) return plan_audio(path, *pr, opts, err);
    return plan_video(path, *pr, opts, err);
}

std::string mode_name(Mode m) {
    switch (m) {
        case Mode::Direct: return i18n::tr("core.mode.direct");
        case Mode::Converted: return i18n::tr("core.mode.converted");
        case Mode::Remux: return i18n::tr("core.mode.remux");
        case Mode::Transcode: return i18n::tr("core.mode.transcode");
        case Mode::Visualize: return i18n::tr("core.mode.visualize");
    }
    return "?";
}

// ------------------------------------------------------------------ series ---

namespace {
std::string normalise_name(const std::string& s) {  // "The.Show (2019) - " → "theshow2019"
    std::string o;
    for (unsigned char c : s)
        if (std::isalnum(c) || c >= 0x80) o += char(std::tolower(c));
    return o;
}
bool is_season_folder(const std::string& name) {
    static const std::regex re(R"(^(season|staffel|s)[ ._-]*\d+$)", std::regex::icase);
    return std::regex_match(name, re);
}
std::vector<std::string> media_in(const std::string& dir) {
    std::vector<std::string> out;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.empty() || n[0] == '.') continue;
            std::string full = dir + "/" + n;
            struct stat st{};
            if (::stat(full.c_str(), &st) == 0 && S_ISREG(st.st_mode) && is_media_file(full) && guess_kind(full) == Kind::Video)
                out.push_back(full);
        }
        closedir(d);
    }
    return out;
}
std::vector<std::string> subdirs(const std::string& dir) {
    std::vector<std::string> out;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            std::string n = e->d_name;
            if (n.empty() || n[0] == '.') continue;
            struct stat st{};
            if (::stat((dir + "/" + n).c_str(), &st) == 0 && S_ISDIR(st.st_mode)) out.push_back(dir + "/" + n);
        }
        closedir(d);
    }
    return out;
}
std::string parent_of(const std::string& p) {
    size_t s = p.find_last_of('/');
    return s == std::string::npos || s == 0 ? "/" : p.substr(0, s);
}
}  // namespace

std::optional<Episode> parse_episode(const std::string& path) {
    static const std::regex sxe(R"((?:^|[^a-z0-9])s(\d{1,2})[ ._-]?e(\d{1,3})(?![0-9]))", std::regex::icase);
    static const std::regex nxn(R"((?:^|[^0-9])(\d{1,2})x(\d{2,3})(?![0-9]))", std::regex::icase);
    if (is_live_source(path)) return std::nullopt;
    const std::string base = basename_of(path);
    std::smatch m;
    if (!std::regex_search(base, m, sxe) && !std::regex_search(base, m, nxn)) return std::nullopt;
    Episode e;
    e.season = std::stoi(m[1].str());
    e.episode = std::stoi(m[2].str());
    e.show = normalise_name(m.prefix().str());
    if (e.show.empty()) {  // "s01e01.mkv": the folder names the show ("Show/Staffel 1/s01e01.mkv")
        std::string dir = parent_of(path);
        if (is_season_folder(basename_of(dir))) dir = parent_of(dir);
        e.show = "dir:" + dir;
    }
    return e;
}

std::string next_episode(const std::string& path) {
    auto cur = parse_episode(path);
    if (!cur) return "";
    auto best_in = [&](const std::vector<std::string>& files) {
        std::string best;
        std::pair<int, int> bk{1 << 30, 0};
        for (const auto& f : files) {
            auto e = parse_episode(f);
            if (!e || e->show != cur->show) continue;
            std::pair<int, int> k{e->season, e->episode};
            if (k > std::make_pair(cur->season, cur->episode) && k < bk) { bk = k; best = f; }
        }
        return best;
    };
    const std::string dir = parent_of(path);
    std::string n = best_in(media_in(dir));
    if (!n.empty()) return n;
    std::vector<std::string> around;  // next season in a neighbouring folder
    for (const auto& d : subdirs(parent_of(dir)))
        if (d != dir)
            for (auto& f : media_in(d)) around.push_back(f);
    return best_in(around);
}

// ------------------------------------------------------------ live sources ---

bool is_live_source(const std::string& src) {
    return starts_with(src, "pulse:") || starts_with(src, "screen:") || starts_with(src, "phone:") || starts_with(lower(src), "http://") || starts_with(lower(src), "https://");
}

static const std::string kNameTag = "#lgname=";

std::string live_url(const std::string& entry) {
    size_t p = entry.find(kNameTag);
    return p == std::string::npos ? entry : entry.substr(0, p);
}

std::string make_live_entry(const std::string& url, const std::string& name) {
    return trim(name).empty() ? live_url(url) : live_url(url) + kNameTag + trim(name);
}

std::string display_name(const std::string& entry) {
    if (!is_live_source(entry)) return basename_of(entry);
    size_t p = entry.find(kNameTag);
    if (p != std::string::npos) return entry.substr(p + kNameTag.size());
    if (starts_with(entry, "pulse:")) return i18n::tr("core.media.name.pc_sound");
    if (starts_with(entry, "screen:")) return i18n::tr("core.media.name.screen");
    if (starts_with(entry, "phone:")) return i18n::tr("core.media.name.phone");
    std::string host = entry.substr(entry.find("//") + 2);  // radio without a name: its host
    return host.substr(0, host.find_first_of("/:?"));
}

std::vector<std::string> live_input_args(const std::string& entry) {
    const std::string src = live_url(entry);
    // phone via Bluetooth: its stream is moved to VisualTV's own silent output (gui/phoneaudio) – PC stays quiet
    if (starts_with(src, "phone:")) return {"-f", "pulse", "-fragment_size", "4096", "-i", "visualtv_phone.monitor"};
    if (starts_with(src, "pulse:")) {
        const std::string mon = src.substr(6);
        if (mon.empty() || mon == "default") return pc_sound_input_args();  // everything the PC plays (Linux/Windows)
        return {"-f", "pulse", "-fragment_size", "4096", "-i", mon};
    }
    return {"-reconnect", "1", "-reconnect_streamed", "1", "-reconnect_delay_max", "5", "-i", src};
}

// ---------------------------------------------------------------- loudness ---

namespace {
std::mutex g_loud_mu;
std::map<std::string, double> g_loud;  // key "path|mtime|size" → LUFS
bool g_loud_loaded = false;

std::string loud_key(const std::string& path) {
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0) return "";
    return path + "|" + std::to_string(st.st_mtime) + "|" + std::to_string(st.st_size);
}
void loud_load_locked() {
    if (g_loud_loaded) return;
    g_loud_loaded = true;
    std::ifstream in(cache_dir() + "/loudness.tsv");
    std::string line;
    while (std::getline(in, line)) {
        size_t tab = line.rfind('\t');
        if (tab != std::string::npos) g_loud[line.substr(0, tab)] = std::atof(line.c_str() + tab + 1);
    }
}
}  // namespace

std::optional<double> cached_loudness(const std::string& path) {
    std::string key = loud_key(path);
    std::lock_guard<std::mutex> lk(g_loud_mu);
    loud_load_locked();
    auto it = g_loud.find(key);
    if (key.empty() || it == g_loud.end()) return std::nullopt;
    return it->second;
}

std::optional<double> measure_loudness(const std::string& path) {
    if (is_live_source(path)) return std::nullopt;
    if (auto c = cached_loudness(path)) return c;
    std::string err;
    run_capture_err({"ffmpeg", "-nostdin", "-hide_banner", "-nostats", "-threads", "0", "-i", path, "-vn", "-map", "0:a:0",
                     "-af", "ebur128=framelog=quiet", "-f", "null", "-"},
                    err);
    // summary: "Integrated loudness:\n    I:         -9.3 LUFS"
    size_t pos = err.rfind("Integrated loudness");
    if (pos == std::string::npos) return std::nullopt;
    pos = err.find("I:", pos);
    if (pos == std::string::npos) return std::nullopt;
    double lufs = std::atof(err.c_str() + pos + 2);
    if (lufs > 0 || lufs < -70) return std::nullopt;  // silence / nonsense
    std::string key = loud_key(path);
    std::lock_guard<std::mutex> lk(g_loud_mu);
    g_loud[key] = lufs;
    std::ofstream(cache_dir() + "/loudness.tsv", std::ios::app) << key << '\t' << lufs << '\n';
    return lufs;
}

void prefetch_loudness(const std::vector<std::string>& paths) {
    static std::mutex mu;
    static std::condition_variable cv;
    static std::deque<std::string> queue;
    static bool worker = false;
    std::lock_guard<std::mutex> lk(mu);
    for (auto& p : paths)
        if (!is_live_source(p) && guess_kind(p) == Kind::Audio && !cached_loudness(p)) queue.push_back(p);
    if (!worker && !queue.empty()) {
        worker = true;
        std::thread([] {  // one song after the other, quietly in the background
            while (true) {
                std::string p;
                {
                    std::unique_lock<std::mutex> l(mu);
                    if (queue.empty()) { worker = false; return; }
                    p = queue.front();
                    queue.pop_front();
                }
                measure_loudness(p);
            }
        }).detach();
    }
}

double loudness_gain(double lufs) { return std::clamp(kTargetLufs - lufs, -12.0, 9.0); }

std::string gain_filter(double db) {
    if (std::fabs(db) < 0.5) return "";
    char b[96];
    std::snprintf(b, sizeof b, "volume=%.2fdB", db);
    return std::string(b) + (db > 0 ? ",alimiter=limit=0.95:level=disabled" : "");
}

std::vector<double> session_overlaps(const std::vector<double>& d, double crossfade, double ss) {
    std::vector<double> ov;
    for (size_t i = 0; i + 1 < d.size(); ++i) {
        double a = i == 0 ? std::max(0.0, d[0] - ss) : d[i];
        ov.push_back(std::max(0.0, std::min({crossfade, a * 0.4, d[i + 1] * 0.4})));
    }
    return ov;
}

std::vector<double> session_starts(const std::vector<double>& d, double crossfade, double ss) {
    std::vector<double> st;
    if (d.empty()) return st;
    auto ov = session_overlaps(d, crossfade, ss);
    double t = 0;
    st.push_back(0);
    for (size_t i = 0; i < d.size(); ++i) {
        double len = i == 0 ? std::max(0.0, d[0] - ss) : d[i];
        t += len - (i < ov.size() ? ov[i] : 0.0);
        st.push_back(t);
    }
    // the last entry: end of the final file (its overlap is 0)
    return st;
}

std::vector<std::string> session_decoder_args(const std::vector<std::string>& files, const std::vector<double>& d,
                                              double crossfade, double ss, int first_input, const std::vector<double>& gains,
                                              const std::string& post) {
    std::vector<std::string> args;
    for (size_t i = 0; i < files.size(); ++i) {
        if (i == 0 && ss > 0) args.insert(args.end(), {"-ss", std::to_string(ss)});
        args.insert(args.end(), {"-i", files[i]});
    }
    auto ov = session_overlaps(d, crossfade, ss);
    std::string fc;
    for (size_t i = 0; i < files.size(); ++i) {
        std::string g = i < gains.size() ? gain_filter(gains[i]) : "";
        fc += "[" + std::to_string(first_input + int(i)) + ":a:0]aresample=44100,aformat=sample_fmts=fltp:channel_layouts=stereo" +
              (g.empty() ? "" : "," + g) + "[a" + std::to_string(i) + "];";
    }
    std::string cur = "a0";
    for (size_t i = 1; i < files.size(); ++i) {
        std::string out = "m" + std::to_string(i);
        double o = ov[i - 1];
        if (o > 0.05)
            fc += "[" + cur + "][a" + std::to_string(i) + "]acrossfade=d=" + std::to_string(o) + ":c1=tri:c2=tri[" + out + "];";
        else  // too short for an overlap: plain gapless join
            fc += "[" + cur + "][a" + std::to_string(i) + "]concat=n=2:v=0:a=1[" + out + "];";
        cur = out;
    }
    fc += "[" + cur + "]" + (post.empty() ? std::string("anull") : post) + "[mix]";  // post: plugin filters on the mix
    args.insert(args.end(), {"-filter_complex", fc});
    return args;
}

namespace {
// VAAPI device of an Intel or AMD GPU ("" = none; NVIDIA has NVENC)
std::string vaapi_device() {
#ifdef __linux__
    for (int i = 128; i < 136; ++i) {
        std::ifstream f("/sys/class/drm/renderD" + std::to_string(i) + "/device/vendor");
        std::string vendor;
        if (f >> vendor && (vendor == "0x8086" || vendor == "0x1002")) return "/dev/dri/renderD" + std::to_string(i);
    }
#endif
    return "";
}

// "20M" → "10M" (average bitrate of the hardware encoders that need one)
std::string half_rate(const std::string& r) {
    const double v = std::atof(r.c_str()) * (r.find('M') != std::string::npos ? 1000 : 1);
    return std::to_string(int(v / 2)) + "k";
}

// test with exactly the stream's settings: a wrong option or a missing driver fails here, not in the stream
bool encoder_works(const std::string& enc, const H264Params& p) {
    std::vector<std::string> cmd = {"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
                                    "color=c=black:s=" + std::to_string(p.width) + "x" + std::to_string(p.height) + ":r=30",
                                    "-frames:v", "3"};
    if (const std::string f = h264_upload_filter(enc); !f.empty()) cmd.insert(cmd.end(), {"-vf", f});
    auto va = h264_args(enc, p);
    cmd.insert(cmd.end(), va.begin(), va.end());
    cmd.insert(cmd.end(), {"-f", "null", "-"});
    std::string out;
    return run_capture(cmd, out) == 0;
}
}  // namespace

std::string choose_h264_encoder(const std::string& pref, const H264Params& p, bool need_frame_packing) {
    if (pref == "cpu") return "x264";
    if (pref != "nvenc" && need_frame_packing) return "x264";
    static std::mutex mu;
    static std::map<std::string, std::pair<std::string, std::chrono::steady_clock::time_point>> cache;
    std::lock_guard<std::mutex> lk(mu);
    const std::string key = pref + "/" + std::to_string(p.width) + "x" + std::to_string(p.height) + "/" + p.quality + "/" + p.level + "/" + p.profile;
    const auto now = std::chrono::steady_clock::now();
    if (auto it = cache.find(key); it != cache.end() && now - it->second.second <= std::chrono::minutes(2)) return it->second.first;
    std::string found = "x264";  // fallback when no hardware encoder is usable right now (e.g. GPU memory full)
    bool nvenc = pref != "igpu";
    if (pref == "auto") {
        // keep away from a GPU that is nearly full (e.g. ML training) – NVENC needs a few
        // hundred MB and could otherwise take memory the other program is about to allocate
        std::string free;
        if (run_capture({"nvidia-smi", "--query-gpu=memory.free", "--format=csv,noheader,nounits"}, free) == 0 &&
            std::atoi(free.c_str()) < 1500)
            nvenc = false;
    }
    if (nvenc && encoder_works("nvenc", p)) found = "nvenc";
    // graphics built into the processor (Intel Quick Sync; Linux: also AMD). Miracast (baseline) stays with x264.
    if (found == "x264" && pref != "nvenc" && p.profile != "baseline") {
#ifdef _WIN32
        if (encoder_works("qsv", p)) found = "qsv";
#else
        if (!vaapi_device().empty()) {
            if (encoder_works("vaapi", p)) found = "vaapi";
            else if (encoder_works("vaapi_lp", p)) found = "vaapi_lp";  // some Intel chips only have the low-power encoder
            else if (encoder_works("qsv", p)) found = "qsv";
        }
#endif
    }
    cache.insert_or_assign(key, std::make_pair(found, now));
    return found;
}

std::string h264_upload_filter(const std::string& encoder) {
    return starts_with(encoder, "vaapi") ? "format=nv12,hwupload" : "";
}

std::vector<std::string> h264_args(const std::string& encoder, const H264Params& p) {
    std::vector<std::string> a;
    const std::string b10 = p.quality == "high" ? "18" : p.quality == "fast" ? "23" : "20";
    if (encoder == "nvenc") {
        // dedicated encoder chip – doesn't use the GPU's compute units
        std::string preset = p.quality == "fast" ? "p2" : p.quality == "high" ? "p6" : "p4";
        std::string cq = p.quality == "fast" ? "25" : p.quality == "high" ? "19" : "22";
        a = {"-c:v", "h264_nvenc", "-preset", preset, "-tune", "hq", "-rc", "vbr", "-cq", cq, "-b:v", "0",
             "-maxrate", p.maxrate, "-bufsize", p.bufsize, "-bf", p.low_latency ? "0" : "2", "-pix_fmt", "yuv420p"};
        if (p.low_latency) a.insert(a.end(), {"-rc-lookahead", "0", "-delay", "0"});
    } else if (starts_with(encoder, "vaapi")) {  // pictures come from h264_upload_filter()
        a = {"-vaapi_device", vaapi_device(), "-c:v", "h264_vaapi", "-rc_mode", "VBR", "-b:v", half_rate(p.maxrate),
             "-maxrate", p.maxrate, "-bufsize", p.bufsize, "-bf", "0"};
        if (encoder == "vaapi_lp") a.insert(a.end(), {"-low_power", "1"});
    } else if (encoder == "qsv") {
        a = {"-c:v", "h264_qsv", "-preset", p.quality == "high" ? "medium" : p.quality == "fast" ? "veryfast" : "faster",
             "-b:v", half_rate(p.maxrate), "-maxrate", p.maxrate, "-bufsize", p.bufsize, "-bf", "0", "-pix_fmt", "nv12"};
        if (p.low_latency) a.insert(a.end(), {"-async_depth", "1"});
        std::string level = p.level;  // Quick Sync wants "41" instead of "4.1"
        level.erase(std::remove(level.begin(), level.end(), '.'), level.end());
        a.insert(a.end(), {"-profile:v", p.profile, "-level", level, "-g", std::to_string(p.gop)});
        return a;
    } else {
        std::string preset = p.quality == "fast" ? "ultrafast" : p.quality == "high" ? "faster" : "veryfast";
        if (p.height > 1440) preset = p.quality == "high" ? "veryfast" : p.quality == "fast" ? "ultrafast" : "superfast";
        a = {"-c:v", "libx264", "-preset", preset, "-crf", b10, "-maxrate", p.maxrate, "-bufsize", p.bufsize};
        // low latency: no B-frames and no look-ahead, but whole frames and the normal rate buffer.
        // (x264's "zerolatency" – sliced frames, tiny buffer – made the TV's sound stutter; measured 2026-11-04:
        //  normal ~14 s delay, this ~7 s, clean sound)
        // (one -x264-params only: a second one replaces the first – 3D live streams lost their low-latency settings)
        std::string xp;
        if (p.low_latency) {
            a.insert(a.end(), {"-bf", "0"});
            xp = "rc-lookahead=0:sync-lookahead=0:sliced-threads=0";
        } else if (p.film) a.insert(a.end(), {"-tune", "film"});
        if (!p.frame_packing.empty()) xp += (xp.empty() ? "" : ":") + std::string("frame-packing=") + p.frame_packing;
        if (p.ramp_frames > 1) {  // first half at ~1/3 of the bits, second half at ~2/3, then full quality
            const int h = p.ramp_frames / 2;
            xp += (xp.empty() ? "" : ":") + std::string("zones=0,") + std::to_string(h - 1) + ",b=0.35/" + std::to_string(h) + "," +
                  std::to_string(p.ramp_frames - 1) + ",b=0.65";
        }
        if (!xp.empty()) a.insert(a.end(), {"-x264-params", xp});
    }
    a.insert(a.end(), {"-profile:v", p.profile, "-level", p.level, "-g", std::to_string(p.gop)});
    return a;
}

bool is_streamed(const Plan& p) {
    return p.mode == Mode::Remux || p.mode == Mode::Transcode || p.mode == Mode::Visualize;
}

static std::string viz_executable() { return sibling_executable("visualtv-viz"); }

// Filter option values can't safely contain arbitrary paths (':' '\'' '[' …)
static std::string subtitle_link(const std::string& source) { return filter_safe_path(source); }

std::vector<std::string> stream_command(const Plan& p, double ss) {
    std::vector<std::string> args;
    const bool session = p.session_files.size() > 1;
    if (p.mode == Mode::Visualize && !p.slides.empty()) {  // slideshow music video
        args = {viz_executable(), "--ss", std::to_string(ss)};
        char name[48];
        std::snprintf(name, sizeof name, "/slides-%016zx.txt", std::hash<std::string>{}(p.slides.front() + std::to_string(p.slides.size())));
        const std::string list = cache_dir() + name;
        if (std::FILE* f = std::fopen(list.c_str(), "w")) {
            for (const auto& s : p.slides) std::fprintf(f, "%s\n", s.c_str());
            std::fclose(f);
        }
        args.insert(args.end(), {"--slides", list, "--slide-seconds", std::to_string(p.slide_seconds),
                                 "--duration", std::to_string(std::max(1.0, p.duration - ss))});
        if (p.slide_captions) args.push_back("--slide-captions");
        if (p.places_online) args.push_back("--places-online");
        if (p.session_files.empty()) args.insert(args.end(), {"--input", "silence"});
        for (auto& f : p.session_files) args.insert(args.end(), {"--input", f});
        if (p.session_files.size() > 1) {
            std::string durs;
            for (double d : p.session_durations) durs += (durs.empty() ? "" : ",") + std::to_string(d);
            args.insert(args.end(), {"--crossfade", std::to_string(p.crossfade), "--durations", durs});
        }
        args.insert(args.end(), p.stream_args.begin(), p.stream_args.end());
        return args;
    }
    if (p.mode == Mode::Visualize) {
        args = {viz_executable(), "--ss", std::to_string(ss)};
        if (session) {
            std::string durs;
            for (double d : p.session_durations) durs += (durs.empty() ? "" : ",") + std::to_string(d);
            for (auto& f : p.session_files) args.insert(args.end(), {"--input", f});
            args.insert(args.end(), {"--crossfade", std::to_string(p.crossfade), "--durations", durs});
        } else {
            args.insert(args.end(), {"--input", p.source});
            if (p.live) args.insert(args.end(), {"--name", display_name(p.source)});
        }
        if (!p.gains.empty()) {
            std::string g;
            for (double x : p.gains) g += (g.empty() ? "" : ",") + std::to_string(x);
            args.insert(args.end(), {"--gains", g});
        }
        args.insert(args.end(), p.stream_args.begin(), p.stream_args.end());
        return args;
    }
    if (session) {  // plain audio session: crossfaded MP3 stream
        args = {"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error"};
        auto dec = session_decoder_args(p.session_files, p.session_durations, p.crossfade, ss, 0, p.gains, p.afilter);
        args.insert(args.end(), dec.begin(), dec.end());
        args.insert(args.end(), {"-map", "[mix]", "-c:a", "libmp3lame", "-b:a", "320k", "-ar", "44100", "-f", "mp3", "pipe:1"});
        return args;
    }
    if (p.live && starts_with(p.source, "screen:")) {
        args = {capture_executable()};
        args.insert(args.end(), p.stream_args.begin(), p.stream_args.end());
        return args;
    }
    args = {"ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error"};
    if (p.live) {
        auto in = live_input_args(p.source);
        args.insert(args.end(), in.begin(), in.end());
    } else {
        if (ss > 0) { args.push_back("-ss"); args.push_back(std::to_string(ss)); }
        args.insert(args.end(), {"-i", p.source});
    }
    if (p.video_stream >= 0) {
        const std::string v = "0:" + std::to_string(p.video_stream);
        H264Params hp;
        hp.film = true;
        hp.gop = 50;
        const std::string encoder = p.mode == Mode::Transcode ? choose_h264_encoder(p.encoder_pref, hp) : "";
        const std::string upload = h264_upload_filter(encoder);  // hardware encoders that take pictures in GPU memory
        const Track* sub = p.subtitle_sel >= 0 ? &p.subtitle_tracks[size_t(p.subtitle_sel)] : nullptr;
        if (sub && !sub->text) {
            // bitmap subtitles (PGS/DVD): overlay the subtitle stream onto the picture
            std::string fc = "[" + v + "][0:" + std::to_string(p.subtitle_stream) + "]overlay=(W-w)/2:H-h";
            if (!p.vfilter.empty()) fc += "," + p.vfilter;
            if (!upload.empty()) fc += "," + upload;
            args.insert(args.end(), {"-filter_complex", fc + "[v]", "-map", "[v]"});
        } else {
            args.insert(args.end(), {"-map", v});
            std::string vf = p.vfilter;
            if (sub) {
                // text subtitles via libass; the filter reads the file itself, so after an input
                // seek the frame timestamps are shifted to the original timeline and back again
                std::string sf = sub->file.empty()
                                     ? "subtitles=filename=" + subtitle_link(p.source) + ":si=" + std::to_string(p.subtitle_sel)
                                     : "subtitles=filename=" + subtitle_link(sub->file);
                if (!sub->charenc.empty()) sf += ":charenc=" + sub->charenc;
                if (sub->codec == "subrip" || sub->codec == "webvtt" || sub->codec == "mov_text") {
                    // plain subtitles: size/position from the settings (libass script height 288)
                    static const int sizes[] = {16, 20, 24, 28}, margins[] = {14, 32, 52};
                    sf += ":force_style='FontName=Sans,Bold=1,Outline=1.6,Shadow=0.8,FontSize=" +
                          std::to_string(sizes[std::clamp(p.sub_size, 0, 3)]) +
                          ",MarginV=" + std::to_string(margins[std::clamp(p.sub_pos, 0, 2)]) + "'";
                }
                if (ss > 0) sf = "setpts=PTS+" + std::to_string(ss) + "/TB," + sf + ",setpts=PTS-STARTPTS";
                vf = vf.empty() ? sf : sf + "," + vf;
            }
            if (!upload.empty()) vf += (vf.empty() ? "" : ",") + upload;
            if (!vf.empty()) args.insert(args.end(), {"-vf", vf});
        }
        if (p.audio_stream >= 0) args.insert(args.end(), {"-map", "0:" + std::to_string(p.audio_stream)});
        if (p.mode == Mode::Transcode) {
            auto va = h264_args(encoder, hp);
            args.insert(args.end(), va.begin(), va.end());
        }
    }
    args.insert(args.end(), p.stream_args.begin(), p.stream_args.end());
    args.push_back("pipe:1");
    return args;
}

std::string content_features(const Plan& p) {
    std::string s;
    if (!p.dlna_pn.empty()) s += "DLNA.ORG_PN=" + p.dlna_pn + ";";
    if (is_streamed(p)) s += "DLNA.ORG_OP=00;DLNA.ORG_CI=1;";
    else s += "DLNA.ORG_OP=01;DLNA.ORG_CI=0;";
    // flags: streaming/interactive transfer mode, background transfer, DLNA 1.5
    s += p.kind == Kind::Image ? "DLNA.ORG_FLAGS=00d00000000000000000000000000000"
                               : "DLNA.ORG_FLAGS=01700000000000000000000000000000";
    return s;
}

std::string didl_metadata(const Plan& p, const std::string& url, const std::string& title) {
    std::string res = "<res protocolInfo=\"http-get:*:" + p.mime + ":" + content_features(p) + "\"";
    if (p.duration > 0) res += " duration=\"" + fmt_time(p.duration) + ".000\"";
    if (!is_streamed(p) && p.size > 0) res += " size=\"" + std::to_string(p.size) + "\"";
    res += ">" + xml_escape(url) + "</res>";
    return "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\" "
           "xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
           "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\" "
           "xmlns:dlna=\"urn:schemas-dlna-org:metadata-1-0/\">"
           "<item id=\"visualtv-1\" parentID=\"0\" restricted=\"1\">"
           "<dc:title>" + xml_escape(title) + "</dc:title>"
           "<upnp:class>" + p.upnp_class + "</upnp:class>" + res +
           "</item></DIDL-Lite>";
}

}  // namespace visualtv
