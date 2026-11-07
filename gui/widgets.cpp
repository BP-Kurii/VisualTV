// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "widgets.hpp"
#include "theme.hpp"

#include <QDateTime>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QtMath>

namespace {

QString fmtTime(double s) {
    if (s < 0) return QStringLiteral("-:--");
    int t = int(s);
    return t >= 3600 ? QStringLiteral("%1:%2:%3").arg(t / 3600).arg((t / 60) % 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'))
                     : QStringLiteral("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QChar('0'));
}

QColor withAlpha(QColor c, int a) {
    c.setAlpha(a);
    return c;
}

QLinearGradient accentGradient(const QRectF& r) {
    QLinearGradient g(r.topLeft(), r.topRight());
    g.setColorAt(0, theme().accent);
    g.setColorAt(1, theme().accent2);
    return g;
}

// Soft glow: concentric translucent shapes.
void glowEllipse(QPainter& p, const QPointF& c, qreal radius, const QColor& col, int layers = 6) {
    p.save();
    p.setPen(Qt::NoPen);
    for (int i = layers; i > 0; --i) {
        p.setBrush(withAlpha(col, 14));
        qreal r = radius + i * 2.2;
        p.drawEllipse(c, r, r);
    }
    p.restore();
}

void drawCover(QPainter& p, const QImage& img, const QRectF& target) {
    if (img.isNull()) return;
    QSizeF s = img.size();
    qreal scale = qMax(target.width() / s.width(), target.height() / s.height());
    QSizeF scaled = s * scale;
    QRectF src((scaled.width() - target.width()) / 2 / scale, (scaled.height() - target.height()) / 2 / scale,
               target.width() / scale, target.height() / scale);
    p.drawImage(target, img, src);
}

}  // namespace

// ---------------------------------------------------------------- glyphs ---

void drawGlyph(QPainter& p, Glyph g, const QRectF& rr, const QColor& color) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    qreal s = qMin(rr.width(), rr.height());
    QRectF r(rr.center().x() - s / 2, rr.center().y() - s / 2, s, s);
    QPen pen(color, qMax(1.5, s * 0.11), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    auto P = [&](qreal x, qreal y) { return QPointF(r.left() + x * s, r.top() + y * s); };
    auto tri = [&](QPointF a, QPointF b, QPointF c) {
        QPainterPath path;
        path.moveTo(a); path.lineTo(b); path.lineTo(c); path.closeSubpath();
        p.save();
        p.setPen(QPen(color, s * 0.06, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(color);
        p.drawPath(path);
        p.restore();
    };
    switch (g) {
        case Glyph::Play: tri(P(0.30, 0.18), P(0.30, 0.82), P(0.84, 0.50)); break;
        case Glyph::Pause:
            p.setPen(Qt::NoPen); p.setBrush(color);
            p.drawRoundedRect(QRectF(P(0.24, 0.18), P(0.42, 0.82)), s * 0.05, s * 0.05);
            p.drawRoundedRect(QRectF(P(0.58, 0.18), P(0.76, 0.82)), s * 0.05, s * 0.05);
            break;
        case Glyph::Stop:
            p.setPen(Qt::NoPen); p.setBrush(color);
            p.drawRoundedRect(QRectF(P(0.24, 0.24), P(0.76, 0.76)), s * 0.08, s * 0.08);
            break;
        case Glyph::Next:
            tri(P(0.20, 0.22), P(0.20, 0.78), P(0.62, 0.50));
            p.drawLine(P(0.76, 0.24), P(0.76, 0.76));
            break;
        case Glyph::Prev:
            tri(P(0.80, 0.22), P(0.80, 0.78), P(0.38, 0.50));
            p.drawLine(P(0.24, 0.24), P(0.24, 0.76));
            break;
        case Glyph::Add:
            p.drawLine(P(0.5, 0.2), P(0.5, 0.8));
            p.drawLine(P(0.2, 0.5), P(0.8, 0.5));
            break;
        case Glyph::Remove: p.drawLine(P(0.22, 0.5), P(0.78, 0.5)); break;
        case Glyph::Clear:
            p.drawLine(P(0.26, 0.26), P(0.74, 0.74));
            p.drawLine(P(0.74, 0.26), P(0.26, 0.74));
            break;
        case Glyph::Folder: {
            QPainterPath path;
            path.moveTo(P(0.14, 0.28)); path.lineTo(P(0.40, 0.28)); path.lineTo(P(0.48, 0.36));
            path.lineTo(P(0.86, 0.36)); path.lineTo(P(0.86, 0.76)); path.lineTo(P(0.14, 0.76)); path.closeSubpath();
            p.drawPath(path);
            break;
        }
        case Glyph::Radar:
            p.setBrush(color);
            p.drawEllipse(P(0.30, 0.70), s * 0.06, s * 0.06);
            p.setBrush(Qt::NoBrush);
            p.drawArc(QRectF(P(0.02, 0.42), QSizeF(s * 0.56, s * 0.56)), 0 * 16, 90 * 16);
            p.drawArc(QRectF(P(-0.14, 0.26), QSizeF(s * 0.88, s * 0.88)), 0 * 16, 90 * 16);
            break;
        case Glyph::Repeat: {
            QRectF a(P(0.2, 0.26), QSizeF(s * 0.6, s * 0.48));
            p.drawArc(a, 30 * 16, 300 * 16);
            QPointF tip(a.center().x() + a.width() / 2 * qCos(qDegreesToRadians(30.0)),
                        a.center().y() - a.height() / 2 * qSin(qDegreesToRadians(30.0)));
            tri(tip + QPointF(-s * 0.12, -s * 0.02), tip + QPointF(s * 0.10, -s * 0.06), tip + QPointF(s * 0.02, s * 0.12));
            break;
        }
        case Glyph::Volume:
        case Glyph::Mute: {
            QPainterPath sp;
            sp.moveTo(P(0.14, 0.40)); sp.lineTo(P(0.30, 0.40)); sp.lineTo(P(0.50, 0.22));
            sp.lineTo(P(0.50, 0.78)); sp.lineTo(P(0.30, 0.60)); sp.lineTo(P(0.14, 0.60)); sp.closeSubpath();
            p.save(); p.setBrush(color); p.setPen(QPen(color, s * 0.05)); p.drawPath(sp); p.restore();
            if (g == Glyph::Volume) {
                p.drawArc(QRectF(P(0.42, 0.32), QSizeF(s * 0.24, s * 0.36)), -50 * 16, 100 * 16);
                p.drawArc(QRectF(P(0.42, 0.20), QSizeF(s * 0.42, s * 0.60)), -50 * 16, 100 * 16);
            } else {
                p.drawLine(P(0.62, 0.38), P(0.84, 0.62));
                p.drawLine(P(0.84, 0.38), P(0.62, 0.62));
            }
            break;
        }
        case Glyph::Film:
            p.drawRoundedRect(QRectF(P(0.16, 0.22), P(0.84, 0.78)), s * 0.06, s * 0.06);
            p.save(); p.setPen(Qt::NoPen); p.setBrush(color);
            for (int i = 0; i < 4; ++i) {
                p.drawRect(QRectF(P(0.24 + i * 0.15, 0.27), QSizeF(s * 0.07, s * 0.06)));
                p.drawRect(QRectF(P(0.24 + i * 0.15, 0.67), QSizeF(s * 0.07, s * 0.06)));
            }
            p.restore();
            break;
        case Glyph::Photo: {
            p.drawRoundedRect(QRectF(P(0.14, 0.22), P(0.86, 0.78)), s * 0.06, s * 0.06);
            QPainterPath m;
            m.moveTo(P(0.20, 0.72)); m.lineTo(P(0.42, 0.46)); m.lineTo(P(0.56, 0.60)); m.lineTo(P(0.66, 0.50)); m.lineTo(P(0.80, 0.72));
            p.drawPath(m);
            p.save(); p.setBrush(color); p.setPen(Qt::NoPen); p.drawEllipse(P(0.68, 0.34), s * 0.06, s * 0.06); p.restore();
            break;
        }
        case Glyph::Music:
            p.save(); p.setBrush(color); p.setPen(Qt::NoPen);
            p.drawEllipse(P(0.32, 0.72), s * 0.11, s * 0.08);
            p.drawEllipse(P(0.70, 0.64), s * 0.11, s * 0.08);
            p.restore();
            p.drawLine(P(0.42, 0.72), P(0.42, 0.24));
            p.drawLine(P(0.80, 0.64), P(0.80, 0.16));
            p.drawLine(P(0.42, 0.24), P(0.80, 0.16));
            break;
        case Glyph::Save:
            p.drawRoundedRect(QRectF(P(0.18, 0.18), P(0.82, 0.82)), s * 0.07, s * 0.07);
            p.drawRect(QRectF(P(0.32, 0.18), P(0.68, 0.40)));
            p.drawRect(QRectF(P(0.30, 0.56), P(0.70, 0.82)));
            break;
        case Glyph::Playlist:
            p.drawLine(P(0.14, 0.26), P(0.62, 0.26));
            p.drawLine(P(0.14, 0.46), P(0.62, 0.46));
            p.drawLine(P(0.14, 0.66), P(0.44, 0.66));
            tri(P(0.58, 0.56), P(0.58, 0.86), P(0.86, 0.71));
            break;
        case Glyph::Radio:  // radio with antenna and speaker
            p.drawRoundedRect(QRectF(P(0.12, 0.38), P(0.88, 0.84)), s * 0.07, s * 0.07);
            p.drawLine(P(0.24, 0.38), P(0.72, 0.14));
            p.drawEllipse(P(0.36, 0.61), s * 0.11, s * 0.11);
            p.drawLine(P(0.60, 0.53), P(0.76, 0.53));
            p.drawLine(P(0.60, 0.69), P(0.76, 0.69));
            break;
        case Glyph::Pc:  // monitor with sound waves
            p.drawRoundedRect(QRectF(P(0.08, 0.20), P(0.62, 0.62)), s * 0.05, s * 0.05);
            p.drawLine(P(0.35, 0.62), P(0.35, 0.76));
            p.drawLine(P(0.22, 0.78), P(0.48, 0.78));
            p.drawArc(QRectF(P(0.58, 0.30), P(0.80, 0.52)), -60 * 16, 120 * 16);
            p.drawArc(QRectF(P(0.56, 0.20), P(0.92, 0.62)), -60 * 16, 120 * 16);
            break;
        case Glyph::Screen:  // monitor with "cast" waves in the corner
            p.drawRoundedRect(QRectF(P(0.10, 0.18), P(0.90, 0.70)), s * 0.05, s * 0.05);
            p.drawLine(P(0.38, 0.84), P(0.62, 0.84));
            p.drawArc(QRectF(P(0.10, 0.52), P(0.34, 0.76)).translated(-s * 0.12, s * 0.12), 0, 90 * 16);
            p.drawArc(QRectF(P(0.06, 0.40), P(0.46, 0.80)).translated(-s * 0.12, s * 0.12), 0, 90 * 16);
            break;
        case Glyph::Power:  // ring with a gap at the top + stroke
            p.drawArc(QRectF(P(0.20, 0.22), P(0.80, 0.82)), 62 * 16, -304 * 16);  // gap at the top
            p.drawLine(P(0.50, 0.12), P(0.50, 0.50));
            break;
        case Glyph::Tv:
            p.drawRoundedRect(QRectF(P(0.12, 0.30), P(0.88, 0.80)), s * 0.08, s * 0.08);
            p.drawLine(P(0.36, 0.12), P(0.50, 0.30));
            p.drawLine(P(0.64, 0.12), P(0.50, 0.30));
            break;
    }
    p.restore();
}

// ------------------------------------------------------------ GlowButton ---

GlowButton::GlowButton(Glyph glyph, int diameter, bool primary, QWidget* parent)
    : QAbstractButton(parent), glyph_(glyph), diameter_(diameter), primary_(primary) {
    setCursor(Qt::PointingHandCursor);
    setFixedSize(sizeHint());
    anim_.setDuration(160);
    connect(&anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        hover_ = v.toReal();
        update();
    });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void GlowButton::enterEvent(QEnterEvent*) {
    anim_.stop(); anim_.setStartValue(hover_); anim_.setEndValue(1.0); anim_.start();
}

void GlowButton::leaveEvent(QEvent*) {
    anim_.stop(); anim_.setStartValue(hover_); anim_.setEndValue(0.0); anim_.start();
}

void GlowButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme& t = theme();
    QPointF c = rect().center() + QPointF(0.5, 0.5);
    qreal scale = isDown() ? 0.92 : 1.0 + 0.05 * hover_;
    qreal r = diameter_ / 2.0 * scale;
    bool on = isCheckable() && isChecked();
    qreal op = isEnabled() ? 1.0 : 0.35;
    p.setOpacity(op);

    if (primary_ || on) {
        if (isEnabled()) glowEllipse(p, c, r, t.accent, 4 + int(3 * hover_));
        QRectF box(c.x() - r, c.y() - r, 2 * r, 2 * r);
        QLinearGradient g(box.topLeft(), box.bottomRight());
        g.setColorAt(0, t.accent);
        g.setColorAt(1, t.accent2);
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(box);
        // glossy highlight
        QRadialGradient gloss(c - QPointF(r * 0.35, r * 0.45), r);
        gloss.setColorAt(0, QColor(255, 255, 255, 90));
        gloss.setColorAt(1, QColor(255, 255, 255, 0));
        p.setBrush(gloss);
        p.drawEllipse(box);
        QColor ink = t.dark ? QColor("#ffffff") : QColor("#ffffff");
        drawGlyph(p, glyph_, QRectF(c.x() - r * 0.55, c.y() - r * 0.55, r * 1.1, r * 1.1), ink);
    } else {
        if (hover_ > 0.01) glowEllipse(p, c, r, withAlpha(t.accent, int(255 * hover_)), 3);
        p.setPen(QPen(hover_ > 0.5 ? t.accent : t.panelBorder, 1.2));
        p.setBrush(t.panel);
        p.drawEllipse(c, r, r);
        QColor ink = t.text;
        if (hover_ > 0) {
            ink = QColor::fromRgbF(t.text.redF() + (t.accent.redF() - t.text.redF()) * hover_,
                                   t.text.greenF() + (t.accent.greenF() - t.text.greenF()) * hover_,
                                   t.text.blueF() + (t.accent.blueF() - t.text.blueF()) * hover_);
        }
        drawGlyph(p, glyph_, QRectF(c.x() - r * 0.55, c.y() - r * 0.55, r * 1.1, r * 1.1), ink);
    }
}

// ---------------------------------------------------------- FilmTimeline ---

FilmTimeline::FilmTimeline(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(sizeHint().height());
    pulse_.setInterval(60);
    connect(&pulse_, &QTimer::timeout, this, [this] { ++tick_; update(); });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void FilmTimeline::showEvent(QShowEvent*) { pulse_.start(); }
void FilmTimeline::hideEvent(QHideEvent*) { pulse_.stop(); }

void FilmTimeline::setTimes(double pos, double dur) {
    pos_ = pos;
    dur_ = dur;
    update();
}

void FilmTimeline::clearFrames() {
    for (auto& f : frames_) f = QImage();
    update();
}

void FilmTimeline::setFrame(int index, const QImage& img) {
    if (index >= 0 && index < kFrames) frames_[index] = img;
    update();
}

void FilmTimeline::setChapters(const QList<double>& starts, const QStringList& titles) {
    chapStarts_ = starts;
    chapTitles_ = titles;
    update();
}

int FilmTimeline::chapterAt(double seconds) const {
    int k = -1;
    for (int i = 0; i < chapStarts_.size(); ++i)
        if (chapStarts_[i] <= seconds + 0.01) k = i;
    return k;
}

double FilmTimeline::snapped(double x) const {
    double v = valueAt(x);
    if (dur_ <= 0) return v;
    const QRectF s = strip();
    for (double c : chapStarts_)  // within 7 px of a chapter mark: jump exactly to the chapter
        if (c > 0 && std::abs(s.left() + s.width() * c / dur_ - x) <= 7) return c;
    return v;
}

QRectF FilmTimeline::strip() const { return QRectF(8, height() - 70, width() - 16, 62); }

double FilmTimeline::valueAt(double x) const {
    QRectF s = strip();
    double f = qBound(0.0, (x - s.left()) / s.width(), 1.0);
    return dur_ > 0 ? f * dur_ : 0;
}

const QImage* FilmTimeline::frameAt(double seconds) const {
    if (dur_ <= 0) return nullptr;
    int i = qBound(0, int(seconds / dur_ * kFrames), kFrames - 1);
    // fall back to the nearest frame that is already available
    for (int d = 0; d < kFrames; ++d) {
        if (i - d >= 0 && !frames_[i - d].isNull()) return &frames_[i - d];
        if (i + d < kFrames && !frames_[i + d].isNull()) return &frames_[i + d];
    }
    return nullptr;
}

void FilmTimeline::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const Theme& t = theme();
    QRectF s = strip();
    double shown = dragging_ ? dragValue_ : pos_;
    double frac = (dur_ > 0 && shown >= 0) ? qBound(0.0, shown / dur_, 1.0) : 0.0;
    qreal headX = s.left() + s.width() * frac;

    // --- header line: elapsed / remaining ---------------------------------
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 1.35);
    f.setBold(true);
    p.setFont(f);
    p.setPen(t.accent);
    bool idle = dur_ <= 0 && shown < 0;
    if (!idle) p.drawText(QRectF(s.left() + 2, 0, 200, s.top() - 6), Qt::AlignLeft | Qt::AlignBottom, fmtTime(shown));
    if (!idle && !chapStarts_.isEmpty()) {  // current chapter next to the time
        int k = chapterAt(qMax(0.0, shown));
        if (k >= 0) {
            qreal tw = QFontMetricsF(f).horizontalAdvance(fmtTime(shown)) + 12;
            QFont fc = font();
            p.setFont(fc);
            p.setPen(t.textDim);
            QRectF box(s.left() + 2 + tw, 0, s.width() * 0.55 - tw, s.top() - 9);
            p.drawText(box, Qt::AlignLeft | Qt::AlignBottom,
                       QFontMetricsF(fc).elidedText(QStringLiteral("◆ %1/%2 · %3").arg(k + 1).arg(chapStarts_.size()).arg(chapTitles_.value(k)),
                                                    Qt::ElideRight, box.width()));
            p.setFont(f);
        }
    }
    QFont fs = font();
    p.setFont(fs);
    p.setPen(t.textDim);
    QString right = dur_ > 0 ? QStringLiteral("−%1  /  %2").arg(fmtTime(qMax(0.0, dur_ - qMax(0.0, shown))), fmtTime(dur_))
                             : idle ? QString() : QStringLiteral("Dauer unbekannt");
    QRectF rightBox(s.right() - 260, 0, 258, s.top() - 8);
    p.drawText(rightBox, Qt::AlignRight | Qt::AlignBottom, right);

    if (live_) {  // pulsing LIVE badge
        qreal a = 0.55 + 0.45 * qSin(tick_ * 0.18);
        QString txt = QStringLiteral("● LIVE-ENCODING");
        QFont fb = font(); fb.setBold(true); fb.setPointSizeF(fb.pointSizeF() * 0.8);
        p.setFont(fb);
        QFontMetricsF fm(fb);
        QRectF pill(0, 0, fm.horizontalAdvance(txt) + 18, fm.height() + 6);
        pill.moveCenter(QPointF(width() / 2.0, (s.top() - 8) - pill.height() / 2 - 2));
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(QColor("#ff3355"), int(60 + 80 * a)));
        p.drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
        p.setPen(QColor(255, 255, 255, int(150 + 105 * a)));
        p.drawText(pill, Qt::AlignCenter, txt);
        p.setFont(fs);
    }

    // --- film base ----------------------------------------------------------
    QPainterPath clip;
    clip.addRoundedRect(s, 10, 10);
    QColor base = t.dark ? QColor(8, 8, 12) : QColor(40, 28, 20);
    p.fillPath(clip, base);
    p.save();
    p.setClipPath(clip);
    const qreal band = 10;
    QRectF frameArea(s.left(), s.top() + band, s.width(), s.height() - 2 * band);
    qreal cellW = frameArea.width() / kFrames;
    for (int i = 0; i < kFrames; ++i) {
        QRectF cell(frameArea.left() + i * cellW + 1, frameArea.top(), cellW - 2, frameArea.height());
        if (!frames_[i].isNull()) {
            drawCover(p, frames_[i], cell);
        } else {
            QLinearGradient g(cell.topLeft(), cell.bottomRight());
            g.setColorAt(0, withAlpha(t.accent, 26));
            g.setColorAt(1, withAlpha(t.accent2, 14));
            p.fillRect(cell, g);
        }
    }
    // dim the unplayed part, tint the played part
    QRectF played(s.left(), s.top(), headX - s.left(), s.height());
    QRectF rest(headX, s.top(), s.right() - headX, s.height());
    p.fillRect(rest, QColor(0, 0, 0, 120));
    QLinearGradient tint(played.topLeft(), played.topRight());
    tint.setColorAt(0, withAlpha(t.accent, 70));
    tint.setColorAt(1, withAlpha(t.accent2, 70));
    p.fillRect(played, tint);
    // sprocket holes
    p.setPen(Qt::NoPen);
    p.setBrush(t.dark ? QColor(255, 255, 255, 150) : QColor(255, 248, 231, 220));
    for (qreal x = s.left() + 6; x < s.right() - 6; x += 14) {
        p.drawRoundedRect(QRectF(x, s.top() + 3, 7, 4.5), 1.5, 1.5);
        p.drawRoundedRect(QRectF(x, s.bottom() - 7.5, 7, 4.5), 1.5, 1.5);
    }
    // progress glow line along the bottom band
    p.fillRect(QRectF(s.left(), s.bottom() - 2, headX - s.left(), 2), accentGradient(s));
    p.restore();
    p.setPen(QPen(t.panelBorder, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(s, 10, 10);

    // --- chapter marks: glowing cut through the film + diamond above it ------
    if (dur_ > 0) {
        const double hoverV = hoverX_ >= 0 ? snapped(hoverX_) : -1;
        for (int i = 0; i < chapStarts_.size(); ++i) {
            double c = chapStarts_[i];
            if (c <= 0.5 || c >= dur_) continue;
            qreal x = s.left() + s.width() * c / dur_;
            bool hot = std::abs(hoverV - c) < 0.01;
            p.fillRect(QRectF(x - 1, s.top() + 8, 2, s.height() - 16), withAlpha(hot ? QColor(Qt::white) : t.accent2, hot ? 230 : 170));
            QPolygonF dia({QPointF(x, s.top() - 9), QPointF(x + 5, s.top() - 4), QPointF(x, s.top() + 1), QPointF(x - 5, s.top() - 4)});
            if (hot) glowEllipse(p, QPointF(x, s.top() - 4), 6, t.accent2, 4);
            p.setPen(QPen(QColor(0, 0, 0, 120), 1));
            p.setBrush(hot ? QColor(Qt::white) : t.accent2);
            p.drawPolygon(dia);
        }
    }

    // --- playhead ---------------------------------------------------------
    if (dur_ > 0 && shown >= 0) {
        for (int i = 4; i > 0; --i) p.fillRect(QRectF(headX - i * 1.5, s.top() - 2, i * 3, s.height() + 4), withAlpha(t.accent, 18));
        p.fillRect(QRectF(headX - 1.5, s.top() - 4, 3, s.height() + 8), Qt::white);
        glowEllipse(p, QPointF(headX, s.top() - 4), 6, t.accent, 4);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(headX, s.top() - 4), 6, 6);
        p.setBrush(t.accent);
        p.drawEllipse(QPointF(headX, s.top() - 4), 3, 3);
    }

    // --- hover bubble with preview ------------------------------------------
    if (hoverX_ >= 0 && dur_ > 0) {
        double hv = dragging_ ? dragValue_ : snapped(hoverX_);
        qreal hx = dragging_ ? headX : qBound(s.left(), qreal(hoverX_), s.right());
        p.fillRect(QRectF(hx - 0.5, s.top(), 1, s.height()), withAlpha(t.text, 160));
        const QImage* img = frameAt(hv);
        const int chap = chapterAt(hv);
        const QString chapName = chap >= 0 ? chapTitles_.value(chap) : QString();
        QSizeF bs = img ? QSizeF(chapName.isEmpty() ? 112 : 150, chapName.isEmpty() ? 63 : 84) : QSizeF(chapName.isEmpty() ? 70 : 210, 26);
        QRectF bubble(0, 0, bs.width() + 8, bs.height() + 8);
        qreal by = s.top() - bubble.height() - 10;
        bubble.moveTo(qBound(2.0, hx - bubble.width() / 2, width() - bubble.width() - 2), qMax(0.0, by));
        p.setPen(QPen(t.accent, 1.5));
        p.setBrush(t.dark ? QColor(10, 10, 16, 235) : QColor(255, 255, 255, 240));
        p.drawRoundedRect(bubble, 8, 8);
        QRectF inner = bubble.adjusted(4, 4, -4, -4);
        if (img) {
            QPainterPath ip;
            ip.addRoundedRect(inner, 5, 5);
            p.save();
            p.setClipPath(ip);
            drawCover(p, *img, inner);
            p.restore();
            QRectF lbl(inner.left(), inner.bottom() - 18, inner.width(), 18);
            p.fillRect(lbl, QColor(0, 0, 0, 150));
            p.setPen(Qt::white);
        } else {
            p.setPen(t.text);
        }
        QFont fb = font(); fb.setBold(true);
        p.setFont(fb);
        QString label = fmtTime(hv);
        if (!chapName.isEmpty()) label += QStringLiteral(" · ") + chapName;
        label = QFontMetricsF(fb).elidedText(label, Qt::ElideRight, inner.width() - 6);
        p.drawText(img ? QRectF(inner.left(), inner.bottom() - 18, inner.width(), 18) : inner, Qt::AlignCenter, label);
    }
}

void FilmTimeline::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || dur_ <= 0) return;
    dragging_ = true;
    dragValue_ = snapped(e->position().x());
    hoverX_ = int(e->position().x());
    update();
}

void FilmTimeline::mouseMoveEvent(QMouseEvent* e) {
    hoverX_ = int(e->position().x());
    if (dragging_) dragValue_ = snapped(e->position().x());
    update();
}

void FilmTimeline::mouseReleaseEvent(QMouseEvent* e) {
    if (!dragging_) return;
    dragging_ = false;
    dragValue_ = snapped(e->position().x());
    pos_ = dragValue_;
    emit seekRequested(dragValue_);
    update();
}

void FilmTimeline::leaveEvent(QEvent*) {
    hoverX_ = -1;
    update();
}

// ------------------------------------------------------------ VolumeDial ---

VolumeDial::VolumeDial(QWidget* parent) : QWidget(parent) {
    setFixedSize(sizeHint());
    setCursor(Qt::SizeVerCursor);
    setToolTip(QStringLiteral("Lautstärke – ziehen oder scrollen, Doppelklick = stumm"));
    commit_.setSingleShot(true);
    commit_.setInterval(220);
    connect(&commit_, &QTimer::timeout, this, [this] { emit volumeRequested(volume_); });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

bool VolumeDial::busy() const {
    return dragging_ || commit_.isActive() || QDateTime::currentMSecsSinceEpoch() - lastUserChange_ < 2500;
}

void VolumeDial::setVolume(int v) {
    if (busy() || v == volume_) return;
    volume_ = v;
    update();
}

void VolumeDial::change(int v) {
    v = qBound(0, v, 100);
    lastUserChange_ = QDateTime::currentMSecsSinceEpoch();
    if (v == volume_) return;
    volume_ = v;
    commit_.start();
    update();
}

void VolumeDial::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme& t = theme();
    QRectF r = QRectF(rect()).adjusted(7, 7, -7, -7);
    qreal frac = volume_ < 0 ? 0 : volume_ / 100.0;
    const int start = 225 * 16, span = -270 * 16;

    p.setPen(QPen(t.panelBorder, 6, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(r, start, span);
    if (!muted_ && volume_ > 0) {
        QConicalGradient g(r.center(), 225);
        g.setColorAt(0.0, t.accent);
        g.setColorAt(0.75, t.accent2);
        g.setColorAt(1.0, t.accent);
        p.setPen(QPen(withAlpha(t.accent, 50), 12, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(r, start, int(span * frac));
        p.setPen(QPen(QBrush(g), 6, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(r, start, int(span * frac));
    }
    // knob
    QRectF knob = r.adjusted(10, 10, -10, -10);
    QRadialGradient kg(knob.center() - QPointF(4, 6), knob.width() * 0.7);
    kg.setColorAt(0, t.dark ? QColor(255, 255, 255, 45) : QColor(255, 255, 255, 255));
    kg.setColorAt(1, t.dark ? QColor(255, 255, 255, 8) : QColor(240, 225, 200, 255));
    p.setPen(QPen(t.panelBorder, 1));
    p.setBrush(kg);
    p.drawEllipse(knob);
    // indicator dot
    qreal ang = qDegreesToRadians(225.0 - 270.0 * frac);
    QPointF dot = knob.center() + QPointF(qCos(ang), -qSin(ang)) * (knob.width() / 2 - 6);
    p.setPen(Qt::NoPen);
    p.setBrush(muted_ ? t.textDim : t.accent);
    p.drawEllipse(dot, 3, 3);
    if (muted_) {
        drawGlyph(p, Glyph::Mute, knob.adjusted(10, 10, -10, -10), t.textDim);
    } else {
        QFont f = font(); f.setBold(true);
        p.setFont(f);
        p.setPen(t.text);
        p.drawText(knob, Qt::AlignCenter, volume_ < 0 ? QStringLiteral("–") : QString::number(volume_));
    }
}

void VolumeDial::mousePressEvent(QMouseEvent* e) {
    dragging_ = true;
    dragStartY_ = int(e->position().y());
    dragStartVol_ = qMax(0, volume_);
}

void VolumeDial::mouseMoveEvent(QMouseEvent* e) {
    if (dragging_) change(dragStartVol_ + (dragStartY_ - int(e->position().y())) / 2);
}

void VolumeDial::mouseReleaseEvent(QMouseEvent*) { dragging_ = false; }
void VolumeDial::mouseDoubleClickEvent(QMouseEvent*) { emit muteToggled(); }

void VolumeDial::wheelEvent(QWheelEvent* e) {
    change(qMax(0, volume_) + (e->angleDelta().y() > 0 ? 2 : -2));
    e->accept();
}

// --------------------------------------------------------------- TvScreen ---

TvScreen::TvScreen(QWidget* parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    anim_.setInterval(70);
    connect(&anim_, &QTimer::timeout, this, [this] {
        ++frame_;
        auto* rng = QRandomGenerator::global();
        for (float& b : bars_) b = b * 0.55f + 0.45f * float(rng->bounded(100)) / 100.f;
        if (state_ == State::Offline || state_ == State::Idle || state_ == State::Loading || thumb_.isNull()) {
            if (noise_.isNull()) noise_ = QImage(96, 54, QImage::Format_RGB32);
            for (int y = 0; y < noise_.height(); ++y) {
                auto* line = reinterpret_cast<QRgb*>(noise_.scanLine(y));
                for (int x = 0; x < noise_.width(); ++x) {
                    int v = rng->bounded(256);
                    line[x] = qRgb(v, v, v);
                }
            }
        }
        update();
    });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void TvScreen::setState(State s) {
    if (s == state_) return;
    state_ = s;
    updateTimer();
    update();
}

void TvScreen::updateTimer() {
    bool want = isVisible() && state_ != State::Paused;
    if (want && !anim_.isActive()) anim_.start();
    if (!want) anim_.stop();
}

void TvScreen::showEvent(QShowEvent*) { updateTimer(); }
void TvScreen::hideEvent(QHideEvent*) { anim_.stop(); }

void TvScreen::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const Theme& t = theme();

    // keep a 16:9-ish TV inside the widget, room for antennas and feet
    QRectF avail = QRectF(rect()).adjusted(10, 34, -10, -16);
    qreal w = qMin(avail.width(), (avail.height()) * 16.0 / 10.0);
    qreal h = w * 10.0 / 16.0;
    QRectF body(avail.center().x() - w / 2, avail.center().y() - h / 2, w, h);

    // antennas (wiggle a bit while playing)
    qreal wig = state_ == State::Playing ? 3 * qSin(frame_ * 0.25) : 0;
    QPointF base(body.center().x(), body.top() + 2);
    p.setPen(QPen(t.textDim, 3, Qt::SolidLine, Qt::RoundCap));
    QPointF a1 = base + QPointF(-w * 0.16 + wig, -30), a2 = base + QPointF(w * 0.13 - wig, -32);
    p.drawLine(base, a1);
    p.drawLine(base, a2);
    p.setPen(Qt::NoPen);
    p.setBrush(t.accent);
    p.drawEllipse(a1, 4.5, 4.5);
    p.setBrush(t.accent2);
    p.drawEllipse(a2, 4.5, 4.5);

    // feet
    p.setBrush(t.textDim);
    p.drawRoundedRect(QRectF(body.left() + w * 0.18, body.bottom() - 2, 16, 12), 3, 3);
    p.drawRoundedRect(QRectF(body.right() - w * 0.18 - 16, body.bottom() - 2, 16, 12), 3, 3);

    // cabinet with glow
    for (int i = 6; i > 0; --i) {
        p.setPen(QPen(withAlpha(state_ == State::Playing ? t.accent : t.accent2, 10), i * 3));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(body, 26, 26);
    }
    QLinearGradient cab(body.topLeft(), body.bottomLeft());
    cab.setColorAt(0, t.dark ? QColor(48, 44, 58) : QColor(255, 250, 240));
    cab.setColorAt(1, t.dark ? QColor(20, 18, 26) : QColor(225, 200, 165));
    p.setPen(QPen(t.panelBorder, 1.5));
    p.setBrush(cab);
    p.drawRoundedRect(body, 26, 26);

    // screen
    QRectF screen = body.adjusted(18, 16, -18, -34);
    QPainterPath sp;
    sp.addRoundedRect(screen, 18, 18);
    p.save();
    p.setClipPath(sp);
    p.fillRect(screen, t.screen);
    bool showNoise = state_ == State::Offline || state_ == State::Idle || state_ == State::Loading;
    if (!showNoise && !thumb_.isNull()) {
        drawCover(p, thumb_, screen);
        if (state_ == State::Paused) p.fillRect(screen, QColor(0, 0, 0, 110));
    } else if (!showNoise) {
        QLinearGradient g(screen.topLeft(), screen.bottomRight());
        g.setColorAt(0, withAlpha(t.accent, 90));
        g.setColorAt(1, withAlpha(t.accent2, 90));
        p.fillRect(screen, g);
        drawGlyph(p, kindGlyph_, QRectF(screen.center() - QPointF(40, 40), QSizeF(80, 80)), QColor(255, 255, 255, 200));
    } else if (!noise_.isNull()) {
        p.setOpacity(state_ == State::Offline ? 0.22 : 0.12);
        p.drawImage(screen, noise_);
        p.setOpacity(1);
        QString msg = state_ == State::Offline ? QStringLiteral("KEIN SIGNAL")
                     : state_ == State::Loading ? QStringLiteral("LADE …")
                                                : QStringLiteral("BEREIT");
        QFont f = font(); f.setBold(true); f.setPointSizeF(qMax(10.0, screen.height() / 9)); f.setLetterSpacing(QFont::AbsoluteSpacing, 4);
        p.setFont(f);
        p.setPen(withAlpha(state_ == State::Offline ? QColor("#ff4d6d") : t.accent, 220));
        p.drawText(screen, Qt::AlignCenter, msg);
    }
    // equalizer
    if (state_ == State::Playing && equalizer_) {
        int n = 16;
        qreal bw = screen.width() / (n * 1.6);
        for (int i = 0; i < n; ++i) {
            qreal bh = (0.15 + 0.85 * bars_[i]) * screen.height() * 0.22;
            QRectF bar(screen.left() + 14 + i * bw * 1.6, screen.bottom() - 10 - bh, bw, bh);
            QLinearGradient g(bar.bottomLeft(), bar.topLeft());
            g.setColorAt(0, withAlpha(t.accent, 200));
            g.setColorAt(1, withAlpha(t.accent2, 200));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawRoundedRect(bar, 2, 2);
        }
    }
    if (state_ == State::Paused) drawGlyph(p, Glyph::Pause, QRectF(screen.center() - QPointF(30, 30), QSizeF(60, 60)), Qt::white);
    // scanlines + glass reflection
    p.setPen(QColor(0, 0, 0, 28));
    for (qreal y = screen.top(); y < screen.bottom(); y += 3) p.drawLine(QPointF(screen.left(), y), QPointF(screen.right(), y));
    QLinearGradient glass(screen.topLeft(), screen.bottomRight());
    glass.setColorAt(0, QColor(255, 255, 255, 40));
    glass.setColorAt(0.35, QColor(255, 255, 255, 0));
    p.fillRect(screen, glass);
    // badge
    if (!badge_.isEmpty() && !showNoise) {
        QFont f = font(); f.setBold(true); f.setPointSizeF(f.pointSizeF() * 0.8);
        p.setFont(f);
        QFontMetricsF fm(f);
        QRectF pill(screen.left() + 12, screen.top() + 12, fm.horizontalAdvance(badge_) + 18, fm.height() + 6);
        p.setPen(Qt::NoPen);
        p.setBrush(live_ ? QColor(255, 51, 85, 210) : QColor(0, 0, 0, 150));
        p.drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
        p.setPen(Qt::white);
        p.drawText(pill, Qt::AlignCenter, badge_);
    }
    p.restore();
    p.setPen(QPen(QColor(0, 0, 0, 120), 2));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(screen, 18, 18);

    // control strip: LED + knobs + brand
    qreal cy = body.bottom() - 17;
    QColor led = state_ == State::Offline ? QColor("#ff3355")
               : state_ == State::Playing ? QColor("#3dff8b")
               : state_ == State::Paused  ? QColor("#ffb020")
                                          : t.accent2;
    qreal blink = state_ == State::Loading ? (0.4 + 0.6 * ((frame_ / 4) % 2)) : 1.0;
    glowEllipse(p, QPointF(body.left() + 34, cy), 4, withAlpha(led, int(255 * blink)), 4);
    p.setPen(Qt::NoPen);
    p.setBrush(withAlpha(led, int(255 * blink)));
    p.drawEllipse(QPointF(body.left() + 34, cy), 4, 4);
    p.setBrush(t.textDim);
    p.drawEllipse(QPointF(body.right() - 34, cy), 6, 6);
    p.drawEllipse(QPointF(body.right() - 54, cy), 6, 6);
    QFont bf = font(); bf.setBold(true); bf.setPointSizeF(bf.pointSizeF() * 0.8); bf.setLetterSpacing(QFont::AbsoluteSpacing, 3);
    p.setFont(bf);
    p.setPen(t.textDim);
    p.drawText(QRectF(body.left(), cy - 8, body.width(), 16), Qt::AlignCenter, QStringLiteral("LG·CAST"));
}

// --------------------------------------------------------------- Backdrop ---

Backdrop::Backdrop(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_StyledBackground, false);
    anim_.setInterval(50);
    connect(&anim_, &QTimer::timeout, this, [this] { t_ += 0.05; update(); });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void Backdrop::showEvent(QShowEvent*) { anim_.start(); }
void Backdrop::hideEvent(QHideEvent*) { anim_.stop(); }

void Backdrop::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Theme& th = theme();
    QLinearGradient bg(0, 0, 0, height());
    bg.setColorAt(0, th.bgTop);
    bg.setColorAt(1, th.bgBottom);
    p.fillRect(rect(), bg);
    struct Blob { QColor c; double fx, fy, ph, size; };
    const Blob blobs[] = {
        {th.blobA, 0.21, 0.13, 0.0, 0.55},
        {th.blobB, 0.17, 0.23, 2.1, 0.50},
        {th.accent2, 0.11, 0.19, 4.2, 0.35},
    };
    p.setPen(Qt::NoPen);
    for (const auto& b : blobs) {
        QPointF c(width() * (0.5 + 0.38 * qSin(t_ * b.fx + b.ph)), height() * (0.5 + 0.38 * qCos(t_ * b.fy + b.ph * 1.3)));
        qreal r = qMax(width(), height()) * b.size;
        QRadialGradient g(c, r);
        g.setColorAt(0, withAlpha(b.c, th.dark ? 70 : 90));
        g.setColorAt(1, withAlpha(b.c, 0));
        p.setBrush(g);
        p.drawEllipse(c, r, r);
    }
}

// ----------------------------------------------------------- GradientTitle ---

GradientTitle::GradientTitle(const QString& text, QWidget* parent) : QWidget(parent), text_(text) {
    setMinimumSize(sizeHint());
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

QSize GradientTitle::sizeHint() const {
    QFont f = font(); f.setPointSizeF(22); f.setWeight(QFont::Black);
    QFontMetrics fm(f);
    return {fm.horizontalAdvance(text_) + 60, fm.height() + 12};
}

void GradientTitle::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QFont f = font(); f.setPointSizeF(22); f.setWeight(QFont::Black);
    QFontMetricsF fm(f);
    drawGlyph(p, Glyph::Tv, QRectF(0, (height() - 40) / 2.0, 40, 40), theme().accent);
    QPainterPath path;
    path.addText(QPointF(50, (height() + fm.ascent() - fm.descent()) / 2), f, text_);
    QRectF r = path.boundingRect();
    QLinearGradient g(r.topLeft(), r.topRight());
    g.setColorAt(0, theme().accent);
    g.setColorAt(1, theme().accent2);
    p.fillPath(path, g);
}

// -------------------------------------------------------- PlaylistDelegate ---

void PlaylistDelegate::paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const {
    const Theme& t = theme();
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    QRectF r = QRectF(opt.rect).adjusted(2, 2, -4, -2);
    bool current = idx.data(CurrentRole).toBool();
    bool selected = opt.state & QStyle::State_Selected;
    bool hover = opt.state & QStyle::State_MouseOver;
    if (current) {
        QLinearGradient g(r.topLeft(), r.topRight());
        g.setColorAt(0, withAlpha(t.accent, 110));
        g.setColorAt(1, withAlpha(t.accent2, 50));
        p->setPen(QPen(withAlpha(t.accent, 180), 1));
        p->setBrush(g);
        p->drawRoundedRect(r, 12, 12);
    } else if (selected || hover) {
        p->setPen(QPen(t.panelBorder, 1));
        p->setBrush(withAlpha(t.text, selected ? 30 : 14));
        p->drawRoundedRect(r, 12, 12);
    }
    int kind = idx.data(KindRole).toInt();
    Glyph g = kind == 0 ? Glyph::Photo : kind == 2 ? Glyph::Music : Glyph::Film;
    QRectF icon(r.left() + 8, r.center().y() - 15, 30, 30);
    p->setPen(Qt::NoPen);
    p->setBrush(withAlpha(current ? QColor(Qt::white) : t.accent, current ? 50 : 30));
    p->drawRoundedRect(icon, 9, 9);
    drawGlyph(*p, current ? Glyph::Play : g, icon.adjusted(6, 6, -6, -6), current ? QColor(Qt::white) : t.accent);

    QRectF text(icon.right() + 10, r.top() + 4, r.right() - icon.right() - 16, r.height() - 8);
    QFont f = opt.font;
    f.setBold(current);
    p->setFont(f);
    p->setPen(t.text);
    QFontMetrics fm(f);
    QString name = fm.elidedText(idx.data(Qt::DisplayRole).toString(), Qt::ElideMiddle, int(text.width()));
    p->drawText(text.adjusted(0, 0, 0, -text.height() / 2), Qt::AlignLeft | Qt::AlignBottom, name);
    QFont sf = opt.font;
    sf.setPointSizeF(sf.pointSizeF() * 0.82);
    p->setFont(sf);
    p->setPen(t.textDim);
    QString dir = idx.data(PathRole).toString().section('/', 0, -2);
    p->drawText(text.adjusted(0, text.height() / 2, 0, 0), Qt::AlignLeft | Qt::AlignTop,
                QFontMetrics(sf).elidedText(dir, Qt::ElideLeft, int(text.width())));
    // Weiterschauen: thin bar showing how far the film was watched
    const double watched = idx.data(ResumeRole).toDouble();
    if (watched > 0) {
        QRectF bar(text.left(), r.bottom() - 4, text.width(), 3);
        p->setPen(Qt::NoPen);
        p->setBrush(withAlpha(t.text, 30));
        p->drawRoundedRect(bar, 1.5, 1.5);
        bar.setWidth(bar.width() * std::min(1.0, watched));
        p->setBrush(t.accent);
        p->drawRoundedRect(bar, 1.5, 1.5);
    }
    p->restore();
}

// ------------------------------------------------------------ PlaylistView ---

PlaylistView::PlaylistView(QWidget* parent) : QListWidget(parent) {
    setDragDropMode(QAbstractItemView::InternalMove);
    setDefaultDropAction(Qt::MoveAction);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setMouseTracking(true);
    setAcceptDrops(true);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    connect(&ThemeManager::instance(), &ThemeManager::changed, viewport(), qOverload<>(&QWidget::update));
}

void PlaylistView::dragEnterEvent(QDragEnterEvent* e) {
    if (e->mimeData()->hasUrls() && e->source() != this) e->acceptProposedAction();
    else QListWidget::dragEnterEvent(e);
}

void PlaylistView::dragMoveEvent(QDragMoveEvent* e) {
    if (e->mimeData()->hasUrls() && e->source() != this) e->acceptProposedAction();
    else QListWidget::dragMoveEvent(e);
}

void PlaylistView::dropEvent(QDropEvent* e) {
    if (e->mimeData()->hasUrls() && e->source() != this) {
        QStringList files;
        for (const QUrl& u : e->mimeData()->urls())
            if (u.isLocalFile()) files << u.toLocalFile();
        e->acceptProposedAction();
        if (!files.isEmpty()) emit filesDropped(files);
        return;
    }
    QListWidget::dropEvent(e);
    QTimer::singleShot(0, this, [this] {
        QStringList order;
        for (int i = 0; i < count(); ++i) order << item(i)->data(PlaylistDelegate::PathRole).toString();
        emit reordered(order);
    });
}

void PlaylistView::paintEvent(QPaintEvent* e) {
    QListWidget::paintEvent(e);
    if (count() > 0) return;
    QPainter p(viewport());
    p.setRenderHint(QPainter::Antialiasing);
    const Theme& t = theme();
    QRectF r = QRectF(viewport()->rect()).adjusted(12, 12, -12, -12);
    QPen pen(withAlpha(t.accent, 120), 2, Qt::DashLine);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r, 16, 16);
    drawGlyph(p, Glyph::Playlist, QRectF(r.center() - QPointF(26, 46), QSizeF(52, 52)), withAlpha(t.accent, 200));
    p.setPen(t.textDim);
    p.drawText(r.adjusted(10, r.height() / 2 + 14, -10, 0), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
               QStringLiteral("Bilder, Videos oder Ordner hierher ziehen\noder über + hinzufügen"));
}
