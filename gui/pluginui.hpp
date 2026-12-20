// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Plugin user interface: the "Plugins" tab of the options window (list, details, switching plugins and
// their parts on/off, settings) and the plugin bar in the main window (a button per enabled plugin part
// with main-window settings, e.g. equalizer or playback speed, opening a small panel with its controls).
#include "plugins.hpp"

#include <QWidget>
#include <functional>

class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QVBoxLayout;
class QHBoxLayout;

// Editor for one plugin setting (slider / switch / choice). onChange gets the new value on user edits.
QWidget* paramEditor(const visualtv::plugins::Param& p, QWidget* parent, const std::function<void(float)>& onChange,
                     bool vertical = false);
// "1,50 ×" – value with unit, German decimal comma
QString paramText(const visualtv::plugins::Param& p, float v);

class PluginsPage : public QWidget {
    Q_OBJECT
public:
    explicit PluginsPage(QWidget* parent = nullptr);
    void refresh();  // settings may have changed elsewhere (main window)

signals:
    // something was switched or set; restartPlayback: the running playback should restart with it
    void changed(bool restartPlayback);

private:
    void fill();
    void showDetails();
    QTreeWidget* tree_;
    QLabel* info_;
    QWidget* settings_;
    QVBoxLayout* settingsLay_;
    QLabel* note_;
    bool loading_ = false;
};

class PluginBar : public QWidget {
    Q_OBJECT
public:
    explicit PluginBar(QWidget* parent = nullptr);
    void rebuild();
    void openPanelAt(int index);  // n-th button's panel (screenshots)

signals:
    void changed(bool restartPlayback);

private:
    void openPanel(const visualtv::plugins::Extension* x, QWidget* anchor);
    QHBoxLayout* lay_;
};
