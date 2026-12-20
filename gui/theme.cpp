// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "theme.hpp"

#include "i18n_qt.hpp"
#include "plugins.hpp"

static QString rgba(const QColor& c) {
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

ThemeManager& ThemeManager::instance() {
    static ThemeManager tm;
    return tm;
}

ThemeManager::ThemeManager() { build(); }

void ThemeManager::build() {
    themes_ = {
        {"neon", T("theme.neon.name"), QColor("#16052a"), QColor("#04060f"), QColor("#ff2bd6"), QColor("#00e5ff"),
         QColor(255, 255, 255, 18), QColor(255, 255, 255, 34), QColor("#ff2bd6"), QColor("#00e5ff"), QColor("#f6eeff"),
         QColor("#a99cc6"), QColor("#1a0b2e"), true},
        {"vhs", T("theme.vhs.name"), QColor("#2d1236"), QColor("#110818"), QColor("#ff7a18"), QColor("#ffd23f"),
         QColor(255, 240, 220, 20), QColor(255, 200, 150, 40), QColor("#ff7a18"), QColor("#2ec4b6"), QColor("#fff3e0"),
         QColor("#cfae90"), QColor("#24121c"), true},
        {"ocean", T("theme.ocean.name"), QColor("#0b1d3a"), QColor("#030a17"), QColor("#3a86ff"), QColor("#8338ec"),
         QColor(200, 220, 255, 18), QColor(160, 200, 255, 38), QColor("#3a86ff"), QColor("#06d6a0"), QColor("#eaf2ff"),
         QColor("#8ea6c8"), QColor("#071428"), true},
        {"matrix", T("theme.matrix.name"), QColor("#03140a"), QColor("#000000"), QColor("#00ff66"), QColor("#007a33"),
         QColor(0, 255, 102, 14), QColor(0, 255, 102, 40), QColor("#00ff66"), QColor("#b6ff00"), QColor("#d7ffe3"),
         QColor("#5fae7c"), QColor("#001a0a"), true},
        {"popcorn", T("theme.popcorn.name"), QColor("#fff8e7"), QColor("#ffdca8"), QColor("#ff595e"), QColor("#ffca3a"),
         QColor(255, 255, 255, 170), QColor(120, 60, 0, 40), QColor("#e63946"), QColor("#f4a261"), QColor("#2b2118"),
         QColor("#7a6650"), QColor("#3a2a1c"), false},
    };
    // themes from plugins (sdk/visualtv_plugin.h: VT_EXT_THEME)
    for (const visualtv::plugins::Extension* x : visualtv::plugins::active(VT_EXT_THEME)) {
        const auto* d = static_cast<const VtTheme*>(x->desc);
        const QString id = QStringLiteral("plugin:") + QString::fromStdString(x->key);
        auto c = [](uint32_t argb) { return QColor::fromRgba(argb); };
        themes_.push_back({id, T(x->key + ".name", x->name), c(d->bg_top), c(d->bg_bottom), c(d->blob_a), c(d->blob_b),
                           c(d->panel), c(d->panel_border), c(d->accent), c(d->accent2), c(d->text), c(d->text_dim),
                           c(d->screen), d->dark != 0});
    }
}

void ThemeManager::reloadPlugins() {
    const QString cur = current().id;
    build();
    int idx = 0;
    for (int i = 0; i < themes_.size(); ++i)
        if (themes_[i].id == cur) idx = i;
    const bool lost = themes_[idx].id != cur;  // its plugin was switched off: back to the first theme
    index_ = idx;
    emit listChanged();
    if (lost) emit changed();
}

void ThemeManager::setCurrent(const QString& id) {
    for (int i = 0; i < themes_.size(); ++i) {
        if (themes_[i].id == id && i != index_) {
            index_ = i;
            emit changed();
            return;
        }
    }
}

QString ThemeManager::styleSheet() const {
    const Theme& t = current();
    QColor field = t.dark ? QColor(0, 0, 0, 90) : QColor(255, 255, 255, 200);
    QColor sel = t.accent;
    sel.setAlpha(110);
    return QStringLiteral(R"(
QWidget { color: %1; font-size: 10pt; }
QLabel#title { font-size: 20pt; font-weight: 800; letter-spacing: 1px; }
QLabel#nowTitle { font-size: 15pt; font-weight: 700; }
QLabel#dim, QLabel#time { color: %2; }
QLabel#sectionTitle { font-size: 11pt; font-weight: 700; color: %3; letter-spacing: 2px; }
QFrame#panel { background: %4; border: 1px solid %5; border-radius: 18px; }
QComboBox, QSpinBox { background: %6; border: 1px solid %5; border-radius: 10px; padding: 4px 10px; min-height: 22px; }
QComboBox:hover, QSpinBox:hover { border-color: %3; }
QComboBox::drop-down { border: none; width: 18px; }
QComboBox QAbstractItemView { background: %7; border: 1px solid %5; selection-background-color: %8; outline: none; }
QSpinBox::up-button, QSpinBox::down-button { width: 0; border: none; }
QCheckBox::indicator { width: 16px; height: 16px; border-radius: 5px; border: 1px solid %5; background: %6; }
QCheckBox::indicator:checked { background: %3; border-color: %3; }
QListView { background: transparent; border: none; outline: none; }
QListView::item { padding: 6px 8px; border-radius: 8px; }
QListView::item:hover { background: %9; }
QListView::item:selected { background: %8; color: %1; }
QListView::indicator { width: 16px; height: 16px; border-radius: 5px; border: 1px solid %5; background: %6; }
QListView::indicator:checked { background: %3; border-color: %3; }
QLineEdit { background: %6; border: 1px solid %5; border-radius: 10px; padding: 4px 10px; min-height: 22px; selection-background-color: %8; }
QLineEdit:focus { border-color: %3; }
QTreeView { background: %6; alternate-background-color: %9; border: 1px solid %5; border-radius: 10px; outline: none; }
QTreeView::item { padding: 4px 2px; }
QTreeView::item:hover { background: %9; }
QTreeView::item:selected { background: %8; color: %1; }
QHeaderView { background: transparent; }
QHeaderView::section { background: transparent; color: %2; border: none; border-bottom: 1px solid %5; padding: 4px 6px; font-weight: 700; }
QTabWidget::pane { border: 1px solid %5; border-radius: 14px; background: %4; top: -1px; }
QTabBar { qproperty-drawBase: 0; }
QTabBar::tab { background: transparent; color: %2; padding: 8px 14px; margin-right: 2px; border: 1px solid transparent;
               border-top-left-radius: 10px; border-top-right-radius: 10px; font-weight: 600; }
QTabBar::tab:hover { color: %1; }
QTabBar::tab:selected { color: %1; background: %4; border-color: %5; border-bottom-color: transparent; }
QTabBar::tab:selected { border-top: 2px solid %3; }
QPushButton { background: %6; border: 1px solid %5; border-radius: 10px; padding: 6px 16px; }
QPushButton:hover { border-color: %3; }
QPushButton:default { background: %3; color: white; border-color: %3; font-weight: 700; }
QSlider::groove:horizontal { height: 6px; border-radius: 3px; background: %5; }
QSlider::sub-page:horizontal { border-radius: 3px; background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %3, stop:1 %10); }
QSlider::handle:horizontal { width: 16px; height: 16px; margin: -6px 0; border-radius: 8px; background: white; border: 2px solid %3; }
QDialog { background: %7; }
QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }
QScrollBar::handle:vertical { background: %5; border-radius: 4px; min-height: 30px; }
QScrollBar::handle:vertical:hover { background: %3; }
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { height: 0; background: none; }
QToolTip { background: %7; color: %1; border: 1px solid %3; border-radius: 6px; padding: 4px; }
QMenu { background: %7; border: 1px solid %5; border-radius: 8px; padding: 4px; }
QMenu::item { padding: 6px 22px; border-radius: 6px; }
QMenu::item:selected { background: %8; }
)")
        .arg(t.text.name(), t.textDim.name(), t.accent.name(), rgba(t.panel), rgba(t.panelBorder), rgba(field),
             t.bgBottom.name(), rgba(sel))
        .arg(rgba(QColor(t.text.red(), t.text.green(), t.text.blue(), 18)), t.accent2.name());
}
