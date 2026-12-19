// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QJsonArray>
#include <QList>
#include <QSortFilterProxyModel>
#include <QtQml/qqmlregistration.h>

namespace avm {

class AgentClient;

// The apps in Android. The list and the icons are kept in a directory, so that they are there before Android is.
class AppsModel : public QAbstractListModel {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role { PackageRole = Qt::UserRole + 1, LabelRole, VersionRole, SystemRole, IconRole };

    AppsModel(AgentClient* agent, const QString& directory, QObject* parent = nullptr);

    int count() const { return int(apps_.size()); }
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    // Asks Android for the list.
    void refresh();
    // Puts the app first: the order is the one of the last use.
    void used(const QString& package);

    // The names come from Android and become file names here.
    static bool isPackageName(const QString& s);

signals:
    void countChanged();

private:
    struct App {
        QString package, label, version;
        bool system = false;
        qint64 lastUse = 0;
        int icon = 0;  // counts the changes of the file; 0: there is none
    };

    void load();
    void save() const;
    void setApps(const QJsonArray& list);
    void sort();
    void fetchIcons();
    QString iconFile(const QString& package) const;

    AgentClient* agent_;
    QString directory_;
    QList<App> apps_;
    QStringList iconQueue_;
    bool fetching_ = false;
};

// The apps with some text in their name
class AppsFilter : public QSortFilterProxyModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)

public:
    explicit AppsFilter(QObject* parent = nullptr) : QSortFilterProxyModel(parent) {}
    QString text() const { return text_; }
    void setText(const QString& text);

signals:
    void textChanged();

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;

private:
    QString text_;
};

}  // namespace avm
