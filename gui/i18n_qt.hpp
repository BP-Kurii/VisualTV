// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Qt side of the translations (src/i18n.hpp): T("id") gives the text in the chosen language as QString.
// (Not called tr(): inside QObject classes that name would be QObject::tr.)
#include "i18n.hpp"

#include <QFile>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QString>

inline QString T(const char* id) { return QString::fromUtf8(visualtv::i18n::tr(id)); }
inline QString T(const std::string& id, const std::string& fallback) { return QString::fromStdString(visualtv::i18n::tr_or(id, fallback)); }

// Flag of a language: language/<code>.png if there is one, otherwise a drawn globe.
inline QIcon languageIcon(const QString& code) {
    for (const auto& d : visualtv::i18n::dirs()) {
        const QString f = QString::fromStdString(d) + "/" + code + ".png";
        if (QFile::exists(f)) return QIcon(f);
    }
    QPixmap pm(48, 36);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r(9, 3, 30, 30);
    p.setPen(QPen(QColor(120, 190, 255), 2.2));
    p.setBrush(QColor(30, 80, 140));
    p.drawEllipse(r);
    p.drawEllipse(QRectF(18, 3, 12, 30));                       // meridian
    p.drawLine(QPointF(24, 3), QPointF(24, 33));
    p.drawLine(QPointF(10, 18), QPointF(38, 18));                 // equator
    p.drawLine(QPointF(12.5, 10.5), QPointF(35.5, 10.5));
    p.drawLine(QPointF(12.5, 25.5), QPointF(35.5, 25.5));
    return QIcon(pm);
}
