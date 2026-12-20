// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Photo metadata from JPEG EXIF: orientation, date taken, GPS position – and a place name for it.
#include <optional>
#include <string>

namespace visualtv {

struct ExifInfo {
    int orientation = 1;       // 1 = upright; 2–8 = mirrored/rotated (EXIF tag 0x0112)
    std::string datetime;      // "2023:05:12 18:42:07" (DateTimeOriginal, else DateTime)
    bool has_gps = false;
    double lat = 0, lon = 0;   // degrees, south/west negative
};
std::optional<ExifInfo> read_exif(const std::string& path);  // nullopt: no JPEG/EXIF

std::string german_date(const std::string& exif_datetime);  // "12. Mai 2023"
// "Malcesine, Italien" via OpenStreetMap Nominatim (cached in ~/.cache/visualtv/places.tsv, ≤ 1 request/s);
// offline: only the cache. "" if unknown.
std::string place_name(double lat, double lon, bool online);
// "12. Mai 2023 · Malcesine, Italien" (parts that are missing are left out)
std::string photo_caption(const std::string& path, bool online);

}  // namespace visualtv
