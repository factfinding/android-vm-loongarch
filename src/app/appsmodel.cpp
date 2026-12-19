// SPDX-License-Identifier: GPL-3.0-or-later
#include "appsmodel.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include <algorithm>

#include "agentclient.h"

namespace avm {

namespace {
constexpr int kIconSize = 192;
}

AppsModel::AppsModel(AgentClient* agent, const QString& directory, QObject* parent)
    : QAbstractListModel(parent), agent_(agent), directory_(directory) {
    load();
    connect(agent_, &AgentClient::onlineChanged, this, [this] {
        fetching_ = false;
        if (agent_->isOnline()) refresh();
    });
    connect(agent_, &AgentClient::event, this, [this](const QString& name) {
        if (name == QStringLiteral("apps.changed")) refresh();
    });
}

bool AppsModel::isPackageName(const QString& s) {
    static const QRegularExpression re(QStringLiteral("\\A[A-Za-z][A-Za-z0-9_]*(\\.[A-Za-z0-9_]+)*\\z"));
    return s.size() <= 223 && re.match(s).hasMatch();
}

int AppsModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : count(); }

QVariant AppsModel::data(const QModelIndex& index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid)) return {};
    const App& a = apps_[index.row()];
    switch (role) {
        case PackageRole:
            return a.package;
        case Qt::DisplayRole:
        case LabelRole:
            return a.label;
        case VersionRole:
            return a.version;
        case SystemRole:
            return a.system;
        case IconRole: {
            if (!a.icon) return QString();
            QUrl u = QUrl::fromLocalFile(iconFile(a.package));
            u.setFragment(QString::number(a.icon));  // a new address, so that a new picture is loaded
            return u.toString();
        }
        default:
            return {};
    }
}

QHash<int, QByteArray> AppsModel::roleNames() const {
    return {{PackageRole, "packageName"},
            {LabelRole, "label"},
            {VersionRole, "version"},
            {SystemRole, "system"},
            {IconRole, "iconSource"}};
}

QString AppsModel::iconFile(const QString& package) const {
    return directory_ + QStringLiteral("/icons/") + package + QStringLiteral(".png");
}

void AppsModel::load() {
    QFile f(directory_ + QStringLiteral("/apps.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonArray list = QJsonDocument::fromJson(f.readAll()).array();
    for (const QJsonValue v : list) {
        App a;
        a.package = v["package"].toString();
        if (!isPackageName(a.package)) continue;
        a.label = v["label"].toString();
        a.version = v["version"].toString();
        a.system = v["system"].toBool();
        a.lastUse = v["lastUse"].toInteger();
        a.icon = QFile::exists(iconFile(a.package)) ? 1 : 0;
        apps_.append(a);
    }
    sort();
}

void AppsModel::save() const {
    QJsonArray list;
    for (const App& a : apps_) {
        list.append(QJsonObject{{"package", a.package},
                                {"label", a.label},
                                {"version", a.version},
                                {"system", a.system},
                                {"lastUse", a.lastUse}});
    }
    QDir().mkpath(directory_);
    QSaveFile f(directory_ + QStringLiteral("/apps.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(list).toJson());
        f.commit();
    }
}

void AppsModel::sort() {
    std::stable_sort(apps_.begin(), apps_.end(), [](const App& a, const App& b) {
        if (a.lastUse != b.lastUse) return a.lastUse > b.lastUse;
        if (a.system != b.system) return b.system;
        return QString::localeAwareCompare(a.label, b.label) < 0;
    });
}

void AppsModel::refresh() {
    agent_->call(QStringLiteral("apps.list"), {}, [this](const QJsonValue& r, const QString& error) {
        if (error.isEmpty() && r.isArray()) setApps(r.toArray());
    });
}

void AppsModel::setApps(const QJsonArray& list) {
    QHash<QString, App> old;
    for (const App& a : std::as_const(apps_)) old.insert(a.package, a);
    beginResetModel();
    apps_.clear();
    iconQueue_.clear();
    for (const QJsonValue v : list) {
        App a;
        a.package = v["package"].toString();
        if (!isPackageName(a.package)) continue;
        a.label = v["label"].toString(a.package).simplified().left(100);
        a.version = v["version"].toString();
        a.system = v["system"].toBool();
        const auto o = old.constFind(a.package);
        const bool same = o != old.constEnd() && o->version == a.version;
        if (o != old.constEnd()) {
            a.lastUse = o->lastUse;
            a.icon = o->icon;
        }
        if (!same || !a.icon) iconQueue_ << a.package;
        apps_.append(a);
        old.remove(a.package);
    }
    sort();
    endResetModel();
    emit countChanged();
    for (auto gone = old.keyBegin(); gone != old.keyEnd(); ++gone) QFile::remove(iconFile(*gone));
    save();
    fetchIcons();
}

void AppsModel::fetchIcons() {
    if (fetching_ || iconQueue_.isEmpty() || !agent_->isOnline()) return;
    fetching_ = true;
    const QString package = iconQueue_.takeFirst();
    agent_->call(QStringLiteral("apps.icon"), {{"package", package}, {"size", kIconSize}},
                 [this, package](const QJsonValue& r, const QString&) {
                     fetching_ = false;
                     const QImage icon =
                         QImage::fromData(QByteArray::fromBase64(r["png"].toString().toLatin1()), "PNG");
                     QDir().mkpath(directory_ + QStringLiteral("/icons"));
                     if (!icon.isNull() && icon.save(iconFile(package))) {
                         for (int i = 0; i < count(); i++) {
                             if (apps_[i].package != package) continue;
                             apps_[i].icon++;
                             emit dataChanged(index(i), index(i), {IconRole});
                         }
                     }
                     fetchIcons();
                 });
}

void AppsModel::used(const QString& package) {
    const auto a = std::find_if(apps_.begin(), apps_.end(), [&](const App& x) { return x.package == package; });
    if (a == apps_.end()) return;
    beginResetModel();
    a->lastUse = QDateTime::currentSecsSinceEpoch();
    sort();
    endResetModel();
    save();
}

void AppsFilter::setText(const QString& text) {
    const QString t = text.trimmed();
    if (t == text_) return;
    text_ = t;
    invalidateFilter();
    emit textChanged();
}

bool AppsFilter::filterAcceptsRow(int row, const QModelIndex& parent) const {
    if (text_.isEmpty()) return true;
    const QModelIndex i = sourceModel()->index(row, 0, parent);
    return i.data(AppsModel::LabelRole).toString().contains(text_, Qt::CaseInsensitive) ||
           i.data(AppsModel::PackageRole).toString().contains(text_, Qt::CaseInsensitive);
}

}  // namespace avm
