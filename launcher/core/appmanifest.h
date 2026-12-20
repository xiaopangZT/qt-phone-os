#pragma once

#include <QString>

#include <optional>

// 应用包内 manifest.json 的内容（见 docs/DESIGN.md §4.2）。
struct AppManifest
{
    QString id;
    QString name;
    QString version;
    int versionCode = 0;
    QString exec;            // 相对应用目录的可执行文件路径
    QString icon;            // 相对应用目录的图标路径，可为空
    QString arch;            // aarch64 | x86_64
    int minSystemVersion = 1;
    QString description;

    // 解析并校验；失败返回 nullopt 并写入 error。
    static std::optional<AppManifest> fromJson(const QByteArray &json, QString *error = nullptr);

    static bool isValidId(const QString &id);
    // 非空、相对、不含 ".." 的路径。
    static bool isSafeRelativePath(const QString &path);
};

// 当前构建目标的架构名，与 manifest.arch 比较。
QString phoneCurrentArch();
