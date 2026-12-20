// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Hand-painted, theme-aware widgets for the visualtv GUI.
#include <QAbstractButton>
#include <QListWidget>
#include <QImage>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

enum class Glyph {
    Play, Pause, Stop, Next, Prev, Add, Folder, Remove, Clear, Radar, Repeat, Volume, Mute, Film, Photo, Music, Tv, Save, Playlist, Radio, Pc, Power, Screen
};

// Draws a vector glyph centred in `r`.
void drawGlyph(class QPainter& p, Glyph g, const QRectF& r, const QColor& color);

// Round glowing button. "primary" buttons are big and filled with the accent gradient.
class GlowButton : public QAbstractButton {
    Q_OBJECT
public:
    GlowButton(Glyph glyph, int diameter, bool primary = false, QWidget* parent = nullptr);
    void setGlyph(Glyph g) { glyph_ = g; update(); }
    QSize sizeHint() const override { return {diameter_ + 12, diameter_ + 12}; }

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    Glyph glyph_;
    int diameter_;
    bool primary_;
    qreal hover_ = 0;
    QVariantAnimation anim_;
};

// Film-strip timeline: sprocket holes, real preview frames from the video, glowing
// progress + playhead, hover bubble with a large preview and the time.
class FilmTimeline : public QWidget {
    Q_OBJECT
public:
    static constexpr int kFrames = 24;
    explicit FilmTimeline(QWidget* parent = nullptr);
    void setTimes(double pos, double dur);
    void setLive(bool live) { live_ = live; update(); }
    void clearFrames();
    void setFrame(int index, const QImage& img);
    void setChapters(const QList<double>& starts, const QStringList& titles);
    bool dragging() const { return dragging_; }
    QSize sizeHint() const override { return {520, 132}; }
    QSize minimumSizeHint() const override { return {260, 132}; }

signals:
    void seekRequested(double seconds);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    double valueAt(double x) const;
    double snapped(double x) const;  // value at x, snapped to a chapter start nearby
    int chapterAt(double seconds) const;
    QRectF strip() const;
    const QImage* frameAt(double seconds) const;
    double pos_ = -1, dur_ = -1, dragValue_ = 0;
    bool dragging_ = false, live_ = false;
    int hoverX_ = -1;
    QImage frames_[kFrames];
    QList<double> chapStarts_;
    QStringList chapTitles_;
    QTimer pulse_;
    qint64 tick_ = 0;
};

// Rotary volume knob (drag up/down, mouse wheel, double-click = mute).
class VolumeDial : public QWidget {
    Q_OBJECT
public:
    explicit VolumeDial(QWidget* parent = nullptr);
    void setVolume(int v);
    void setMuted(bool m) { muted_ = m; update(); }
    bool busy() const;
    QSize sizeHint() const override { return {74, 74}; }

signals:
    void volumeRequested(int v);
    void muteToggled();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    void change(int v);
    int volume_ = -1;
    bool muted_ = false, dragging_ = false;
    int dragStartY_ = 0, dragStartVol_ = 0;
    QTimer commit_;
    qint64 lastUserChange_ = 0;
};

// Retro TV set showing a thumbnail of what is playing, an equalizer and status LED.
class TvScreen : public QWidget {
    Q_OBJECT
public:
    enum class State { Offline, Idle, Loading, Playing, Paused };
    explicit TvScreen(QWidget* parent = nullptr);
    void setState(State s);
    void setThumbnail(const QImage& img) { thumb_ = img; update(); }
    void setBadge(const QString& badge, bool live) { badge_ = badge; live_ = live; update(); }
    void setKindGlyph(Glyph g) { kindGlyph_ = g; update(); }
    void setEqualizer(bool on) { equalizer_ = on; update(); }
    QSize sizeHint() const override { return {520, 330}; }
    QSize minimumSizeHint() const override { return {320, 210}; }

protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    void updateTimer();
    State state_ = State::Offline;
    QImage thumb_, noise_;
    QString badge_;
    bool live_ = false;
    Glyph kindGlyph_ = Glyph::Film;
    bool equalizer_ = true;
    QTimer anim_;
    qint64 frame_ = 0;
    float bars_[16] = {};
};

// Animated gradient backdrop with drifting lights (used as central widget).
class Backdrop : public QWidget {
    Q_OBJECT
public:
    explicit Backdrop(QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    QTimer anim_;
    double t_ = 0;
};

// Gradient text label for the app title.
class GradientTitle : public QWidget {
    Q_OBJECT
public:
    GradientTitle(const QString& text, QWidget* parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QString text_;
};

// Playlist rows: type glyph, name, folder, highlight for the current item.
class PlaylistDelegate : public QStyledItemDelegate {
public:
    enum Roles { PathRole = Qt::UserRole, KindRole, CurrentRole, ResumeRole /* 0..1 watched */ };
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {200, 46}; }
};

// Playlist list: internal drag & drop to reorder, accepts files dropped from outside.
class PlaylistView : public QListWidget {
    Q_OBJECT
public:
    explicit PlaylistView(QWidget* parent = nullptr);

signals:
    void filesDropped(const QStringList& files);
    void reordered(const QStringList& files);

protected:
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
};
