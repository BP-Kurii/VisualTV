// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "pluginui.hpp"

#include "i18n_qt.hpp"
#include "theme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSplitter>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <cmath>

namespace pl = visualtv::plugins;

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }

const pl::Plugin* findPlugin(const QString& id) {
    for (const auto& p : pl::all())
        if (qs(p.id) == id) return &p;
    return nullptr;
}
const pl::Extension* findExt(const QString& key) {
    for (const auto& p : pl::all())
        for (const auto& x : p.ext)
            if (qs(x.key) == key) return &x;
    return nullptr;
}
bool needsRestart(uint32_t type) { return type == VT_EXT_MEDIA_FILTER; }
// texts of plugins in the chosen language: "<plugin id>.name", "<plugin id>/<ext id>.name", "<…>/<param id>.label" …,
// with the plugin's own text as fallback
QString pluginName(const pl::Plugin& p) { return T(p.id + ".name", p.name); }
QString pluginDescription(const pl::Plugin& p) { return T(p.id + ".description", p.description); }
QString extName(const pl::Extension& x) { return T(x.key + ".name", x.name); }
QString extDescription(const pl::Extension& x) { return T(x.key + ".description", x.description); }
QString paramLabel(const pl::Param& p) { return T(p.key + ".label", p.label); }
QString paramDescription(const pl::Param& p) { return T(p.key + ".description", p.description); }
QString paramUnit(const pl::Param& p) { return T(p.key + ".unit", p.unit); }
QStringList paramChoices(const pl::Param& p) {
    QStringList own;
    for (const auto& c : p.choices) own << qs(c);
    QStringList l = T(p.key + ".choices", own.join(QLatin1Char('|')).toStdString()).split(QLatin1Char('|'));
    return l.size() == own.size() ? l : own;  // a translation with a different count would shift the values
}

bool hasMainParams(const pl::Extension& x) {
    for (const auto& q : x.params)
        if (q.flags & VT_PARAM_MAIN_WINDOW) return true;
    return false;
}

}  // namespace

QString paramText(const pl::Param& p, float v) {
    if (p.kind == VT_PARAM_SWITCH) return v > 0.5f ? T("plugins.value.on") : T("plugins.value.off");
    if (p.kind == VT_PARAM_CHOICE) {
        const int i = int(std::lround(v));
        const QStringList choices = paramChoices(p);
        return i >= 0 && i < choices.size() ? choices[i] : QString::number(i);
    }
    QString t = QLocale(QString::fromStdString(visualtv::i18n::current()))  // decimal separator of the chosen language
                    .toString(double(v), 'f', p.decimals);
    if (p.min < 0 && v > 0) t.prepend('+');
    if (!p.unit.empty()) t += (p.unit == "×" ? QString() : QStringLiteral(" ")) + paramUnit(p);
    return t;
}

QWidget* paramEditor(const pl::Param& p, QWidget* parent, const std::function<void(float)>& onChange, bool vertical) {
    const float v = pl::param_value(p);
    auto* w = new QWidget(parent);
    if (!p.description.empty()) w->setToolTip(paramDescription(p));
    if (p.kind == VT_PARAM_SWITCH) {
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        auto* cb = new QCheckBox(paramLabel(p), w);
        cb->setChecked(v > 0.5f);
        QObject::connect(cb, &QCheckBox::toggled, w, [onChange](bool on) { onChange(on ? 1.f : 0.f); });
        l->addWidget(cb);
        return w;
    }
    if (p.kind == VT_PARAM_CHOICE) {
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(new QLabel(paramLabel(p), w));
        auto* box = new QComboBox(w);
        for (const auto& c : paramChoices(p)) box->addItem(c);
        box->setCurrentIndex(int(std::lround(v)));
        QObject::connect(box, &QComboBox::activated, w, [onChange](int i) { onChange(float(i)); });
        l->addWidget(box, 1);
        return w;
    }
    // slider: integer steps between min and max
    const int steps = std::max(1, int(std::lround((p.max - p.min) / p.step)));
    auto* sl = new QSlider(vertical ? Qt::Vertical : Qt::Horizontal, w);
    sl->setRange(0, steps);
    sl->setValue(int(std::lround((v - p.min) / p.step)));
    sl->setPageStep(std::max(1, steps / 10));
    auto* val = new QLabel(paramText(p, v), w);
    val->setMinimumWidth(vertical ? 0 : 64);
    if (vertical) {
        auto* l = new QVBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(4);
        val->setAlignment(Qt::AlignHCenter);
        auto* name = new QLabel(paramLabel(p), w);
        name->setAlignment(Qt::AlignHCenter);
        name->setObjectName(QStringLiteral("dim"));
        sl->setMinimumHeight(150);
        l->addWidget(val);
        l->addWidget(sl, 1, Qt::AlignHCenter);
        l->addWidget(name);
    } else {
        auto* l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        auto* name = new QLabel(paramLabel(p), w);
        name->setMinimumWidth(130);
        l->addWidget(name);
        l->addWidget(sl, 1);
        l->addWidget(val);
    }
    const pl::Param pc = p;
    QObject::connect(sl, &QSlider::valueChanged, w, [pc, val, onChange](int i) {
        const float nv = std::min(pc.max, pc.min + float(i) * pc.step);
        val->setText(paramText(pc, nv));
        onChange(nv);
    });
    return w;
}

// ------------------------------------------------------------------------------- PluginsPage ---

PluginsPage::PluginsPage(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);
    auto* split = new QSplitter(Qt::Horizontal, this);
    tree_ = new QTreeWidget(split);
    tree_->setHeaderLabels({T("plugins.col.plugin"), T("plugins.col.type"), T("plugins.col.version")});
    tree_->setRootIsDecorated(true);
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree_->setMinimumWidth(340);

    auto* scroll = new QScrollArea(split);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet(QStringLiteral("QScrollArea{background:transparent} QScrollArea>QWidget>QWidget{background:transparent}"));
    auto* right = new QWidget(scroll);
    auto* rl = new QVBoxLayout(right);
    rl->setContentsMargins(12, 0, 0, 0);
    info_ = new QLabel(right);
    info_->setWordWrap(true);
    info_->setTextFormat(Qt::RichText);
    info_->setOpenExternalLinks(true);
    info_->setTextInteractionFlags(Qt::TextBrowserInteraction);
    info_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    rl->addWidget(info_);
    settings_ = new QWidget(right);
    settingsLay_ = new QVBoxLayout(settings_);
    settingsLay_->setContentsMargins(0, 8, 0, 0);
    rl->addWidget(settings_);
    rl->addStretch();
    scroll->setWidget(right);
    split->addWidget(tree_);
    split->addWidget(scroll);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    split->setChildrenCollapsible(false);
    scroll->setMinimumWidth(300);
    split->setSizes({470, 380});
    root->addWidget(split, 1);

    note_ = new QLabel(this);
    note_->setObjectName(QStringLiteral("dim"));
    note_->setWordWrap(true);
    root->addWidget(note_);

    auto* row = new QHBoxLayout;
    auto* userDir = new QPushButton(T("plugins.btn.user_dir"), this);
    userDir->setToolTip(T("plugins.btn.user_dir_tip").arg(qs(pl::user_dir())));
    connect(userDir, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(qs(pl::user_dir()))); });
    row->addWidget(userDir);
    if (!pl::app_dirs().empty()) {
        auto* appDir = new QPushButton(T("plugins.btn.app_dir"), this);
        appDir->setToolTip(qs(pl::app_dirs().front()));
        connect(appDir, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(qs(pl::app_dirs().front()))); });
        row->addWidget(appDir);
    }
    row->addStretch();
    root->addLayout(row);

    connect(tree_, &QTreeWidget::currentItemChanged, this, [this] { showDetails(); });
    connect(tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* it, int col) {
        if (loading_ || col != 0) return;
        const QString key = it->data(0, Qt::UserRole).toString();
        const bool on = it->checkState(0) == Qt::Checked;
        pl::set_enabled(key.toStdString(), on);
        bool restart = false, later = false;
        if (const pl::Extension* x = findExt(key)) {
            restart = needsRestart(x->type);
            later = x->type == VT_EXT_VISUALIZATION || x->type == VT_EXT_THEME;
        } else if (const pl::Plugin* p = findPlugin(key)) {
            for (const auto& x : p->ext) {
                restart |= needsRestart(x.type);
                later |= x.type == VT_EXT_VISUALIZATION || x.type == VT_EXT_THEME;
            }
        }
        fill();
        showDetails();
        if (later) note_->setText(T("plugins.note.later"));
        emit changed(restart);
    });
    fill();
    if (tree_->topLevelItemCount() > 0) tree_->setCurrentItem(tree_->topLevelItem(0));
}

void PluginsPage::refresh() {
    pl::reload_settings();
    fill();
    showDetails();
}

void PluginsPage::fill() {
    loading_ = true;
    const QString cur = tree_->currentItem() ? tree_->currentItem()->data(0, Qt::UserRole).toString() : QString();
    QTreeWidgetItem* select = nullptr;
    tree_->clear();
    for (const auto& p : pl::all()) {
        auto* it = new QTreeWidgetItem(tree_);
        it->setText(0, pluginName(p));
        it->setText(1, p.user ? T("plugins.origin.own") : T("plugins.origin.shipped"));
        it->setText(2, qs(p.version));
        it->setData(0, Qt::UserRole, qs(p.id));
        const bool usable = p.loaded && !p.shadowed;
        if (usable) it->setCheckState(0, p.enabled ? Qt::Checked : Qt::Unchecked);
        else {
            it->setForeground(0, QColor(160, 160, 160));
            it->setText(1, p.shadowed ? T("plugins.state.shadowed") : T("plugins.state.error"));
        }
        if (qs(p.id) == cur && !select) select = it;
        for (const auto& x : p.ext) {
            auto* c = new QTreeWidgetItem(it);
            c->setText(0, extName(x));
            c->setText(1, QString::fromUtf8(pl::type_name(x.type)));
            c->setData(0, Qt::UserRole, qs(x.key));
            if (usable) {
                c->setCheckState(0, pl::is_enabled(x.key, x.default_enabled) ? Qt::Checked : Qt::Unchecked);
                if (!p.enabled) c->setDisabled(true);
            }
            if (qs(x.key) == cur) select = c;
        }
        it->setExpanded(true);
    }
    if (select) tree_->setCurrentItem(select);
    loading_ = false;
}

void PluginsPage::showDetails() {
    // clear the settings editors
    while (QLayoutItem* li = settingsLay_->takeAt(0)) {
        if (li->widget()) li->widget()->deleteLater();
        delete li;
    }
    QTreeWidgetItem* it = tree_->currentItem();
    if (!it) { info_->clear(); return; }
    const QString key = it->data(0, Qt::UserRole).toString();
    auto esc = [](const std::string& s) { return qs(s).toHtmlEscaped(); };
    auto row = [](const QString& k, const QString& v) {
        return v.isEmpty() ? QString() : QStringLiteral("<tr><td style='padding-right:10px;opacity:.7'>%1</td><td>%2</td></tr>").arg(k, v);
    };
    if (const pl::Extension* x = findExt(key)) {
        QString h = QStringLiteral("<h3>%1</h3><p>%2</p><p style='opacity:.7'>%3</p>")
                        .arg(extName(*x).toHtmlEscaped(), extDescription(*x).toHtmlEscaped(), QString::fromUtf8(pl::type_name(x->type)));
        if (x->type == VT_EXT_MEDIA_FILTER)
            h += QStringLiteral("<p style='opacity:.7'>%1</p>").arg(T("plugins.info.filter_converts"));
        if (hasMainParams(*x)) h += QStringLiteral("<p style='opacity:.7'>%1</p>").arg(T("plugins.info.main_window"));
        info_->setText(h);
        if (!x->params.empty()) {
            auto* t = new QLabel(T("plugins.section.settings"), settings_);
            t->setObjectName(QStringLiteral("sectionTitle"));
            settingsLay_->addWidget(t);
        }
        for (const auto& q : x->params) {
            const bool restart = (q.flags & VT_PARAM_RESTART) && x->enabled;
            const std::string pk = q.key;
            settingsLay_->addWidget(paramEditor(q, settings_, [this, pk, restart](float v) {
                pl::set_param_value(pk, v);
                emit changed(restart);
            }));
        }
        return;
    }
    const pl::Plugin* p = findPlugin(key);
    if (!p) { info_->clear(); return; }
    QString h = QStringLiteral("<h3>%1</h3>").arg(pluginName(*p).toHtmlEscaped());
    if (!p->description.empty()) h += QStringLiteral("<p>%1</p>").arg(pluginDescription(*p).toHtmlEscaped());
    h += QStringLiteral("<table>");
    h += row(T("plugins.info.version"), esc(p->version));
    h += row(T("plugins.info.author"), esc(p->author));
    if (!p->email.empty()) h += row(T("plugins.info.email"), QStringLiteral("<a href='mailto:%1'>%1</a>").arg(esc(p->email)));
    if (!p->website.empty()) h += row(T("plugins.info.website"), QStringLiteral("<a href='%1'>%1</a>").arg(esc(p->website)));
    h += row(T("plugins.info.released"), esc(p->release_date));
    h += row(T("plugins.info.license"), esc(p->license));
    h += row(T("plugins.info.id"), esc(p->id));
    h += row(T("plugins.info.api"), p->api ? QString::number(p->api) : QString());
    h += row(T("plugins.info.file"), esc(p->file));
    h += row(T("plugins.info.origin"), p->user ? T("plugins.info.origin_user") : T("plugins.info.origin_shipped"));
    QString state = !p->loaded ? QStringLiteral("<span style='color:#ff6b6b'>%1</span>").arg(T("plugins.info.not_loaded").arg(esc(p->error)))
                  : p->shadowed ? T("plugins.info.shadowed")
                  : p->enabled ? T("plugins.info.enabled") : T("plugins.info.disabled");
    h += row(T("plugins.info.state"), state);
    h += QStringLiteral("</table>");
    if (!p->ext.empty()) {
        h += QStringLiteral("<p style='opacity:.7'>%1</p>").arg(T("plugins.info.parts").arg(p->ext.size()));
    }
    info_->setText(h);
}

// --------------------------------------------------------------------------------- PluginBar ---

PluginBar::PluginBar(QWidget* parent) : QWidget(parent) {
    lay_ = new QHBoxLayout(this);
    lay_->setContentsMargins(0, 0, 0, 0);
    lay_->setSpacing(8);
    rebuild();
}

void PluginBar::rebuild() {
    while (QLayoutItem* li = lay_->takeAt(0)) {
        if (li->widget()) li->widget()->deleteLater();
        delete li;
    }
    pl::reload_settings();
    int n = 0;
    lay_->addStretch();
    for (const auto& p : pl::all())
        for (const auto& x : p.ext) {
            if (!x.enabled || !hasMainParams(x)) continue;
            QString text = extName(x);
            int mains = 0;
            const pl::Param* only = nullptr;
            for (const auto& q : x.params)
                if (q.flags & VT_PARAM_MAIN_WINDOW) { ++mains; only = &q; }
            if (mains == 1) text += QStringLiteral("  ") + paramText(*only, pl::param_value(*only));
            auto* b = new QPushButton(QStringLiteral("🎚  ") + text, this);
            b->setToolTip(extDescription(x) + QStringLiteral("\n") + T("plugins.bar.tip").arg(pluginName(p)));
            const pl::Extension* xp = &x;
            connect(b, &QPushButton::clicked, this, [this, xp, b] { openPanel(xp, b); });
            lay_->addWidget(b);
            ++n;
        }
    lay_->addStretch();
    setVisible(n > 0);
}

void PluginBar::openPanelAt(int index) {
    int i = 0;
    for (const auto& p : pl::all())
        for (const auto& x : p.ext)
            if (x.enabled && hasMainParams(x) && i++ == index)
                for (int k = 0; k < lay_->count(); ++k)
                    if (auto* b = qobject_cast<QPushButton*>(lay_->itemAt(k)->widget()); b && b->text().contains(extName(x))) {
                        openPanel(&x, b);
                        return;
                    }
}

void PluginBar::openPanel(const pl::Extension* x, QWidget* anchor) {
    auto* pop = new QFrame(nullptr, Qt::Popup);
    pop->setAttribute(Qt::WA_DeleteOnClose);
    pop->setObjectName(QStringLiteral("pluginPopup"));
    // a top-level popup has nothing behind it: solid colours from the theme instead of the glass panel
    const Theme& th = theme();
    pop->setStyleSheet(QStringLiteral("QFrame#pluginPopup { background: qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 %1, stop:1 %2);"
                                      " border: 1px solid %3; border-radius: 6px; }")
                           .arg(th.bgTop.name(), th.bgBottom.name(), th.accent.name()));
    auto* l = new QVBoxLayout(pop);
    l->setContentsMargins(16, 12, 16, 12);
    auto* t = new QLabel(extName(*x).toUpper(), pop);
    t->setObjectName(QStringLiteral("sectionTitle"));
    l->addWidget(t);
    int sliders = 0;
    for (const auto& q : x->params)
        if ((q.flags & VT_PARAM_MAIN_WINDOW) && q.kind == VT_PARAM_SLIDER) ++sliders;
    const bool vertical = sliders >= 5;  // equalizer: a row of vertical sliders
    auto* box = new QWidget(pop);
    QBoxLayout* bl = vertical ? static_cast<QBoxLayout*>(new QHBoxLayout(box)) : new QVBoxLayout(box);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(vertical ? 6 : 8);
    std::vector<std::pair<std::string, float>> defaults;
    for (const auto& q : x->params) {
        if (!(q.flags & VT_PARAM_MAIN_WINDOW)) continue;
        defaults.push_back({q.key, q.def});
        const std::string pk = q.key;
        const bool restart = q.flags & VT_PARAM_RESTART;
        auto* ed = paramEditor(q, box, [this, pk, restart](float v) {
            pl::set_param_value(pk, v);
            emit changed(restart);
        }, vertical);
        if (!vertical) ed->setMinimumWidth(320);
        bl->addWidget(ed);
    }
    l->addWidget(box);
    auto* row = new QHBoxLayout;
    auto* hintL = new QLabel(T("plugins.popup.restart_hint"), pop);
    hintL->setObjectName(QStringLiteral("dim"));
    row->addWidget(hintL, 1);
    auto* reset = new QPushButton(T("plugins.popup.reset"), pop);
    connect(reset, &QPushButton::clicked, pop, [this, pop, defaults] {
        for (const auto& [k, v] : defaults) pl::set_param_value(k, v);
        emit changed(true);
        pop->close();
    });
    row->addWidget(reset);
    l->addLayout(row);
    connect(pop, &QObject::destroyed, this, [this] { rebuild(); });
    pop->adjustSize();
    QPoint at = anchor->mapToGlobal(QPoint(anchor->width() / 2 - pop->width() / 2, -pop->height() - 6));
    if (at.y() < 0) at = anchor->mapToGlobal(QPoint(0, anchor->height() + 6));
    pop->move(at);
    pop->show();
}
