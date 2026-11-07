// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "appicon.hpp"
#include "theme.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

static QPixmap paintIcon(int s, bool playing) {
    QPixmap pm(s, s);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme& t = theme();
    qreal u = s / 64.0;
    // antennas
    p.setPen(QPen(t.accent2, 3.5 * u, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(32 * u, 18 * u), QPointF(20 * u, 5 * u));
    p.drawLine(QPointF(32 * u, 18 * u), QPointF(44 * u, 6 * u));
    // body
    QRectF body(4 * u, 16 * u, 56 * u, 42 * u);
    QLinearGradient g(body.topLeft(), body.bottomRight());
    g.setColorAt(0, t.accent);
    g.setColorAt(1, t.accent2);
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawRoundedRect(body, 12 * u, 12 * u);
    QRectF screen = body.adjusted(6 * u, 6 * u, -6 * u, -6 * u);
    p.setBrush(QColor(10, 8, 20));
    p.drawRoundedRect(screen, 7 * u, 7 * u);
    // play triangle
    QPainterPath tri;
    QPointF c = screen.center();
    tri.moveTo(c + QPointF(-6 * u, -9 * u));
    tri.lineTo(c + QPointF(-6 * u, 9 * u));
    tri.lineTo(c + QPointF(10 * u, 0));
    tri.closeSubpath();
    p.setBrush(Qt::white);
    p.drawPath(tri);
    if (playing) {
        p.setBrush(QColor("#3dff8b"));
        p.setPen(QPen(QColor(10, 8, 20), 2 * u));
        p.drawEllipse(QPointF(52 * u, 50 * u), 8 * u, 8 * u);
    }
    return pm;
}

QIcon makeAppIcon(bool playing) {
    QIcon icon;
    for (int s : {16, 22, 24, 32, 48, 64, 128, 256}) icon.addPixmap(paintIcon(s, playing));
    return icon;
}
