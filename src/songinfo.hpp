// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Song details from MusicBrainz (optional, online): the proper artist / title, album, year of the first release
// and genre. Results – also "not found" – are cached, so each song is asked for at most once (misses again
// after a week).
#include <optional>
#include <string>

namespace visualtv {

struct SongInfo {
    std::string artist, title, album, genre;  // genre: up to three MusicBrainz genres / tags, most voted first
    int year = 0;                             // first release (0 unknown)
};

// Cleans up a title as found in file names / video downloads: "(Official Video)", "[HD]", "(128kbit_AAC)",
// "(480p_H.264-AAC)" … are removed; an artist prefix ("Artist - Title" or "Artist Title" with the known
// artist) is cut off.
std::string clean_title(const std::string& title, const std::string& artist = "");
// Splits "Artist - Title" (ICY stream titles, file names); artist empty if there is no separator.
std::pair<std::string, std::string> split_artist_title(const std::string& s);

// From the cache; with online = true missing songs are looked up (blocks up to ~10 s – call in the background).
std::optional<SongInfo> song_info(const std::string& artist, const std::string& title, bool online);

}  // namespace visualtv
