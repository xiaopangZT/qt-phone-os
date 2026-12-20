#pragma once

#include "appmanifest.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QVector>

class QFileSystemWatcher;

// 扫描 <appsDir>/*/manifest.json，作为桌面的应用列表模型。
// 非法 manifest、id 与目录名不一致、arch 不符、系统版本不足、可执行文件缺失的应用被忽略并记录日志。
// 内置应用（如商店）用 addBuiltin() 注入，排在列表最前，不对应进程、不可卸载；
// 安装目录里占用内置 id 的应用会被忽略。find() 只查已安装的应用。
class AppRegistry : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    // 全部应用 id，按列表顺序（内置在前）；每次扫描后更新。
    Q_PROPERTY(QStringList appIds READ appIds NOTIFY scanned)

public:
    enum Role { AppIdRole = Qt::UserRole + 1, NameRole, IconUrlRole, VersionRole, DescriptionRole, BuiltinRole };

    static constexpr const char *StoreAppId = "system.store";

    struct Entry
    {
        AppManifest manifest;
        QString dir;  // 应用目录绝对路径
    };

    AppRegistry(const QString &appsDir, const QString &arch, int systemVersion, QObject *parent = nullptr);

    // 监视 appsDir，目录变化后自动重新扫描（去抖）。
    void setWatchEnabled(bool enabled);

    void addBuiltin(const QString &appId, const QString &name, const QUrl &iconUrl);
    Q_INVOKABLE bool isBuiltin(const QString &appId) const;
    // 按 appId 取一行的全部角色（键为 roleNames），找不到时返回空表。
    Q_INVOKABLE QVariantMap get(const QString &appId) const;

    void rescan();
    const Entry *find(const QString &appId) const;
    QStringList appIds() const;
    QStringList lastScanErrors() const { return m_lastErrors; }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();
    void scanned();

private:
    void updateWatchedPaths();

    QString m_appsDir;
    QString m_arch;
    int m_systemVersion;
    struct Builtin
    {
        QString id;
        QString name;
        QUrl iconUrl;
    };

    QVector<Builtin> m_builtins;
    QVector<Entry> m_entries;
    QStringList m_lastErrors;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer m_rescanTimer;
};
