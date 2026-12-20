#pragma once

#include <QString>
#include <QVector>

#include <optional>

// .tpk（tar.gz）里每个条目的原始信息，直接从 tar 头读出。
//
// 不用 `tar -tzf` 的输出做安全检查：busybox tar 列出时会去掉开头的 "/" 和 "../"，
// 硬链接也显示成普通文件，恶意路径因此看不出来。
struct TarEntry
{
    enum Type { File, Directory, Symlink, Hardlink, Other };

    QString name;        // 原样，不做任何规范化
    Type type = Other;
    QString linkTarget;  // Symlink / Hardlink 的目标
};

// 读取 gzip 压缩的 tar 的目录（支持 ustar、GNU 长文件名、pax 头）。失败返回 nullopt 并写入 error。
std::optional<QVector<TarEntry>> readTarGzIndex(const QString &path, QString *error = nullptr);
