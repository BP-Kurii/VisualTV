// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Zusatz-Themes – shipped plugin: two more colour themes for the application window.
#include "visualtv_sdk.hpp"

using namespace lgsdk;

namespace {

const VtTheme kSunset = {header(sizeof(VtTheme), "sunset", "Sonnenuntergang", "Warmes Orange und Violett auf dunklem Grund"),
                         0xff2a0f2e, 0xff0d0610,  // window gradient
                         0xffff6b35, 0xffc2185b,  // backdrop lights
                         0x16ffe6d0, 0x30ffb38a,  // panels
                         0xffff8c42, 0xffe040fb,  // accents
                         0xfffff1e6, 0xffcfa59a,  // text
                         0xff200b1c, 1};
const VtTheme kGlacier = {header(sizeof(VtTheme), "glacier", "Gletscher (hell)", "Kühles Weiß und Eisblau"),
                          0xffeef6fb, 0xffcfe3ee,
                          0xff7fd1ff, 0xffb4a7ff,
                          0xb0ffffff, 0x30204060,
                          0xff1e88e5, 0xff00acc1,
                          0xff12263a, 0xff5c7088,
                          0xff1b2a3a, 0};

const VtExtension kExt[] = {extension(VT_EXT_THEME, &kSunset), extension(VT_EXT_THEME, &kGlacier)};

}  // namespace

VTSDK_PLUGIN(plugin_info("de.visualtv.themes", "Zusatz-Themes", kExt)
                 .version("1.0")
                 .author("Patrick Baumgartner")
                 .released("2026-11-07")
                 .about("Zwei weitere Farbschemata für das Programmfenster (Optionen › Allgemein › Theme)")
                 .license_("Apache-2.0"))
