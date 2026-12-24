#pragma once

#include <QMap>
#include <QString>

// 开机时要恢复的硬件设置，写成 key=value。读取方是 deploy/S20phone-restore（shell 脚本）。
class BootRestore
{
public:
    explicit BootRestore(const QString &dataDir);
    void set(const QString &key, const QString &value);  // 有变化才写盘
    QString value(const QString &key) const { return m_values.value(key); }

private:
    QString m_path;
    QMap<QString, QString> m_values;
};
