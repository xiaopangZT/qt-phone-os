#pragma once

#include "phoneconfig.h"
#include "rep_phonesystem_source.h"

class AppLifecycle;
class AppRegistry;

// 系统服务（ADR 0004）：应用经 SDK 通过 QtRemoteObjects 调用，Launcher 在 DefaultUrl 上提供。
// callerId 是调用方自报的 appId，第一阶段不校验真实身份。
// requestHome、launchApp 只接受前台应用的调用，免得后台应用抢前台。
class SystemService : public PhoneSystemSimpleSource
{
    Q_OBJECT

public:
    static constexpr const char *DefaultUrl = "local:phone.system";

    SystemService(const PhoneConfig &config, AppRegistry *registry, AppLifecycle *lifecycle,
                  int systemVersion, QObject *parent = nullptr);

    QString requestHome(const QString &callerId) override;
    QString launchApp(const QString &callerId, const QString &appId) override;
    QString showToast(const QString &callerId, const QString &text) override;

    // 商店设置改了服务器地址：同步给应用（serverUrl 对应用是只读属性，生成的 setter 是 protected）
    void setStoreServerUrl(const QUrl &url) { setServerUrl(url.toString()); }

signals:
    // 应用请求回桌面且已生效：界面据此收起商店、多任务等覆盖层。
    void homeRequested();
    // 内置应用（商店）不是进程，由界面打开。
    void builtinOpenRequested(const QString &appId);
    // 由界面弹 Toast；任何应用都可以调用（不要求在前台）。
    void toastRequested(const QString &callerId, const QString &text);

private:
    // 调用方不是前台应用时返回错误原因
    QString checkForeground(const QString &callerId, const char *what) const;

    AppRegistry *m_registry;
    AppLifecycle *m_lifecycle;
};
