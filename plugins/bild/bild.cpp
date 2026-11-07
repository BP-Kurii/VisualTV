// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Bild – shipped plugin: picture filters for videos (sharpen, stronger colours, denoise).
#include "lgcast_sdk.hpp"

using namespace lgsdk;

namespace {

const LgParam kSharpParams[] = {slider("amount", "Stärke", 0.2f, 2.0f, 0.8f, 0.1f, nullptr, 1, LG_PARAM_RESTART)};
const LgMediaFilter kSharp = {header(sizeof(LgMediaFilter), "sharpen", "Schärfen", "Macht unscharfe Videos knackiger"),
                              nullptr, "unsharp=5:5:{amount}:5:5:0", LG_FILTER_VIDEO, nullptr};

const LgParam kColourParams[] = {
    slider("sat", "Sättigung", 0.5f, 2.0f, 1.3f, 0.05f, "×", 2, LG_PARAM_RESTART),
    slider("contrast", "Kontrast", 0.7f, 1.5f, 1.05f, 0.05f, "×", 2, LG_PARAM_RESTART),
};
const LgMediaFilter kColour = {header(sizeof(LgMediaFilter), "colours", "Kräftige Farben", "Mehr Farbe und Kontrast für blasse Videos"),
                               nullptr, "eq=saturation={sat}:contrast={contrast}", LG_FILTER_VIDEO, nullptr};

const LgParam kDenoiseParams[] = {slider("strength", "Stärke", 1, 10, 4, 0.5f, nullptr, 1, LG_PARAM_RESTART)};
const LgMediaFilter kDenoise = {header(sizeof(LgMediaFilter), "denoise", "Entrauschen", "Glättet Bildrauschen alter oder dunkler Aufnahmen"),
                                nullptr, "hqdn3d={strength}", LG_FILTER_VIDEO, nullptr};

const LgExtension kExt[] = {
    extension(LG_EXT_MEDIA_FILTER, &kSharp, kSharpParams, false),
    extension(LG_EXT_MEDIA_FILTER, &kColour, kColourParams, false),
    extension(LG_EXT_MEDIA_FILTER, &kDenoise, kDenoiseParams, false),
};

}  // namespace

LGSDK_PLUGIN(plugin_info("de.lgcast.bild", "Bild", kExt)
                 .version("1.0")
                 .author("Patrick Baumgartner")
                 .released("2026-11-07")
                 .about("Bildfilter für Videos. Eingeschaltet wird jedes Video neu kodiert (braucht Rechenleistung).")
                 .license_("Apache-2.0"))
