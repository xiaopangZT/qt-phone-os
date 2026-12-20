#pragma once

#include "phoneconfig.h"
#include "processlauncher.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

class QTimer;

class AppRegistry;

// 应用生命周期：启动进程、把合成器报告的窗口与进程关联、维护前台应用。
//
// 窗口事件由合成器（QML）通过 windowCreated() 注入；窗口对象销毁时自动解除关联。
// 测试中可直接调用 windowCreated() 并传入任意 QObject。
class AppLifecycle : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString foregroundAppId READ foregroundAppId NOTIFY foregroundChanged)
    Q_PROPERTY(QObject *foregroundWindow READ foregroundWindow NOTIFY foregroundChanged)
    // 运行中的应用，最近使用的在前（多任务卡片的数据源）；正在停止的不列出。
    Q_PROPERTY(QStringList runningApps READ runningApps NOTIFY runningAppsChanged)
    // appId → 窗口（windowCreated() 传入的对象），只含已出窗口的运行中应用。
    // 用属性而不是 Q_INVOKABLE 返回窗口：方法返回的无 parent 对象会被 QML 接管所有权。
    Q_PROPERTY(QVariantMap runningWindows READ runningWindows NOTIFY runningAppsChanged)

public:
    // 启动器环境中以此为前缀的变量会去掉前缀后传给应用（如 PHONE_APPENV_QT_QUICK_BACKEND=software）。
    static constexpr const char *AppEnvPrefix = "PHONE_APPENV_";

    AppLifecycle(const PhoneConfig &config, AppRegistry *registry, ProcessLauncher *launcher,
                 const QString &waylandSocket, QObject *parent = nullptr);

    // 应用环境的基础（默认是启动器自身的环境）。
    void setBaseEnvironment(const QProcessEnvironment &env) { m_baseEnv = env; }

    QString foregroundAppId() const { return m_foreground; }
    QObject *foregroundWindow() const;
    bool isRunning(const QString &appId) const { return m_running.contains(appId); }
    qint64 pidOf(const QString &appId) const;
    QStringList runningApps() const;
    // 应用的窗口（windowCreated() 传入的对象）；未运行或还没出窗口时为 null。
    QObject *windowOf(const QString &appId) const;
    QVariantMap runningWindows() const;

    // 已注册应用的启动描述（程序、工作目录、环境）；未知应用返回空 program。
    LaunchSpec launchSpecFor(const QString &appId) const;

    // 已在运行：有窗口则切到前台；否则启动进程，出窗口后切到前台。
    // startupTimeoutMs 内没出窗口：发 launchFailed(appId, "timeout")，再按 stop() 停掉进程。
    // 停止过程中、或被 setLaunchBlocked 锁住时返回 false。
    Q_INVOKABLE bool launch(const QString &appId);
    Q_INVOKABLE void goHome();

    // 停止应用：有窗口先发 closeRequested（由合成器发 xdg close），closeTimeoutMs 后 SIGTERM，
    // 再 termTimeoutMs 后 SIGKILL；进程退出后发 appStopped。未运行时也会（异步）发 appStopped。
    Q_INVOKABLE void stop(const QString &appId);
    bool isStopping(const QString &appId) const { return m_stopping.contains(appId); }

    // 锁住后 launch() 拒绝启动该应用（安装、更新、卸载期间用）。
    void setLaunchBlocked(const QString &appId, bool blocked);

    // 合成器报告 pid 对应的客户端创建了顶层窗口。
    Q_INVOKABLE void windowCreated(qint64 pid, QObject *window);

signals:
    void foregroundChanged();
    void runningAppsChanged();
    void launchFailed(const QString &appId, const QString &reason);
    void appExited(const QString &appId, int exitCode, bool crashed);
    // 异常退出（非零退出码或被信号终止），且不是 Launcher 主动停止的。
    void appCrashed(const QString &appId);
    // 请合成器关闭窗口（xdg_toplevel.close）。window 是 windowCreated() 传入的对象。
    void closeRequested(QObject *window);
    void appStopped(const QString &appId);

private:
    struct Running
    {
        qint64 pid = -1;
        QPointer<QObject> window;
    };

    QString appIdForPid(qint64 pid) const;
    void setForeground(const QString &appId);
    void touch(const QString &appId);
    void enforceBackgroundLimit();
    void cancelStartupTimer(const QString &appId);
    void onStartupTimeout(const QString &appId);
    void onProcessFinished(qint64 pid, int exitCode, bool crashed);
    void onWindowDestroyed(QObject *window);

    PhoneConfig m_config;
    AppRegistry *m_registry;
    ProcessLauncher *m_launcher;
    QString m_waylandSocket;
    QProcessEnvironment m_baseEnv;
    QHash<QString, Running> m_running;
    QHash<QString, QTimer *> m_stopping;
    QSet<QString> m_blocked;
    QHash<QString, QTimer *> m_startTimers;  // 启动后等窗口；超时判定启动失败
    QSet<QString> m_unkillable;  // SIGKILL 后仍不退出、已放弃等待的应用：不再参与后台淘汰
    QString m_foreground;
    QStringList m_recent;  // 最近使用的在前
};
