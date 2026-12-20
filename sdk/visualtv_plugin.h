// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
/*
 * VisualTV plugin interface (C ABI).
 *
 * A plugin is a shared library (.so on Linux, .dll on Windows) that exports one function:
 *
 *     VISUALTV_PLUGIN_EXPORT const VtPluginInfo* visualtv_plugin_init(const VtHost* host);
 *
 * It returns a description of the plugin (name, author, … – all optional except id/name) and a list of
 * extensions: visualizations, application themes, audio/video filters, slideshow transitions, photo
 * filters, TV controls. One plugin may contain any number of extensions of any types.
 *
 * Every extension may declare settings (VtParam: sliders, switches, choices). VisualTV shows them in the
 * options window (tab "Plugins") and stores the values; settings marked VT_PARAM_MAIN_WINDOW also get a
 * control in the main window (a button that opens a small panel), e.g. an equalizer or the playback
 * speed. Filters use the values as {param_id} placeholders in their ffmpeg text; other extensions read
 * them with host->get_param().
 *
 * Plugins are looked up in
 *   - the application's plugin folder (shipped plugins): <program folder>/plugins, on Linux also
 *     <prefix>/lib/visualtv/plugins
 *   - the user's plugin folder (no admin rights needed): ~/.local/share/visualtv/plugins (Linux),
 *     %APPDATA%\visualtv\plugins (Windows)
 * A plugin in the user's folder replaces one with the same id from the application's folder.
 *
 * Compatibility: the interface only ever grows. Every struct starts with `struct_size`, new fields are
 * appended at the end, existing ones never change. A plugin built against API level N runs on every
 * VisualTV with API level >= max(N's min_api, …) as long as VisualTV still supports level N
 * (VISUALTV_PLUGIN_API_OLDEST). Plugins set `api_version` = VISUALTV_PLUGIN_API of the header they were
 * built with and `min_api` = the oldest host level they need (usually 1; raise it when you use a host
 * function that was added later – check `host->struct_size` / `host->api_version` before calling it).
 *
 * All strings and descriptor structs a plugin hands out must stay valid while it is loaded (use
 * static storage). Plugins are never unloaded while VisualTV runs. Strings are UTF-8.
 */
#ifndef VISUALTV_PLUGIN_H
#define VISUALTV_PLUGIN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VISUALTV_PLUGIN_API 1         /* API level of this header */
#define VISUALTV_PLUGIN_API_OLDEST 1  /* oldest plugin API level this VisualTV still loads */

#if defined(_WIN32)
#define VISUALTV_PLUGIN_EXPORT __declspec(dllexport)
#else
#define VISUALTV_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

/* ------------------------------------------------------------------------------------ basics --- */

typedef struct VtRgb { float r, g, b; } VtRgb;  /* 0 … 255 per channel (may exceed: saturates) */

/* A frame buffer: BGRA pixels, 0xAARRGGBB as uint32 (little endian), w*h, row after row. */
typedef struct VtCanvas {
    uint32_t* px;
    int w, h;
    void* impl;  /* host's own object – pass the canvas to the host functions, don't touch */
} VtCanvas;

/* ------------------------------------------------------------------------- music analysis --- */

#define VT_BANDS 64
#define VT_WAVE 512
#define VT_UPCOMING 16

/* What the music is doing right now (one per video frame). Mirrors VisualTV's own analysis. */
typedef struct VtAnalysis {
    uint32_t struct_size;
    float bands[VT_BANDS];   /* 0..1, log-spaced 30 Hz … 16 kHz */
    float wave_l[VT_WAVE];   /* -1..1, the most recent samples (auto-gained) */
    float wave_r[VT_WAVE];
    float bass, mid, treble, level;  /* 0..1 */
    int32_t beat;            /* 1: a beat starts in this frame */
    float beat_strength;     /* 0..1 strength of the last beat */
    float beat_env;          /* 1 at a beat, decays quickly */
    double time;             /* seconds since the stream started */
    /* beats that are coming up (look-ahead), absolute times like `time` */
    int32_t lookahead;       /* 0: no look-ahead, react to `beat` only */
    float lookahead_s;
    int32_t upcoming_n;
    double upcoming_t[VT_UPCOMING];
    float upcoming_s[VT_UPCOMING];
    /* song structure */
    float energy;            /* 0 calm … 1 full groove */
    float tension;           /* 0 … 1 build-up towards the coming drop */
    double next_drop;        /* time of the coming drop, -1 = none in sight */
    int32_t section;         /* 0 groove, 1 calm, 2 build-up, 3 break */
    int32_t accent;          /* 1: a single hit in a calm part (this frame) */
    float accent_strength;
    int32_t drop;            /* 1: a drop hits in this frame */
} VtAnalysis;

typedef struct VtPalette { VtRgb lut[256]; } VtPalette;  /* colour ramp, wraps around */

/* One eye of a stereoscopic (3D) frame; mono: eye = 0, sep = 0. */
typedef struct VtView {
    float eye;        /* -1 left, +1 right, 0 mono */
    float sep;        /* horizontal disparity in pixels for depth ±1: offset = eye * sep * 0.5 * depth */
    int32_t primary;  /* 0: second eye of the same frame – draw only, don't advance your simulation */
    float fdt;        /* real frame time (also on the second eye) */
    int32_t index;    /* 0 left/mono, 1 right – for per-eye buffers */
} VtView;

/* ---------------------------------------------------------------------------- host table --- */

/* Functions VisualTV offers to plugins. Only call a function if host->struct_size covers it. */
typedef struct VtHost {
    uint32_t struct_size;
    uint32_t api_version;     /* VISUALTV_PLUGIN_API of the running VisualTV */
    const char* app_version;  /* e.g. "1.0.0" */
    void (*log)(const char* plugin_id, const char* message);
    /* drawing on a visualization canvas (soft, anti-aliased, additive unless noted) */
    void (*clear)(VtCanvas* c, uint32_t argb);
    void (*fade)(VtCanvas* c, float fr, float fg, float fb);  /* multiply every channel (trails) */
    void (*splat)(VtCanvas* c, float x, float y, float radius, VtRgb col);
    void (*line)(VtCanvas* c, float x0, float y0, float x1, float y1, float radius, VtRgb col);
    void (*circle)(VtCanvas* c, float cx, float cy, float r, float thickness, VtRgb col);
    void (*fill_rect)(VtCanvas* c, int x0, int y0, int x1, int y1, VtRgb col, float alpha);
    /* filled polygon, xy = x0,y0,x1,y1,…; alpha-blended, or added if additive != 0 */
    void (*fill_poly)(VtCanvas* c, const float* xy, int n, VtRgb col, float alpha, int additive);
    /* Milkdrop-style feedback: new(p) = old(center + R(rot) * (p - center) * zoom) * fade */
    void (*feedback)(VtCanvas* c, float zoom, float rot, float fade, float swirl, float wobble, float t);
    uint32_t (*sample)(const VtCanvas* c, float x, float y);  /* bilinear, clamped */
    /* run fn(ctx, y0, y1) over bands of rows [0, h) on all CPU cores and wait for it */
    void (*parallel_rows)(int h, void (*fn)(void* ctx, int y0, int y1), void* ctx);
    /* current value of a setting of one of your extensions (see VtParam), the default if never changed */
    float (*get_param)(const char* plugin_id, const char* extension_id, const char* param_id);
} VtHost;

/* ------------------------------------------------------------------------------ extensions --- */

enum VtExtensionType {
    VT_EXT_VISUALIZATION = 1,     /* VtVisualization: a music visualization */
    VT_EXT_THEME = 2,             /* VtTheme: colours of the application window */
    VT_EXT_MEDIA_FILTER = 3,      /* VtMediaFilter: ffmpeg audio and/or video filter (equalizer, speed, …) */
    VT_EXT_SLIDE_TRANSITION = 4,  /* VtSlideTransition: transition between two photos */
    VT_EXT_PHOTO_FILTER = 5,      /* VtPhotoFilter: changes the photos of a slideshow */
    VT_EXT_TV_CONTROL = 6         /* VtTvControl: switch a TV off/on through its own interface */
};

/* A setting of an extension. The value is always a float: sliders min … max, switches 0/1, choices the
   index into `choices`. */
enum VtParamKind { VT_PARAM_SLIDER = 1, VT_PARAM_SWITCH = 2, VT_PARAM_CHOICE = 3 };
enum VtParamFlags {
    VT_PARAM_MAIN_WINDOW = 1,  /* also offer it in the main window (next to the player controls) */
    VT_PARAM_RESTART = 2       /* a change re-starts the running playback at its position (filters) */
};
typedef struct VtParam {
    uint32_t struct_size;
    const char* id;           /* [a-z0-9_], used as {id} in filter texts */
    const char* label;        /* shown to the user */
    const char* description;  /* optional tooltip */
    uint32_t kind;            /* VtParamKind */
    float min, max, step, def;
    const char* unit;         /* optional, e.g. "dB", "×" */
    const char* choices;      /* VT_PARAM_CHOICE: "Erste|Zweite|Dritte" */
    uint32_t flags;           /* VtParamFlags */
    int32_t decimals;         /* how a slider value is written into filter texts / shown */
} VtParam;

/* Every descriptor starts with this header. */
typedef struct VtExtHeader {
    uint32_t struct_size;
    const char* id;           /* unique inside the plugin, [a-z0-9_-] */
    const char* name;         /* shown to the user */
    const char* description;  /* optional, one line */
} VtExtHeader;

/* A music visualization. render() draws one frame into the canvas, which still holds the previous
   frame (for trails). On the second eye of a 3D frame dt is 0 and view->primary is 0: draw only. */
typedef struct VtVisualization {
    VtExtHeader h;
    void* (*create)(void);
    void (*destroy)(void* self);
    void (*resize)(void* self, int w, int h);
    void (*render)(void* self, VtCanvas* c, const VtAnalysis* a, const VtPalette* pal, double t, double dt,
                   const VtView* view);
} VtVisualization;

/* Application theme, colours as 0xAARRGGBB. */
typedef struct VtTheme {
    VtExtHeader h;
    uint32_t bg_top, bg_bottom;    /* window gradient */
    uint32_t blob_a, blob_b;       /* animated backdrop lights */
    uint32_t panel, panel_border;  /* glass panels (use alpha) */
    uint32_t accent, accent2;      /* buttons, highlights */
    uint32_t text, text_dim;
    uint32_t screen;               /* the TV screen when idle */
    int32_t dark;                  /* 1 dark theme, 0 light */
} VtTheme;

/* ffmpeg filter chains (the text after -af / -vf), e.g. audio "equalizer=f=60:t=q:w=1:g={bass}".
   {param_id} is replaced by the setting's current value. An enabled filter makes VisualTV re-encode what it
   applies to. `speed` > 0 names the setting that changes the playback speed (e.g. "speed" for
   setpts=PTS/{speed} + atempo={speed}) so VisualTV can map times (position, seeking) – else NULL. */
enum VtFilterApplies { VT_FILTER_MUSIC = 1, VT_FILTER_VIDEO = 2 };
typedef struct VtMediaFilter {
    VtExtHeader h;
    const char* audio;    /* -af chain or NULL */
    const char* video;    /* -vf chain or NULL (videos only) */
    uint32_t applies;     /* VtFilterApplies: music files, videos (or both) */
    const char* speed;    /* id of the speed setting, or NULL */
} VtMediaFilter;

/* Transition between two photos: for row y of a w×h picture at progress p (0 … 1) write how much of
   the new photo shows at each pixel (0 old … 1 new) into out[0 … w-1]. Called in parallel for rows. */
typedef struct VtSlideTransition {
    VtExtHeader h;
    float duration;  /* seconds, e.g. 1.2 */
    void (*mask_row)(int y, int w, int h, float p, float* out);
} VtSlideTransition;

/* Changes a decoded photo in place (BGRA 0xAARRGGBB, w*h), once per photo, e.g. black & white. */
typedef struct VtPhotoFilter {
    VtExtHeader h;
    void (*apply)(uint32_t* px, int w, int h);
} VtPhotoFilter;

/* The TV a control is asked about. Any field may be an empty string. */
typedef struct VtDeviceInfo {
    uint32_t struct_size;
    const char* ip;
    const char* name;          /* friendly name */
    const char* manufacturer;
    const char* model;
    const char* mac;           /* "aa:bb:cc:dd:ee:ff" if known */
} VtDeviceInfo;

/* Switches a TV through its own interface (HDMI-CEC, a vendor API, …). Functions return 1 if done. */
typedef struct VtTvControl {
    VtExtHeader h;
    int (*matches)(const VtDeviceInfo* dev);   /* 1: this control can handle that TV */
    int (*power_off)(const VtDeviceInfo* dev);
    int (*power_on)(const VtDeviceInfo* dev);  /* may be NULL */
} VtTvControl;

typedef struct VtExtension {
    uint32_t type;             /* VtExtensionType */
    uint32_t default_enabled;  /* 1: on unless the user switches it off; 0: off until switched on */
    const void* desc;          /* the descriptor for `type`, starting with VtExtHeader */
    uint32_t n_params;         /* settings of this extension (may be 0) */
    const VtParam* params;
} VtExtension;

/* ------------------------------------------------------------------------------ the plugin --- */

typedef struct VtPluginInfo {
    uint32_t struct_size;
    uint32_t api_version;   /* VISUALTV_PLUGIN_API this plugin was built with */
    uint32_t min_api;       /* oldest host API level it needs (usually 1) */
    const char* id;         /* unique, e.g. "de.example.myplugin" */
    const char* name;
    /* optional (NULL or ""): */
    const char* version;
    const char* author;
    const char* email;
    const char* website;
    const char* release_date;  /* e.g. "2026-11-07" */
    const char* description;
    const char* license;
    uint32_t n_extensions;
    const VtExtension* extensions;
} VtPluginInfo;

typedef const VtPluginInfo* (*VtPluginInitFn)(const VtHost* host);
#define VISUALTV_PLUGIN_ENTRY "visualtv_plugin_init"

#ifdef __cplusplus
}
#endif
#endif /* VISUALTV_PLUGIN_H */
