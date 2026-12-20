// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Plugins: shared libraries in the application's and the user's plugin folder that add visualizations,
// themes, audio/video filters, slideshow transitions, photo filters and TV controls (see sdk/visualtv_plugin.h).
// Every process (GUI, CLI, visualtv-viz) loads them on first use. Which plugins / extensions are switched
// off is kept in <config>/plugins.conf, written by the GUI's options window.
#include "../sdk/visualtv_plugin.h"

#include <string>
#include <vector>

namespace visualtv::plugins {

struct Param {
    std::string id, label, description, unit;
    uint32_t kind = VT_PARAM_SLIDER, flags = 0;
    float min = 0, max = 1, step = 0.1f, def = 0;
    int decimals = 2;
    std::vector<std::string> choices;
    std::string key;           // "<plugin id>/<extension id>/<param id>"
};

struct Extension {
    uint32_t type = 0;  // VtExtensionType
    std::string id, name, description;
    bool default_enabled = true;
    bool enabled = false;      // effective: plugin on and extension on
    const void* desc = nullptr;
    std::string key;           // "<plugin id>/<extension id>"
    std::vector<Param> params;
};

struct Plugin {
    std::string file;          // full path
    bool user = false;         // from the user's folder (else shipped with the application)
    // from the plugin (empty if it could not be loaded)
    std::string id, name, version, author, email, website, release_date, description, license;
    uint32_t api = 0, min_api = 0;
    bool loaded = false;       // usable (compatible, initialised)
    std::string error;         // why not, in German
    bool enabled = true;       // switched on by the user
    bool shadowed = false;     // a plugin with the same id in the user's folder replaces this one
    std::vector<Extension> ext;
};

// All plugin files found (loaded on the first call). Thread-safe.
const std::vector<Plugin>& all();
// Enabled extensions of one type, in a stable order.
std::vector<const Extension*> active(uint32_t type);

std::vector<std::string> app_dirs();  // shipped plugins (first existing ones)
std::string user_dir();               // created if missing

// User choices (plugins.conf). key = "<plugin id>" or "<plugin id>/<extension id>". Takes effect for
// newly started processes; the GUI calls reload() to refresh its own list.
bool is_enabled(const std::string& key, bool default_on);
void set_enabled(const std::string& key, bool on);
void reload_settings();  // re-read plugins.conf and update `enabled` flags (libraries stay loaded)

// Setting values (plugins.conf, "set <key> <value>"); the default if never changed.
float param_value(const Param& p);
void set_param_value(const std::string& key, float v);
std::string format_value(const Param& p, float v);  // with the param's decimals, '.' as decimal point
// a filter text with every {param_id} replaced by the current value
std::string expand(const Extension& x, const char* text);

// Enabled media filters for music (video = false) or videos, joined with ','; speed = product of all
// speed settings (1 = normal). Empty strings if none. live: radio / PC sound – filters that change the
// speed are left out (a live source can't play faster than it arrives).
struct Filters { std::string audio, video; double speed = 1.0; };
Filters media_filters(bool video, bool live = false);

// The table handed to plugins. visualtv_viz fills in the canvas functions (install_viz_host()).
VtHost& host_table();

const char* type_name(uint32_t type);  // German, e.g. "Visualisierung"
std::string plugin_ext();              // ".so" / ".dll"

}  // namespace visualtv::plugins
