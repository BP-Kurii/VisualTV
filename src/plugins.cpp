// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "plugins.hpp"

#include "util.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

#ifndef VISUALTV_VERSION
#define VISUALTV_VERSION "1.0.1"
#endif

namespace fs = std::filesystem;

namespace visualtv::plugins {

namespace {

std::mutex mu;
std::vector<Plugin>* list = nullptr;  // never freed: plugins stay loaded until the process ends
std::map<std::string, bool> choices;  // plugins.conf: on/off
std::map<std::string, float> values;  // plugins.conf: settings

float host_get_param(const char* plugin, const char* ext, const char* param);

std::string conf_path() { return config_dir() + "/plugins.conf"; }

void read_conf() {
    choices.clear();
    values.clear();
    std::ifstream in(fs::u8path(conf_path()));
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto sp = line.find(' ');
        if (sp == std::string::npos) continue;
        const std::string what = line.substr(0, sp), key = line.substr(sp + 1);
        if (what == "on") choices[key] = true;
        else if (what == "off") choices[key] = false;
        else if (what == "set") {
            const auto sp2 = key.rfind(' ');
            if (sp2 != std::string::npos) values[key.substr(0, sp2)] = std::strtof(key.c_str() + sp2 + 1, nullptr);
        }
    }
}

void write_conf() {
    const std::string tmp = conf_path() + ".tmp";
    {
        std::ofstream out(fs::u8path(tmp), std::ios::trunc);
        out << "# VisualTV: plugins and plugin parts switched on/off by the user (options window → Plugins)\n";
        for (const auto& [k, v] : choices) out << (v ? "on " : "off ") << k << "\n";
        for (const auto& [k, v] : values) {
            char b[32];
            std::snprintf(b, sizeof b, "%.4f", double(v));
            std::string t = b;
            for (auto& ch : t) if (ch == ',') ch = '.';  // locale-proof
            out << "set " << k << " " << t << "\n";
        }
    }
    std::error_code ec;
    fs::rename(fs::u8path(tmp), fs::u8path(conf_path()), ec);
}

std::string str(const char* s) { return s ? s : ""; }

std::string exe_dir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(sizeof buf / sizeof buf[0]));
    if (n == 0) return ".";
    return fs::path(std::wstring(buf, n)).parent_path().u8string();
#else
    char buf[4096];
    const ssize_t n = ::readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n <= 0) return ".";
    return fs::path(std::string(buf, size_t(n))).parent_path().u8string();
#endif
}

void host_log(const char* id, const char* msg) { std::fprintf(stderr, "[Plugin %s] %s\n", id ? id : "?", msg ? msg : ""); }

const VtHost* init_host() {
    VtHost& h = host_table();
    h.struct_size = sizeof(VtHost);
    h.api_version = VISUALTV_PLUGIN_API;
    h.app_version = VISUALTV_VERSION;
    h.log = &host_log;
    h.get_param = &host_get_param;
    return &h;
}

void* open_lib(const fs::path& p, std::string& err) {
#ifdef _WIN32
    HMODULE m = LoadLibraryExW(p.wstring().c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) err = i18n::fmt("core.plugins.load_failed_code", {std::to_string(GetLastError())});
    return reinterpret_cast<void*>(m);
#else
    void* m = ::dlopen(p.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!m) { const char* e = ::dlerror(); err = i18n::fmt("core.plugins.load_failed", {e ? e : "?"}); }
    return m;
#endif
}

void* find_sym(void* lib, const char* name) {
#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(lib), name));
#else
    return ::dlsym(lib, name);
#endif
}

void close_lib(void* lib) {
#ifdef _WIN32
    FreeLibrary(reinterpret_cast<HMODULE>(lib));
#else
    ::dlclose(lib);
#endif
}

bool type_known(uint32_t t) { return t >= VT_EXT_VISUALIZATION && t <= VT_EXT_TV_CONTROL; }

// minimal descriptor size per type (API level 1)
size_t desc_size(uint32_t t) {
    switch (t) {
        case VT_EXT_VISUALIZATION: return sizeof(VtVisualization);
        case VT_EXT_THEME: return sizeof(VtTheme);
        case VT_EXT_MEDIA_FILTER: return sizeof(VtMediaFilter);
        case VT_EXT_SLIDE_TRANSITION: return sizeof(VtSlideTransition);
        case VT_EXT_PHOTO_FILTER: return sizeof(VtPhotoFilter);
        case VT_EXT_TV_CONTROL: return sizeof(VtTvControl);
    }
    return 0;
}

Plugin load_one(const fs::path& file, bool user, const VtHost* host) {
    Plugin p;
    p.file = file.u8string();
    p.user = user;
    p.id = file.stem().u8string();  // until the plugin tells its own
    p.name = p.id;
    void* lib = open_lib(file, p.error);
    if (!lib) return p;
    auto init = reinterpret_cast<VtPluginInitFn>(find_sym(lib, VISUALTV_PLUGIN_ENTRY));
    if (!init) { p.error = i18n::tr("core.plugins.no_plugin"); close_lib(lib); return p; }
    const VtPluginInfo* info = init(host);
    if (!info || info->struct_size < sizeof(VtPluginInfo) - sizeof(uint32_t) - sizeof(void*) || !info->id || !*info->id) {
        p.error = i18n::tr("core.plugins.no_register");
        return p;  // library stays loaded: it may have started something
    }
    p.id = info->id;
    p.name = info->name && *info->name ? info->name : info->id;
    p.version = str(info->version); p.author = str(info->author); p.email = str(info->email);
    p.website = str(info->website); p.release_date = str(info->release_date);
    p.description = str(info->description); p.license = str(info->license);
    p.api = info->api_version;
    p.min_api = info->min_api ? info->min_api : info->api_version;
    if (p.api < VISUALTV_PLUGIN_API_OLDEST) {
        p.error = i18n::fmt("core.plugins.too_old", {std::to_string(p.api), std::to_string(VISUALTV_PLUGIN_API_OLDEST)});
        return p;
    }
    if (p.min_api > VISUALTV_PLUGIN_API) {
        p.error = i18n::fmt("core.plugins.too_new", {std::to_string(p.min_api), std::to_string(VISUALTV_PLUGIN_API)});
        return p;
    }
    std::set<std::string> seen;
    for (uint32_t i = 0; i < info->n_extensions && info->extensions; ++i) {
        const VtExtension& e = info->extensions[i];
        if (!type_known(e.type) || !e.desc) continue;  // a newer kind of extension: skipped quietly
        const auto* hd = static_cast<const VtExtHeader*>(e.desc);
        if (hd->struct_size < desc_size(e.type) || !hd->id || !*hd->id || !seen.insert(hd->id).second) continue;
        Extension x;
        x.type = e.type;
        x.id = hd->id;
        x.name = hd->name && *hd->name ? hd->name : hd->id;
        x.description = str(hd->description);
        x.default_enabled = e.default_enabled != 0;
        x.desc = e.desc;
        x.key = p.id + "/" + x.id;
        std::set<std::string> pseen;
        for (uint32_t k = 0; k < e.n_params && e.params; ++k) {
            const VtParam& q = e.params[k];
            if (q.struct_size < sizeof(VtParam) || !q.id || !*q.id || !pseen.insert(q.id).second) continue;
            if (q.kind < VT_PARAM_SLIDER || q.kind > VT_PARAM_CHOICE) continue;
            Param r;
            r.id = q.id;
            r.label = q.label && *q.label ? q.label : q.id;
            r.description = str(q.description);
            r.unit = str(q.unit);
            r.kind = q.kind;
            r.flags = q.flags;
            r.min = q.min; r.max = q.max > q.min ? q.max : q.min + 1.f;
            r.step = q.step > 0 ? q.step : (r.max - r.min) / 100.f;
            r.def = std::clamp(q.def, r.min, r.max);
            r.decimals = std::clamp(int(q.decimals), 0, 6);
            if (q.kind == VT_PARAM_SWITCH) { r.min = 0; r.max = 1; r.step = 1; r.decimals = 0; }
            if (q.kind == VT_PARAM_CHOICE) {
                std::string c = str(q.choices);
                size_t a = 0;
                while (a <= c.size()) {
                    const size_t b = c.find('|', a);
                    r.choices.push_back(c.substr(a, b == std::string::npos ? std::string::npos : b - a));
                    if (b == std::string::npos) break;
                    a = b + 1;
                }
                r.min = 0; r.max = float(std::max<size_t>(1, r.choices.size()) - 1); r.step = 1; r.decimals = 0;
                r.def = std::clamp(std::round(q.def), r.min, r.max);
            }
            r.key = x.key + "/" + r.id;
            x.params.push_back(std::move(r));
        }
        p.ext.push_back(std::move(x));
    }
    p.loaded = true;
    // translations shipped with the plugin: "<file name>.<code>.json" next to the library
    i18n::add_plugin_files((file.parent_path() / file.stem()).u8string());
    return p;
}

void apply_choices(std::vector<Plugin>& v) {
    for (auto& p : v) {
        auto it = choices.find(p.id);
        p.enabled = it == choices.end() ? true : it->second;
        for (auto& x : p.ext) {
            auto jt = choices.find(x.key);
            const bool on = jt == choices.end() ? x.default_enabled : jt->second;
            x.enabled = on && p.enabled && p.loaded && !p.shadowed;
        }
    }
}

std::vector<Plugin>& load_all() {
    if (list) return *list;
    list = new std::vector<Plugin>();
    read_conf();
    if (std::getenv("VISUALTV_NO_PLUGINS")) return *list;
    const VtHost* host = init_host();
    const std::string ext = plugin_ext();
    auto scan = [&](const std::string& dir, bool user) {
        std::error_code ec;
        std::vector<fs::path> files;
        for (fs::directory_iterator it(fs::u8path(dir), ec), end; !ec && it != end; it.increment(ec))
            if (it->is_regular_file(ec) && it->path().extension().u8string() == ext) files.push_back(it->path());
        std::sort(files.begin(), files.end());
        for (const auto& f : files) list->push_back(load_one(f, user, host));
    };
    for (const auto& d : app_dirs()) scan(d, false);
    scan(user_dir(), true);
    // the same id twice: the user's copy wins, otherwise the first one found
    for (size_t i = 0; i < list->size(); ++i) {
        auto& a = (*list)[i];
        if (!a.loaded) continue;
        for (size_t j = 0; j < list->size(); ++j) {
            auto& b = (*list)[j];
            if (i == j || !b.loaded || b.shadowed || a.id != b.id) continue;
            if (b.user && !a.user) { a.shadowed = true; break; }
            if (b.user == a.user && j < i) { a.shadowed = true; break; }
        }
    }
    apply_choices(*list);
    return *list;
}

}  // namespace

VtHost& host_table() {
    static VtHost h{};
    return h;
}

std::string plugin_ext() {
#ifdef _WIN32
    return ".dll";
#else
    return ".so";
#endif
}

std::vector<std::string> app_dirs() {
    const fs::path exe = fs::u8path(exe_dir());
    std::vector<std::string> out;
    std::error_code ec;
    for (const fs::path& d : {exe / "plugins", exe.parent_path() / "lib" / "visualtv" / "plugins"})
        if (fs::is_directory(d, ec)) out.push_back(d.lexically_normal().u8string());
    return out;
}

std::string user_dir() {
    migrate_old_name();
#ifdef _WIN32
    const std::string d = config_dir() + "/plugins";  // %APPDATA%\visualtv\plugins
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    const std::string base = xdg && *xdg ? std::string(xdg) : std::string(std::getenv("HOME") ? std::getenv("HOME") : "/tmp") + "/.local/share";
    const std::string d = base + "/visualtv/plugins";
#endif
    std::error_code ec;
    fs::create_directories(fs::u8path(d), ec);
    return d;
}

const std::vector<Plugin>& all() {
    std::lock_guard<std::mutex> l(mu);
    return load_all();
}

std::vector<const Extension*> active(uint32_t type) {
    std::lock_guard<std::mutex> l(mu);
    std::vector<const Extension*> out;
    for (const auto& p : load_all())
        for (const auto& x : p.ext)
            if (x.type == type && x.enabled) out.push_back(&x);
    return out;
}

bool is_enabled(const std::string& key, bool default_on) {
    std::lock_guard<std::mutex> l(mu);
    load_all();
    auto it = choices.find(key);
    return it == choices.end() ? default_on : it->second;
}

void set_enabled(const std::string& key, bool on) {
    std::lock_guard<std::mutex> l(mu);
    load_all();
    read_conf();
    choices[key] = on;
    write_conf();
    apply_choices(*list);
}

void reload_settings() {
    std::lock_guard<std::mutex> l(mu);
    load_all();
    read_conf();
    apply_choices(*list);
}

namespace {
float value_locked(const Param& p) {
    auto it = values.find(p.key);
    float v = it == values.end() ? p.def : it->second;
    v = std::clamp(v, p.min, p.max);
    if (p.kind != VT_PARAM_SLIDER) v = std::round(v);
    return v;
}
float host_get_param(const char* plugin, const char* ext, const char* param) {
    if (!plugin || !ext || !param) return 0.f;
    std::lock_guard<std::mutex> l(mu);
    for (const auto& p : load_all())
        if (p.id == plugin && !p.shadowed)
            for (const auto& x : p.ext)
                if (x.id == ext)
                    for (const auto& q : x.params)
                        if (q.id == param) return value_locked(q);
    return 0.f;
}
}  // namespace

float param_value(const Param& p) {
    std::lock_guard<std::mutex> l(mu);
    load_all();
    return value_locked(p);
}

void set_param_value(const std::string& key, float v) {
    std::lock_guard<std::mutex> l(mu);
    load_all();
    read_conf();
    values[key] = v;
    write_conf();
}

std::string format_value(const Param& p, float v) {
    char b[48];
    std::snprintf(b, sizeof b, "%.*f", p.decimals, double(v));
    std::string t = b;
    for (auto& ch : t) if (ch == ',') ch = '.';
    return t;
}

std::string expand(const Extension& x, const char* text) {
    std::string s = text ? text : "", out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '{') {
            const size_t e = s.find('}', i);
            if (e != std::string::npos) {
                const std::string id = s.substr(i + 1, e - i - 1);
                bool done = false;
                for (const auto& q : x.params)
                    if (q.id == id) { out += format_value(q, param_value(q)); done = true; break; }
                if (done) { i = e; continue; }
            }
        }
        out += s[i];
    }
    return out;
}

Filters media_filters(bool video, bool live) {
    Filters f;
    for (const Extension* x : active(VT_EXT_MEDIA_FILTER)) {
        const auto* d = static_cast<const VtMediaFilter*>(x->desc);
        if (!(d->applies & (video ? VT_FILTER_VIDEO : VT_FILTER_MUSIC))) continue;
        if (live && d->speed && *d->speed) continue;
        if (d->audio && *d->audio) f.audio += (f.audio.empty() ? "" : ",") + expand(*x, d->audio);
        if (video && d->video && *d->video) f.video += (f.video.empty() ? "" : ",") + expand(*x, d->video);
        if (d->speed && *d->speed)
            for (const auto& q : x->params)
                if (q.id == d->speed) f.speed *= std::max(0.05f, param_value(q));
    }
    return f;
}

const char* type_name(uint32_t type) {
    switch (type) {
        case VT_EXT_VISUALIZATION: return i18n::tr("core.plugins.type.visualization");
        case VT_EXT_THEME: return i18n::tr("core.plugins.type.theme");
        case VT_EXT_MEDIA_FILTER: return i18n::tr("core.plugins.type.media_filter");
        case VT_EXT_SLIDE_TRANSITION: return i18n::tr("core.plugins.type.slide_transition");
        case VT_EXT_PHOTO_FILTER: return i18n::tr("core.plugins.type.photo_filter");
        case VT_EXT_TV_CONTROL: return i18n::tr("core.plugins.type.tv_control");
    }
    return "?";
}

}  // namespace visualtv::plugins
