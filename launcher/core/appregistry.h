#pragma once

#include "appmanifest.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QTimer>
#include <QVector>

class QFileSystemWatcher;

// 扫描 <appsDir>/*/manifest.json，作为桌面的应用列表模型。
// 非法 manifest、id 与目录名不一致、arch 不符、系统版本不足、可执行文件缺失的应用被忽略并记录日志。
class AppRegistry : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Role { AppIdRole = Qt::UserRole + 1, NameRole, IconUrlRole, VersionRole, DescriptionRole };

    struct Entry
    {
        AppManifest manifest;
        QString dir;  // 应用目录绝对路径
    };

    AppRegistry(const QString &appsDir, const QString &arch, int systemVersion, QObject *parent = nullptr);

    // 监视 appsDir，目录变化后自动重新扫描（去抖）。
    void setWatchEnabled(bool enabled);

    void rescan();
    const Entry *find(const QString &appId) const;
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
    QVector<Entry> m_entries;
    QStringList m_lastErrors;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer m_rescanTimer;
};
