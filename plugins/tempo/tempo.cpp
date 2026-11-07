// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Tempo – shipped plugin: playback speed for videos and music (like VLC's), with a control in the
// main window. Picture: setpts, sound: atempo (keeps the pitch).
#include "lgcast_sdk.hpp"

using namespace lgsdk;

namespace {

const LgParam kParams[] = {
    slider("speed", "Geschwindigkeit", 0.5f, 2.0f, 1.0f, 0.05f, "×", 2, LG_PARAM_MAIN_WINDOW | LG_PARAM_RESTART,
           "0,5× halb so schnell … 2× doppelt so schnell; die Tonhöhe bleibt gleich"),
};
const LgMediaFilter kSpeed = {
    header(sizeof(LgMediaFilter), "speed", "Abspielgeschwindigkeit",
           "Videos und Musik schneller oder langsamer abspielen – Regler im Hauptfenster"),
    "atempo={speed}", "setpts=PTS/{speed}", LG_FILTER_MUSIC | LG_FILTER_VIDEO, "speed"};

const LgExtension kExt[] = {extension(LG_EXT_MEDIA_FILTER, &kSpeed, kParams, false)};

}  // namespace

LGSDK_PLUGIN(plugin_info("de.lgcast.tempo", "Tempo", kExt)
                 .version("1.0")
                 .author("Patrick Baumgartner")
                 .released("2026-11-07")
                 .about("Abspielgeschwindigkeit wie beim VLC Media Player. Eingeschaltet werden Videos und Musik "
                        "umgewandelt; eine Änderung startet die laufende Wiedergabe an derselben Stelle neu.")
                 .license_("Apache-2.0"))
