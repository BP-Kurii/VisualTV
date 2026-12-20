// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Name, version, author and web address of the application in one place (About tab, window titles …).
// Change the name here (and in CMakeLists.txt / win/visualtv.rc).
#include <QString>

#ifndef VISUALTV_VERSION
#define VISUALTV_VERSION "1.0.0"
#endif
#ifndef VISUALTV_WEBSITE
#define VISUALTV_WEBSITE ""
#endif

namespace appinfo {
inline QString name() { return QStringLiteral("VisualTV"); }
inline QString version() { return QStringLiteral(VISUALTV_VERSION); }
inline QString author() { return QStringLiteral("Patrick Baumgartner"); }
inline QString website() { return QStringLiteral(VISUALTV_WEBSITE); }  // empty until the repository is public
inline QString license() { return QStringLiteral("Apache 2.0"); }
}  // namespace appinfo
