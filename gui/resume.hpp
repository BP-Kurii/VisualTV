// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// "Weiterschauen": last position per video, stored in the app settings (thread-safe via QSettings).
#include <QCryptographicHash>
#include <QSettings>
#include <QString>
#include <utility>

namespace resume {

inline QString key(const QString& path) {
    return QStringLiteral("resume/") + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Md5).toHex());
}
// {position, duration} in seconds; position < 0 if nothing is stored
inline std::pair<double, double> get(const QString& path) {
    const QStringList v = QSettings().value(key(path)).toString().split('|');
    if (v.size() < 2) return {-1, -1};
    return {v[0].toDouble(), v[1].toDouble()};
}
inline void set(const QString& path, double pos, double dur) {
    QSettings().setValue(key(path), QStringLiteral("%1|%2").arg(pos, 0, 'f', 1).arg(dur, 0, 'f', 1));
}
inline void clear(const QString& path) { QSettings().remove(key(path)); }

// worth remembering: after the first minute and not in the last minutes (credits)
inline bool worth(double pos, double dur) { return dur > 300 && pos > 60 && pos < dur - std::max(180.0, dur * 0.05); }

}  // namespace resume
