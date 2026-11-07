// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Name, version, author and web address of the application in one place (About tab, window titles …).
// The project is going to be renamed before it goes public – change it here (and in CMakeLists.txt / win/lgcast.rc).
#include <QString>

#ifndef LGCAST_VERSION
#define LGCAST_VERSION "1.0.0"
#endif
#ifndef LGCAST_WEBSITE
#define LGCAST_WEBSITE ""
#endif

namespace appinfo {
inline QString name() { return QStringLiteral("LG Cast"); }
inline QString version() { return QStringLiteral(LGCAST_VERSION); }
inline QString author() { return QStringLiteral("Patrick Baumgartner"); }
inline QString website() { return QStringLiteral(LGCAST_WEBSITE); }  // empty until the repository is public
inline QString license() { return QStringLiteral("Apache 2.0"); }
}  // namespace appinfo
