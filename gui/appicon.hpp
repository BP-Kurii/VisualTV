// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <QIcon>

// Application / tray icon, painted in the current theme colours.
// `playing` adds a small "on air" dot.
QIcon makeAppIcon(bool playing = false);
