#pragma once

#include "tarbuilder.h"
#include "testutil.h"

#include <QCryptographicHash>
#include <QDir>

// 安装相关测试共用的包构造工具。
namespace TestUtil {

inline const QString AppId = QStringLiteral("com.example.demo");

inline QByteArray sha256Hex(const QByteArray &data)
{
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}

inline QByteArray manifestBytes(const QJsonObject &m) { return QJsonDocument(m).toJson(); }

// 一个合法的包：manifest + bin/app + icon.png
inline TarBuilder validPackage(const QJsonObject &manifest = manifestJson(AppId))
{
    TarBuilder t;
    t.file("manifest.json", manifestBytes(manifest))
        .file("icon.png", "png")
        .dir("bin/")
        .file("bin/app", "#!/bin/sh\necho hi\n", 0755);
    return t;
}

inline QStringList entriesIn(const QString &dir)
{
    return QDir(dir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
}

} // namespace TestUtil
