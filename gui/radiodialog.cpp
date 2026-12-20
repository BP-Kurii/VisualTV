// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "radiodialog.hpp"
#include "i18n_qt.hpp"

#include "media.hpp"
#include "widgets.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QSettings>
#include <QTreeWidget>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace {
// community mirrors of the radio-browser.info API, tried one after the other
const char* const kServers[] = {"https://de1.api.radio-browser.info", "https://de2.api.radio-browser.info",
                                "https://all.api.radio-browser.info"};
constexpr int kNumServers = int(sizeof kServers / sizeof kServers[0]);
constexpr int kUrlRole = Qt::UserRole + 1;

QTreeWidget* stationList(QWidget* parent) {
    auto* t = new QTreeWidget(parent);
    t->setHeaderLabels({T("radio.col.station"), T("radio.col.country"), T("radio.col.format"), T("radio.col.genre")});
    t->setRootIsDecorated(false);
    t->setUniformRowHeights(true);
    t->setAlternatingRowColors(true);
    t->header()->setStretchLastSection(true);
    t->setColumnWidth(0, 300);
    t->setColumnWidth(1, 70);
    t->setColumnWidth(2, 100);
    return t;
}

QTreeWidgetItem* stationItem(const QString& name, const QString& url, const QString& country, const QString& format,
                             const QString& tags) {
    auto* it = new QTreeWidgetItem({name, country, format, tags});
    it->setData(0, kUrlRole, url);
    it->setToolTip(0, url);
    return it;
}
}  // namespace

RadioDialog::RadioDialog(QWidget* parent) : QDialog(parent), net_(new QNetworkAccessManager(this)) {
    setWindowTitle(T("radio.window_title"));
    resize(860, 680);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* bg = new Backdrop(this);
    outer->addWidget(bg);
    auto* root = new QVBoxLayout(bg);
    root->setContentsMargins(20, 16, 20, 16);
    root->setSpacing(10);

    auto* panel = new QFrame(bg);
    panel->setObjectName(QStringLiteral("panel"));
    auto* pl = new QVBoxLayout(panel);
    pl->setContentsMargins(16, 14, 16, 14);
    root->addWidget(panel, 1);

    auto* favTitle = new QLabel(T("radio.section.favorites"), panel);
    favTitle->setObjectName(QStringLiteral("sectionTitle"));
    pl->addWidget(favTitle);
    favs_ = stationList(panel);
    favs_->setMaximumHeight(170);
    pl->addWidget(favs_);

    auto* searchTitle = new QLabel(T("radio.section.search"), panel);
    searchTitle->setObjectName(QStringLiteral("sectionTitle"));
    pl->addWidget(searchTitle);
    auto* row = new QHBoxLayout;
    query_ = new QLineEdit(panel);
    query_->setPlaceholderText(T("radio.search_placeholder"));
    query_->setClearButtonEnabled(true);
    auto* go = new QPushButton(T("radio.btn.search"), panel);
    row->addWidget(query_, 1);
    row->addWidget(go);
    pl->addLayout(row);
    results_ = stationList(panel);
    pl->addWidget(results_, 1);
    status_ = new QLabel(panel);
    status_->setObjectName(QStringLiteral("dim"));
    status_->setWordWrap(true);
    pl->addWidget(status_);

    auto* buttons = new QHBoxLayout;
    auto* own = new QPushButton(T("radio.btn.own_url"), bg);
    auto* fav = new QPushButton(T("radio.btn.favorite"), bg);
    auto* add = new QPushButton(T("radio.btn.add"), bg);
    auto* play = new QPushButton(T("radio.btn.play"), bg);
    auto* close = new QPushButton(T("radio.btn.close"), bg);
    play->setDefault(true);
    buttons->addWidget(own);
    buttons->addWidget(fav);
    buttons->addStretch();
    buttons->addWidget(add);
    buttons->addWidget(play);
    buttons->addWidget(close);
    root->addLayout(buttons);

    auto emitPlay = [this] {
        QString e = currentEntry();
        if (!e.isEmpty()) emit playEntry(e);
    };
    connect(go, &QPushButton::clicked, this, [this] { search(query_->text()); });
    connect(query_, &QLineEdit::returnPressed, this, [this] { search(query_->text()); });
    connect(play, &QPushButton::clicked, this, emitPlay);
    connect(add, &QPushButton::clicked, this, [this] {
        QString e = currentEntry();
        if (!e.isEmpty()) emit addEntry(e);
    });
    connect(fav, &QPushButton::clicked, this, &RadioDialog::toggleFavourite);
    connect(own, &QPushButton::clicked, this, &RadioDialog::addOwnUrl);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    for (auto* t : {favs_, results_}) {
        connect(t, &QTreeWidget::itemDoubleClicked, this, emitPlay);
        connect(t, &QTreeWidget::currentItemChanged, this, [this, t](QTreeWidgetItem* cur) {
            if (cur) lastFocus_ = t;
        });
    }

    loadFavourites();
    search(QString());
}

QString RadioDialog::currentEntry() const {
    QTreeWidget* t = lastFocus_ ? lastFocus_ : (favs_->currentItem() ? favs_ : results_);
    auto* it = t->currentItem();
    if (!it) return {};
    return QString::fromStdString(
        visualtv::make_live_entry(it->data(0, kUrlRole).toString().toStdString(), it->text(0).toStdString()));
}

void RadioDialog::search(const QString& q) {
    QUrlQuery qq;
    qq.addQueryItem(QStringLiteral("limit"), QStringLiteral("150"));
    qq.addQueryItem(QStringLiteral("hidebroken"), QStringLiteral("true"));
    qq.addQueryItem(QStringLiteral("order"), QStringLiteral("clickcount"));
    qq.addQueryItem(QStringLiteral("reverse"), QStringLiteral("true"));
    if (q.trimmed().isEmpty()) qq.addQueryItem(QStringLiteral("countrycode"), QStringLiteral("DE"));
    else qq.addQueryItem(QStringLiteral("name"), q.trimmed());
    status_->setText(T("radio.status.searching"));
    ++gen_;
    request(QStringLiteral("/json/stations/search?") + qq.toString(QUrl::FullyEncoded), 0);
}

void RadioDialog::request(const QString& pathAndQuery, int server) {
    QNetworkRequest req(QUrl(QString::fromLatin1(kServers[server]) + pathAndQuery));
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("VisualTV/1.0"));
    req.setTransferTimeout(8000);
    auto* reply = net_->get(req);
    const int gen = gen_;
    connect(reply, &QNetworkReply::finished, this, [this, reply, pathAndQuery, server, gen] {
        reply->deleteLater();
        if (gen != gen_) return;  // a newer search is running
        if (reply->error() != QNetworkReply::NoError) {
            if (server + 1 < kNumServers) return request(pathAndQuery, server + 1);
            status_->setText(T("radio.status.unreachable").arg(reply->errorString()));
            return;
        }
        const QJsonArray arr = QJsonDocument::fromJson(reply->readAll()).array();
        results_->clear();
        for (const auto& v : arr) {
            QJsonObject o = v.toObject();
            QString url = o.value("url_resolved").toString();
            if (url.isEmpty()) url = o.value("url").toString();
            if (!url.startsWith(QLatin1String("http"))) continue;
            QString fmt = o.value("codec").toString();
            int kbps = o.value("bitrate").toInt();
            if (kbps > 0) fmt += QStringLiteral(" %1k").arg(kbps);
            QString tags = o.value("tags").toString().section(',', 0, 2).replace(',', QStringLiteral(", "));
            results_->addTopLevelItem(
                stationItem(o.value("name").toString().trimmed(), url, o.value("countrycode").toString(), fmt, tags));
        }
        status_->setText(arr.isEmpty() ? T("radio.status.none")
                                       : T("radio.status.found")
                                             .arg(results_->topLevelItemCount()));
    });
}

void RadioDialog::loadFavourites() {
    favs_->clear();
    for (const QString& e : QSettings().value("radio/favorites").toStringList()) {
        const std::string s = e.toStdString();
        favs_->addTopLevelItem(stationItem(QString::fromStdString(visualtv::display_name(s)),
                                           QString::fromStdString(visualtv::live_url(s)), {}, {}, {}));
    }
}

void RadioDialog::saveFavourites() {
    QStringList list;
    for (int i = 0; i < favs_->topLevelItemCount(); ++i) {
        auto* it = favs_->topLevelItem(i);
        list << QString::fromStdString(
            visualtv::make_live_entry(it->data(0, kUrlRole).toString().toStdString(), it->text(0).toStdString()));
    }
    QSettings().setValue("radio/favorites", list);
}

bool RadioDialog::isFavourite(const QString& url) const {
    for (int i = 0; i < favs_->topLevelItemCount(); ++i)
        if (favs_->topLevelItem(i)->data(0, kUrlRole).toString() == url) return true;
    return false;
}

void RadioDialog::toggleFavourite() {
    QTreeWidget* t = lastFocus_ ? lastFocus_ : results_;
    auto* it = t->currentItem();
    if (!it) return;
    const QString url = it->data(0, kUrlRole).toString();
    if (isFavourite(url)) {
        for (int i = favs_->topLevelItemCount() - 1; i >= 0; --i)
            if (favs_->topLevelItem(i)->data(0, kUrlRole).toString() == url) delete favs_->takeTopLevelItem(i);
        lastFocus_ = results_;
        status_->setText(T("radio.status.fav_removed").arg(it->text(0)));
    } else {
        favs_->addTopLevelItem(stationItem(it->text(0), url, it->text(1), it->text(2), it->text(3)));
        status_->setText(T("radio.status.fav_added").arg(it->text(0)));
    }
    saveFavourites();
}

void RadioDialog::addOwnUrl() {
    bool ok = false;
    QString url = QInputDialog::getText(this, T("radio.own.title"),
                                        T("radio.own.address"), QLineEdit::Normal, {}, &ok)
                      .trimmed();
    if (!ok || url.isEmpty()) return;
    if (!visualtv::is_live_source(url.toStdString())) {
        status_->setText(T("radio.own.not_http"));
        return;
    }
    QString name = QInputDialog::getText(this, T("radio.own.title"), T("radio.own.name"),
                                         QLineEdit::Normal, QUrl(url).host(), &ok)
                       .trimmed();
    if (!ok) return;
    favs_->addTopLevelItem(stationItem(name.isEmpty() ? QUrl(url).host() : name, url, {}, {}, {}));
    saveFavourites();
    status_->setText(T("radio.status.fav_added").arg(name));
}
