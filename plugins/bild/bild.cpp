// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Bild – shipped plugin: picture filters for videos (sharpen, stronger colours, denoise).
#include "visualtv_sdk.hpp"

using namespace lgsdk;

namespace {

const VtParam kSharpParams[] = {slider("amount", "Stärke", 0.2f, 2.0f, 0.8f, 0.1f, nullptr, 1, VT_PARAM_RESTART)};
const VtMediaFilter kSharp = {header(sizeof(VtMediaFilter), "sharpen", "Schärfen", "Macht unscharfe Videos knackiger"),
                              nullptr, "unsharp=5:5:{amount}:5:5:0", VT_FILTER_VIDEO, nullptr};

const VtParam kColourParams[] = {
    slider("sat", "Sättigung", 0.5f, 2.0f, 1.3f, 0.05f, "×", 2, VT_PARAM_RESTART),
    slider("contrast", "Kontrast", 0.7f, 1.5f, 1.05f, 0.05f, "×", 2, VT_PARAM_RESTART),
};
const VtMediaFilter kColour = {header(sizeof(VtMediaFilter), "colours", "Kräftige Farben", "Mehr Farbe und Kontrast für blasse Videos"),
                               nullptr, "eq=saturation={sat}:contrast={contrast}", VT_FILTER_VIDEO, nullptr};

const VtParam kDenoiseParams[] = {slider("strength", "Stärke", 1, 10, 4, 0.5f, nullptr, 1, VT_PARAM_RESTART)};
const VtMediaFilter kDenoise = {header(sizeof(VtMediaFilter), "denoise", "Entrauschen", "Glättet Bildrauschen alter oder dunkler Aufnahmen"),
                                nullptr, "hqdn3d={strength}", VT_FILTER_VIDEO, nullptr};

const VtExtension kExt[] = {
    extension(VT_EXT_MEDIA_FILTER, &kSharp, kSharpParams, false),
    extension(VT_EXT_MEDIA_FILTER, &kColour, kColourParams, false),
    extension(VT_EXT_MEDIA_FILTER, &kDenoise, kDenoiseParams, false),
};

}  // namespace

VTSDK_PLUGIN(plugin_info("de.visualtv.bild", "Bild", kExt)
                 .version("1.0")
                 .author("Patrick Baumgartner")
                 .released("2026-11-07")
                 .about("Bildfilter für Videos. Eingeschaltet wird jedes Video neu kodiert (braucht Rechenleistung).")
                 .license_("Apache-2.0"))
