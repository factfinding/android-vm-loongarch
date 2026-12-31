// SPDX-License-Identifier: GPL-3.0-or-later
#include "translation.h"

#include <QCollator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <algorithm>

#include "agentclient.h"
#include "appsmodel.h"

namespace avm {

namespace {

constexpr int kTimeoutMs = 100000;  // the service in Android waits 90 s for berberis_aot

// The names in options and the properties that Berberis reads
const std::pair<const char*, const char*> kOptions[] = {
    {"fz", "berberis.fz_ignore."}, {"nan", "berberis.fast_nan."}, {"estimate", "berberis.fast_estimate."}};

bool isOptionValue(const QString& v) {
    return v.isEmpty() || v == QStringLiteral("0") || v == QStringLiteral("1");
}

qint64 number(const QJsonValue& v) { return qint64(v.toDouble()); }

}  // namespace

const QStringList& TranslationApps::keys() {
    static const QStringList k{"packageName",  "label",  "iconSource", "policy",   "compile",
                               "published", "jobs",   "queued",     "failed",   "aotBytes",
                               "cacheBytes", "compiling", "fz",      "nan",      "estimate"};
    return k;
}

QVariant TranslationApps::data(const QModelIndex& index, int role) const {
    const int key = role - Qt::UserRole - 1;
    if (!index.isValid() || index.row() >= rows_.size() || key < 0 || key >= keys().size()) return {};
    return rows_[index.row()].value(keys()[key]);
}

QHash<int, QByteArray> TranslationApps::roleNames() const {
    QHash<int, QByteArray> r;
    for (int i = 0; i < keys().size(); ++i) r[Qt::UserRole + 1 + i] = keys()[i].toUtf8();
    return r;
}

void TranslationApps::setRows(const QList<QVariantMap>& rows) {
    bool same = rows.size() == rows_.size();
    for (int i = 0; same && i < rows.size(); ++i) same = rows[i]["packageName"] == rows_[i]["packageName"];
    if (!same) {
        beginResetModel();
        rows_ = rows;
        endResetModel();
        emit countChanged();
        return;
    }
    for (int i = 0; i < rows.size(); ++i) {
        if (rows[i] == rows_[i]) continue;
        rows_[i] = rows[i];
        emit dataChanged(index(i), index(i));
    }
}

Translation::Translation(AgentClient* agent, AppsModel* apps, const QString& file, QObject* parent)
    : QObject(parent), agent_(agent), apps_(apps), file_(file) {
    if (QFile f(file_); f.open(QIODevice::ReadOnly)) {
        const QJsonObject saved = QJsonDocument::fromJson(f.readAll()).object()["apps"].toObject();
        for (auto i = saved.begin(); i != saved.end(); ++i) {
            if (!AppsModel::isPackageName(i.key())) continue;
            QJsonObject o;
            for (const auto& [name, property] : kOptions) {
                const QString v = i.value()[QLatin1String(name)].toString();
                if (!v.isEmpty() && isOptionValue(v)) o[QLatin1String(name)] = v;
            }
            if (!o.isEmpty()) options_[i.key()] = o;
        }
    }
    connect(apps_, &AppsModel::countChanged, this, &Translation::rebuildList);
    connect(apps_, &AppsModel::dataChanged, this, &Translation::rebuildList);
    rebuildList();
}

QJsonObject Translation::properties(const QJsonObject& options, const QStringList& gone) {
    QJsonObject r;
    const auto add = [&r](const QString& package, const QJsonObject& o) {
        for (const auto& [name, property] : kOptions)
            r[QLatin1String(property) + package.toLower()] = o[QLatin1String(name)].toString();
    };
    for (const QString& package : gone) add(package, {});
    for (auto i = options.begin(); i != options.end(); ++i) add(i.key(), i.value().toObject());
    return r;
}

void Translation::sendOptions() {
    if (options_.isEmpty()) return;
    // An image without the service says so; then nothing can be done.
    agent_->call(QStringLiteral("translation.properties"), {{"properties", properties(options_)}});
}

void Translation::reset() {
    loaded_ = unsupported_ = asking_ = false;
    error_.clear();
    status_ = {};
    setStatus({});
}

void Translation::refresh() {
    if (asking_ || !agent_->isOnline()) return;
    QSet<QString> names;
    for (int i = 0; i < apps_->rowCount(); ++i)
        names.insert(apps_->data(apps_->index(i), AppsModel::PackageRole).toString());
    for (auto i = options_.begin(); i != options_.end(); ++i) names.insert(i.key());
    for (const QJsonValue& a : status_["aot"].toObject()["apps"].toArray()) names.insert(a["package"].toString());
    QJsonArray packages;
    for (const QString& n : std::as_const(names))
        if (AppsModel::isPackageName(n)) packages.append(n);
    asking_ = true;
    agent_->call(
        QStringLiteral("translation.status"), {{"packages", packages}},
        [this](const QJsonValue& result, const QString& error) {
            asking_ = false;
            if (!error.isEmpty()) {
                // The service in an older image does not know the method.
                if (error.contains(QStringLiteral("没有这个功能"))) {
                    unsupported_ = true;
                    loaded_ = true;
                    emit changed();
                }
                return;
            }
            loaded_ = true;
            unsupported_ = false;
            setStatus(result.toObject());
        },
        kTimeoutMs);
}

void Translation::setStatus(const QJsonObject& status) {
    status_ = status;
    const QJsonObject aot = status["aot"].toObject();
    error_ = status["aotError"].toString();
    QVariantMap s;
    s["mode"] = aot["mode"].toString(QStringLiteral("all"));
    s["paused"] = aot["paused"].toBool();
    s["workers"] = aot["workers"].toInt(1);
    s["maxWorkers"] = aot["max_workers"].toInt(4);
    const QJsonObject store = aot["store"].toObject();
    s["storeBytes"] = double(number(store["bytes"]) + number(store["private_bytes"]));
    s["freeBytes"] = double(number(store["free"]));
    const QJsonObject queue = aot["queue"].toObject();
    s["queued"] = queue["priority"].toInt() + queue["jobs"].toInt();
    QVariantList running;
    const auto label = [this](const QString& package) {
        for (int i = 0; i < apps_->rowCount(); ++i) {
            const QModelIndex x = apps_->index(i);
            if (apps_->data(x, AppsModel::PackageRole).toString() == package)
                return apps_->data(x, AppsModel::LabelRole).toString();
        }
        return package;
    };
    const auto names = [&label](const QJsonArray& packages) {
        QStringList r;
        for (const QJsonValue& p : packages) r.append(label(p.toString()));
        return r.join(QStringLiteral("、"));
    };
    for (const QJsonValue& r : aot["running"].toArray()) {
        const QString file = QFileInfo(r["path"].toString()).fileName();
        const QString who = r["system"].toBool() ? QStringLiteral("系统库") : names(r["packages"].toArray());
        running.append(QVariantMap{
            {"text", who.isEmpty() ? file : file + QStringLiteral("（") + who + QStringLiteral("）")},
            {"package", r["packages"].toArray().first().toString()}});
    }
    const QJsonObject own = aot["private_active"].toObject();
    if (!own.isEmpty())
        running.append(QVariantMap{{"text", names(own["packages"].toArray()) + QStringLiteral("自带的库")},
                                   {"package", own["packages"].toArray().first().toString()}});
    s["running"] = running;
    const QJsonObject system = aot["system"].toObject();
    s["system"] = QVariantMap{{"on", system["policy"].toString() != QStringLiteral("off")},
                              {"published", system["published"].toInt()},
                              {"jobs", system["jobs"].toInt()},
                              {"bytes", double(number(system["bytes"]))},
                              {"queued", system["queued"].toInt()},
                              {"failed", system["failed"].toInt()}};
    state_ = s;
    rebuildList();
}

void Translation::rebuildList() {
    struct Row {
        QVariantMap v;
        QString label;
    };
    QHash<QString, Row> rows;
    const auto row = [&rows](const QString& package) -> Row& {
        Row& r = rows[package];
        if (r.v.isEmpty()) {
            r.label = package;
            r.v = {{"packageName", package},  {"label", package}, {"iconSource", QString()},
                   {"policy", "default"}, {"compile", true},  {"published", 0},
                   {"jobs", 0},           {"queued", 0},      {"failed", 0},
                   {"aotBytes", 0.0},     {"cacheBytes", -1.0}, {"compiling", false}};
        }
        return r;
    };
    for (int i = 0; i < apps_->rowCount(); ++i) {
        const QModelIndex x = apps_->index(i);
        if (apps_->data(x, AppsModel::SystemRole).toBool()) continue;
        Row& r = row(apps_->data(x, AppsModel::PackageRole).toString());
        r.label = apps_->data(x, AppsModel::LabelRole).toString();
        r.v["label"] = r.label;
        r.v["iconSource"] = apps_->data(x, AppsModel::IconRole);
    }
    const QJsonObject aot = status_["aot"].toObject();
    for (const QJsonValue& a : aot["apps"].toArray()) {
        const QString package = a["package"].toString();
        if (!AppsModel::isPackageName(package)) continue;  // "uid:N": no package
        Row& r = row(package);
        // A system app that runs ARM code is shown as well, with its name.
        for (int i = 0; i < apps_->rowCount() && r.label == package; ++i) {
            const QModelIndex x = apps_->index(i);
            if (apps_->data(x, AppsModel::PackageRole).toString() != package) continue;
            r.label = apps_->data(x, AppsModel::LabelRole).toString();
            r.v["label"] = r.label;
            r.v["iconSource"] = apps_->data(x, AppsModel::IconRole);
        }
        r.v["policy"] = a["policy"].toString(QStringLiteral("default"));
        r.v["compile"] = a["compile"].toBool(true);
        r.v["published"] = a["published"].toInt();
        r.v["jobs"] = a["jobs"].toInt();
        r.v["queued"] = a["queued"].toInt();
        r.v["failed"] = a["failed"].toInt();
        r.v["aotBytes"] = double(number(a["bytes"]) + number(a["private_bytes"]));
    }
    for (const QVariant& running : state_["running"].toList()) {
        const QString package = running.toMap()["package"].toString();
        if (rows.contains(package)) rows[package].v["compiling"] = true;
    }
    for (auto i = options_.begin(); i != options_.end(); ++i) row(i.key());
    const QJsonObject caches = status_["cache"].toObject();
    QList<Row> list;
    for (auto i = rows.begin(); i != rows.end(); ++i) {
        Row r = i.value();
        if (caches.contains(i.key())) r.v["cacheBytes"] = double(number(caches[i.key()]));
        const QJsonObject o = options_[i.key()].toObject();
        for (const auto& [name, property] : kOptions)
            r.v[QLatin1String(name)] = o[QLatin1String(name)].toString();
        list.append(r);
    }
    QCollator collator;
    collator.setNumericMode(true);
    std::sort(list.begin(), list.end(), [&collator](const Row& a, const Row& b) {
        return collator.compare(a.label, b.label) < 0;
    });
    QList<QVariantMap> values;
    for (const Row& r : std::as_const(list)) values.append(r.v);
    appList_.setRows(values);
    emit changed();
}

void Translation::done(bool busy) {
    busy_ += busy ? 1 : -1;
    emit busyChanged();
}

void Translation::command(const QStringList& words) {
    if (words.isEmpty() || !agent_->isOnline()) return;
    done(true);
    agent_->call(
        QStringLiteral("translation.control"), {{"words", QJsonArray::fromStringList(words)}},
        [this, words](const QJsonValue& result, const QString& error) {
            done(false);
            if (!error.isEmpty()) {
                emit message(QStringLiteral("没有做成：") + error, true);
            } else if (words.first() == QStringLiteral("clear")) {
                const double mb = (number(result["bytes"]) + number(result["private_bytes"])) / 1048576.0;
                emit message(QStringLiteral("提前编译的代码已清空，空出 %1 MB").arg(mb, 0, 'f', 1), false);
            } else if (words.first() == QStringLiteral("rebuild")) {
                emit message(QStringLiteral("已经排队，稍后在后台重新编译"), false);
            }
            refresh();
        },
        kTimeoutMs);
}

void Translation::clearCache(const QString& package) {
    if (!AppsModel::isPackageName(package) || !agent_->isOnline()) return;
    done(true);
    agent_->call(
        QStringLiteral("translation.clearCache"), {{"package", package}},
        [this](const QJsonValue&, const QString& error) {
            done(false);
            if (error.isEmpty())
                emit message(QStringLiteral("缓存已清空"), false);
            else
                emit message(QStringLiteral("缓存没有清空：") + error, true);
            refresh();
        },
        kTimeoutMs);
}

void Translation::compileApps() {
    if (!agent_->isOnline()) return;
    done(true);
    agent_->call(QStringLiteral("translation.dexopt"), {}, [this](const QJsonValue&, const QString& error) {
        done(false);
        if (!error.isEmpty()) emit message(QStringLiteral("没有开始编译：") + error, true);
        refresh();
    });
}

void Translation::setOption(const QString& package, const QString& name, const QString& value) {
    if (!AppsModel::isPackageName(package) || !isOptionValue(value)) return;
    if (std::none_of(std::begin(kOptions), std::end(kOptions),
                     [&name](const auto& o) { return name == QLatin1String(o.first); }))
        return;
    QJsonObject o = options_[package].toObject();
    if (value.isEmpty())
        o.remove(name);
    else
        o[name] = value;
    QStringList gone;
    if (o.isEmpty()) {
        options_.remove(package);
        gone.append(package);
    } else {
        options_[package] = o;
    }
    save();
    rebuildList();
    if (agent_->isOnline())
        agent_->call(QStringLiteral("translation.properties"),
                     {{"properties", properties(o.isEmpty() ? QJsonObject() : QJsonObject{{package, o}}, gone)}},
                     [this](const QJsonValue&, const QString& error) {
                         if (!error.isEmpty())
                             emit message(QStringLiteral("安卓没有收到这个设置：") + error, true);
                     });
}

void Translation::save() {
    QSaveFile f(file_);
    if (!f.open(QIODevice::WriteOnly) ||
        f.write(QJsonDocument(QJsonObject{{"apps", options_}}).toJson()) < 0 || !f.commit())
        emit message(QStringLiteral("翻译设置没有存好：") + f.errorString(), true);
}

}  // namespace avm
