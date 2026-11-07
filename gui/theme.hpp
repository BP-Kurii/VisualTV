// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <QColor>
#include <QList>
#include <QObject>
#include <QString>

struct Theme {
    QString id;
    QString name;
    QColor bgTop, bgBottom;    // window gradient
    QColor blobA, blobB;       // animated backdrop lights
    QColor panel, panelBorder; // glass panels
    QColor accent, accent2;    // primary gradient
    QColor text, textDim;
    QColor screen;             // TV screen idle colour
    bool dark = true;
};

class ThemeManager : public QObject {
    Q_OBJECT
public:
    static ThemeManager& instance();
    const QList<Theme>& themes() const { return themes_; }
    const Theme& current() const { return themes_[index_]; }
    void setCurrent(const QString& id);
    void reloadPlugins();  // plugin themes switched on/off: rebuild the list (keeps the current theme if it stays)
    QString styleSheet() const;

signals:
    void changed();
    void listChanged();  // themes added/removed (fill combo boxes again)

private:
    ThemeManager();
    void build();
    QList<Theme> themes_;
    int index_ = 0;
};

inline const Theme& theme() { return ThemeManager::instance().current(); }
