#pragma once

#include "packageinstaller.h"

#include <QObject>
#include <QHash>
#include <QSet>

#include <functional>

class AppLifecycle;
class AppRegistry;

// 包管理：安装、更新、卸载的入口。
// 要动的应用正在运行时，先通过 AppLifecycle 停掉它（xdg close → SIGTERM → SIGKILL），
// 操作期间禁止启动该应用。更新复用 PackageInstaller，只替换 apps/<id>，不动 data/<id>；
// 卸载删除 apps/<id> 和 data/<id>。
class PackageManager : public QObject
{
    Q_OBJECT

public:
    PackageManager(const PhoneConfig &config, AppRegistry *registry, AppLifecycle *lifecycle,
                   PackageInstaller *installer, QObject *parent = nullptr);

    // 安装或更新。同一应用有操作进行中、ref 不合法时返回 false，不会发 installFinished。
    bool install(const PackageRef &ref);
    // 卸载已安装的应用；未安装、内置应用、有操作进行中时返回 false。
    Q_INVOKABLE bool uninstall(const QString &appId);
    Q_INVOKABLE bool isBusy(const QString &appId) const { return m_busy.contains(appId); }

signals:
    void busyChanged(const QString &appId, bool busy);
    void progress(const QString &appId, qint64 received, qint64 total);
    void installFinished(const QString &appId, bool ok, const QString &error);
    void uninstallFinished(const QString &appId, bool ok, const QString &error);

private:
    void setBusy(const QString &appId, bool busy);
    // 应用停下来（或本来就没在运行）之后执行 action。
    void afterStopping(const QString &appId, std::function<void()> action);
    // 删除 apps/<id> 和 data/<id> 并刷新注册表；返回空串表示成功。
    QString removeInstalled(const QString &appId);

    PhoneConfig m_config;
    AppRegistry *m_registry;
    AppLifecycle *m_lifecycle;
    PackageInstaller *m_installer;
    QSet<QString> m_busy;
    QHash<QString, std::function<void()>> m_afterStop;
};
