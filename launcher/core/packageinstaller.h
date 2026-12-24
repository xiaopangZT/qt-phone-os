#pragma once

#include "phoneconfig.h"

#include <QHash>
#include <QObject>
#include <QUrl>

class AppRegistry;
class QNetworkAccessManager;
class InstallJob;

// 要安装的包：通常来自商店列表（服务器 GET /api/v1/apps 的一项）。
struct PackageRef
{
    QString appId;
    int versionCode = 0;
    QUrl downloadUrl;
    QByteArray sha256;  // 小写十六进制
    qint64 size = -1;   // 未知为 -1
};

// 包管理器的安装流程（DESIGN §3、ADR 0003）：
//   下载到 cache/downloads → 校验 SHA256 → 读 tar 头检查路径和链接（见 tarindex.h）→
//   tar -xzf 到 apps/.staging/<id> → 校验 manifest（id、arch、minSystemVersion、versionCode、exec）→
//   把文件内容写进存储（fsync）→ rename 原子替换 apps/<id> → 把改名写进存储 → 刷新注册表。
// 报告成功之后断电，应用也完整。
// 任何一步失败都会清理 staging 和下载文件，旧版本保持不动。不同应用可以同时安装。
class PackageInstaller : public QObject
{
    Q_OBJECT

public:
    PackageInstaller(const PhoneConfig &config, AppRegistry *registry, QNetworkAccessManager *nam,
                     const QString &arch, int systemVersion, QObject *parent = nullptr);
    ~PackageInstaller() override;

    static QString downloadDir(const PhoneConfig &config);
    // ref 本身是否可以安装：合法 id、不是内置应用、有下载地址、sha256 是 64 位十六进制。
    static bool isValidRef(const PackageRef &ref);

    // 开始安装；同一应用已在安装中或 ref 不合法时返回 false，不会发 finished。
    bool install(const PackageRef &ref);
    bool isInstalling(const QString &appId) const { return m_jobs.contains(appId); }

signals:
    void progress(const QString &appId, qint64 received, qint64 total);
    // error 是给用户看的失败原因（中文）。
    void finished(const QString &appId, bool ok, const QString &error);

private:
    friend class InstallJob;
    void jobDone(InstallJob *job, bool ok, const QString &error);

    PhoneConfig m_config;
    AppRegistry *m_registry;
    QNetworkAccessManager *m_nam;
    QString m_arch;
    int m_systemVersion;
    QHash<QString, InstallJob *> m_jobs;
};
