// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// QR codes via libqrencode, loaded at run time (no build dependency; without the library: null image).
#include <QImage>
#include <QString>

// Black-on-white QR code with a quiet zone, `module` pixels per module; null image if unavailable.
QImage makeQrCode(const QString& text, int module = 6);
