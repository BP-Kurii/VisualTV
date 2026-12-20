// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <optional>
#include <cstdint>
#include <string>
#include <sys/types.h>
#include <vector>

namespace visualtv {

std::string trim(const std::string& s);
std::string lower(std::string s);
bool starts_with(const std::string& s, const std::string& prefix);
bool ends_with(const std::string& s, const std::string& suffix);
std::vector<std::string> split(const std::string& s, char delim);

std::string xml_escape(const std::string& s);
std::string xml_unescape(const std::string& s);
// Content of the first element whose local name (namespace prefix ignored) is `tag`,
// searching from `from`. `end_pos` receives the position after the closing tag.
std::optional<std::string> xml_tag(const std::string& xml, const std::string& tag,
                                   size_t from = 0, size_t* end_pos = nullptr);

std::string fmt_time(double sec);          // H:MM:SS, "-:--:--" if unknown
double parse_time(const std::string& s);   // H:MM:SS(.fff) -> seconds, -1 on failure
std::string url_encode(const std::string& s);

std::string basename_of(const std::string& path);
std::string extension_of(const std::string& path);  // lower-case, without dot
// The app was called "LG Cast" before: moves the old lgcast folders (settings, cache, data) to the visualtv ones
// once, if the new ones don't exist yet. Called by the dir functions below (and early by the GUI, before QSettings).
void migrate_old_name();
std::string cache_dir();                             // created if missing
std::string config_dir();                            // created if missing
// VisualTV's own copy of ffmpeg/ffprobe (set up from the GUI when the system has none):
// Windows %LOCALAPPDATA%/visualtv/ffmpeg/bin, Linux ~/.local/share/visualtv/ffmpeg/bin (not created here)
std::string tools_dir();
// Put tools_dir() in front of this process's PATH if it exists – every program calls this at start, so
// "ffmpeg" / "ffprobe" (also in child processes) find that copy. Returns true if it was added.
bool use_tools_dir();
void make_dir(const std::string& path);              // one level, private (0700); no error if it exists

// Run a program (no shell) and capture stdout. Returns exit status or -1.
int run_capture(const std::vector<std::string>& argv, std::string& out);
// Same, but captures stderr (stdout is discarded).
int run_capture_err(const std::vector<std::string>& argv, std::string& err);
// Spawn a program with stdout connected to a pipe; stderr goes to `stderr_file`.
pid_t spawn_reader(const std::vector<std::string>& argv, int& out_fd, const std::string& stderr_file);

// Spawn a program whose stdin is a pipe (returned in `in_fd`); stdout is inherited.
pid_t spawn_writer(const std::vector<std::string>& argv, int& in_fd, const std::string& stderr_file);

// Path of a helper program next to this one ("visualtv-viz" → …/visualtv-viz[.exe]); just `name` (PATH) if not there.
std::string sibling_executable(const std::string& name);
// A path ffmpeg can take as a filter option value (subtitles=filename=…): no ':' '\'' '[' … problems.
std::string filter_safe_path(const std::string& path);
// A path as a filter option value without creating anything: unchanged when harmless, otherwise quoted/escaped
// (Windows: always – "C:" alone needs it).
std::string filter_path(const std::string& path);
// drawtext font option for a bold sans-serif system font ("fontfile=…"; "font=Sans" if none found). With `text`:
// a font that has all of its characters (lyrics in Punjabi, Japanese, Russian …); "" if no installed font has them.
std::string drawtext_font_option(const std::string& text = "");
// Unicode code points of a UTF-8 string (invalid bytes are skipped)
std::vector<uint32_t> utf8_codepoints(const std::string& s);

// Ask a spawned process to stop (SIGTERM; on Windows it is ended) / wait for it and get its exit code (-1 = unknown).
void terminate_process(pid_t pid);
int wait_process(pid_t pid);

}  // namespace visualtv
