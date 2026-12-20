// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include "viz/effects.hpp"

#include <vector>

namespace visualtv::viz {

// Fill the drawing functions of the plugin host table (idempotent).
void install_viz_host();
// Enabled plugin visualizations whose ids don't clash with `builtin`.
std::vector<EffectInfo> plugin_effects(const std::vector<EffectInfo>& builtin);

}  // namespace visualtv::viz
