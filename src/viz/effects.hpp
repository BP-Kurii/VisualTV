// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include "viz/analyzer.hpp"
#include "viz/canvas.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace visualtv::viz {

// One eye of a stereoscopic frame (mono rendering: eye = 0, sep = 0).
struct View {
    float eye = 0;         // -1 left eye, +1 right eye, 0 mono
    float sep = 0;         // horizontal disparity in pixels for a depth of ±1
    bool primary = true;   // false: second eye of the same frame – draw only, don't advance the simulation
    float fdt = 0;         // real frame time, e.g. for fading trails on the second eye's own canvas
    int index = 0;         // 0 left/mono, 1 right – for effects that keep per-eye buffers
    // horizontal pixel offset for something at relative depth d (-1 in front of the screen, 0 on it, +1 behind)
    float shift(float d) const { return eye * sep * 0.5f * d; }
};

class Effect {
public:
    virtual ~Effect() = default;
    virtual void resize(int w, int h) = 0;
    // Draw the next frame into `c` (which keeps the previous frame for trails/feedback).
    // `dt` is 0 on the second eye (v.primary == false): state must only advance on the first.
    virtual void render(Canvas& c, const Analysis& a, const Palette& pal, double t, double dt, const View& v) = 0;
};

struct EffectInfo {
    std::string id;
    std::string name;         // German display name
    std::string description;  // German one-liner
    std::function<std::unique_ptr<Effect>()> create;
};

// built-in effects followed by the enabled plugin visualizations
const std::vector<EffectInfo>& effects();
// rebuild the list after plugins were switched on/off (earlier lists stay valid: running engines keep working)
void reload_effects();
const EffectInfo* find_effect(const std::string& id);

}  // namespace visualtv::viz
