#include "appregistry.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QLoggingCategory>
#include <QUrl>

#include <algorithm>

Q_LOGGING_CATEGORY(lcRegistry, "phone.registry")

AppRegistry::AppRegistry(const QString &appsDir, const QString &arch, int systemVersion, QObject *parent)
    : QAbstractListModel(parent)
    , m_appsDir(appsDir)
    , m_arch(arch)
    , m_systemVersion(systemVersion)
{
    m_rescanTimer.setSingleShot(true);
    m_rescanTimer.setInterval(300);
    connect(&m_rescanTimer, &QTimer::timeout, this, &AppRegistry::rescan);
}

void AppRegistry::setWatchEnabled(bool enabled)
{
    if (enabled == (m_watcher != nullptr))
        return;
    if (!enabled) {
        delete m_watcher;
        m_watcher = nullptr;
        return;
    }
    m_watcher = new QFileSystemWatcher(this);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, &m_rescanTimer, qOverload<>(&QTimer::start));
    connect(m_watcher, &QFileSystemWatcher::fileChanged, &m_rescanTimer, qOverload<>(&QTimer::start));
    updateWatchedPaths();
}

void AppRegistry::updateWatchedPaths()
{
    if (!m_watcher)
        return;
    const QStringList old = m_watcher->directories() + m_watcher->files();
    if (!old.isEmpty())
        m_watcher->removePaths(old);
    QStringList paths { m_appsDir };
    const QDir apps(m_appsDir);
    for (const QString &name : apps.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        paths << apps.filePath(name);
        const QString manifest = apps.filePath(name + QStringLiteral("/manifest.json"));
        if (QFileInfo::exists(manifest))
            paths << manifest;
    }
    m_watcher->addPaths(paths);
}

void AppRegistry::rescan()
{
    QVector<Entry> entries;
    QStringList errors;
    auto reject = [&errors](const QString &dirName, const QString &why) {
        const QString msg = QStringLiteral("%1: %2").arg(dirName, why);
        qCWarning(lcRegistry).noquote() << "ignoring app" << msg;
        errors << msg;
    };

    const QDir apps(m_appsDir);
    // 隐藏目录（如 .staging）被 entryList 默认排除。
    for (const QString &dirName : apps.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString dir = apps.absoluteFilePath(dirName);
        QFile f(QDir(dir).filePath(QStringLiteral("manifest.json")));
        if (!f.open(QIODevice::ReadOnly)) {
            reject(dirName, QStringLiteral("manifest.json not readable"));
            continue;
        }
        QString err;
        const auto manifest = AppManifest::fromJson(f.readAll(), &err);
        if (!manifest) {
            reject(dirName, err);
            continue;
        }
        if (isBuiltin(manifest->id)) {
            reject(dirName, QStringLiteral("id '%1' is reserved for a built-in app").arg(manifest->id));
            continue;
        }
        if (manifest->id != dirName) {
            reject(dirName, QStringLiteral("id '%1' does not match directory name").arg(manifest->id));
            continue;
        }
        if (manifest->arch != m_arch) {
            reject(dirName, QStringLiteral("arch '%1' does not match device arch '%2'").arg(manifest->arch, m_arch));
            continue;
        }
        if (manifest->minSystemVersion > m_systemVersion) {
            reject(dirName, QStringLiteral("requires system version %1, have %2").arg(manifest->minSystemVersion).arg(m_systemVersion));
            continue;
        }
        const QFileInfo exec(QDir(dir).filePath(manifest->exec));
        if (!exec.isFile() || !exec.isExecutable()) {
            reject(dirName, QStringLiteral("exec '%1' missing or not executable").arg(manifest->exec));
            continue;
        }
        entries.push_back({ *manifest, dir });
    }

    std::stable_sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        const int c = QString::localeAwareCompare(a.manifest.name, b.manifest.name);
        return c != 0 ? c < 0 : a.manifest.id < b.manifest.id;
    });

    const int oldCount = rowCount();
    beginResetModel();
    m_entries = std::move(entries);
    m_lastErrors = errors;
    endResetModel();
    updateWatchedPaths();

    qCInfo(lcRegistry) << "scanned" << m_appsDir << ":" << m_entries.size() << "apps," << errors.size() << "ignored";
    if (oldCount != rowCount())
        emit countChanged();
    emit scanned();
}

void AppRegistry::addBuiltin(const QString &appId, const QString &name, const QUrl &iconUrl)
{
    beginInsertRows(QModelIndex(), m_builtins.size(), m_builtins.size());
    m_builtins.push_back({ appId, name, iconUrl });
    endInsertRows();
    emit countChanged();
}

bool AppRegistry::isBuiltin(const QString &appId) const
{
    return std::any_of(m_builtins.begin(), m_builtins.end(), [&](const Builtin &b) { return b.id == appId; });
}

QVariantMap AppRegistry::get(const QString &appId) const
{
    const QHash<int, QByteArray> roles = roleNames();
    for (int row = 0; row < rowCount(); ++row) {
        const QModelIndex idx = index(row);
        if (data(idx, AppIdRole).toString() != appId)
            continue;
        QVariantMap map;
        for (auto it = roles.constBegin(); it != roles.constEnd(); ++it)
            map.insert(QString::fromUtf8(it.value()), data(idx, it.key()));
        return map;
    }
    return {};
}

QStringList AppRegistry::appIds() const
{
    QStringList ids;
    for (int row = 0; row < rowCount(); ++row)
        ids << data(index(row), AppIdRole).toString();
    return ids;
}

const AppRegistry::Entry *AppRegistry::find(const QString &appId) const
{
    for (const Entry &e : m_entries) {
        if (e.manifest.id == appId)
            return &e;
    }
    return nullptr;
}

int AppRegistry::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_builtins.size() + m_entries.size();
}

QVariant AppRegistry::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    if (index.row() < m_builtins.size()) {
        const Builtin &b = m_builtins.at(index.row());
        switch (role) {
        case AppIdRole:
            return b.id;
        case Qt::DisplayRole:
        case NameRole:
            return b.name;
        case IconUrlRole:
            return b.iconUrl;
        case BuiltinRole:
            return true;
        }
        return {};
    }
    const Entry &e = m_entries.at(index.row() - m_builtins.size());
    switch (role) {
    case BuiltinRole:
        return false;
    case AppIdRole:
        return e.manifest.id;
    case Qt::DisplayRole:
    case NameRole:
        return e.manifest.name;
    case IconUrlRole: {
        if (e.manifest.icon.isEmpty())
            return QUrl();
        const QString path = QDir(e.dir).filePath(e.manifest.icon);
        return QFileInfo::exists(path) ? QUrl::fromLocalFile(path) : QUrl();
    }
    case VersionRole:
        return e.manifest.version;
    case DescriptionRole:
        return e.manifest.description;
    }
    return {};
}

QHash<int, QByteArray> AppRegistry::roleNames() const
{
    return {
        { AppIdRole, "appId" },
        { NameRole, "name" },
        { IconUrlRole, "iconUrl" },
        { VersionRole, "version" },
        { DescriptionRole, "description" },
        { BuiltinRole, "builtin" },
    };
}
