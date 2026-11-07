// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
#include <QDialog>

class QLineEdit;
class QLabel;
class QNetworkAccessManager;
class QTreeWidget;
class QTreeWidgetItem;

// Internet radio: station search (radio-browser.info), favourites, own stream URLs.
// Entries are playlist entries ("<url>#lgname=<name>").
class RadioDialog : public QDialog {
    Q_OBJECT
public:
    explicit RadioDialog(QWidget* parent = nullptr);

signals:
    void playEntry(const QString& entry);
    void addEntry(const QString& entry);

private:
    void search(const QString& query);
    void request(const QString& pathAndQuery, int server);
    void loadFavourites();
    void saveFavourites();
    void toggleFavourite();
    void addOwnUrl();
    QString currentEntry() const;
    bool isFavourite(const QString& url) const;

    QNetworkAccessManager* net_;
    QLineEdit* query_;
    QTreeWidget* results_;
    QTreeWidget* favs_;
    QLabel* status_;
    QTreeWidget* lastFocus_ = nullptr;
    int gen_ = 0;
};
