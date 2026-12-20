#pragma once

#include "appmanifest.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

namespace TestUtil {

inline QJsonObject manifestJson(const QString &id, const QString &arch = phoneCurrentArch())
{
    return QJsonObject {
        { "id", id },
        { "name", id.section('.', -1) },
        { "version", "1.0.0" },
        { "versionCode", 1 },
        { "exec", "bin/app" },
        { "icon", "icon.png" },
        { "arch", arch },
        { "minSystemVersion", 1 },
        { "description", "test" },
    };
}

inline void writeFile(const QString &path, const QByteArray &content, bool executable = false)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        qFatal("cannot write %s", qPrintable(path));
    f.write(content);
    f.close();
    if (executable)
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser);
}

// 在 appsDir/<dirName> 下放一个应用：manifest + 可执行文件 + 图标。
inline void installApp(const QString &appsDir, const QString &dirName, const QJsonObject &manifest,
                       bool withExec = true)
{
    const QString dir = QDir(appsDir).filePath(dirName);
    writeFile(dir + "/manifest.json", QJsonDocument(manifest).toJson());
    if (withExec)
        writeFile(dir + "/" + manifest.value("exec").toString("bin/app"), "#!/bin/sh\n", true);
    writeFile(dir + "/icon.png", "png");
}

} // namespace TestUtil
