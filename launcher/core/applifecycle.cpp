#include "applifecycle.h"

#include "appregistry.h"

#include <QDir>
#include <QLoggingCategory>
#include <QTimer>

Q_LOGGING_CATEGORY(lcLifecycle, "phone.lifecycle")

namespace {

QString prependPath(const QStringList &front, const QString &existing)
{
    QStringList parts = front;
    if (!existing.isEmpty())
        parts << existing;
    return parts.join(QLatin1Char(':'));
}

} // namespace

AppLifecycle::AppLifecycle(const PhoneConfig &config, AppRegistry *registry, ProcessLauncher *launcher,
                           const QString &waylandSocket, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_registry(registry)
    , m_launcher(launcher)
    , m_waylandSocket(waylandSocket)
    , m_baseEnv(QProcessEnvironment::systemEnvironment())
{
    connect(m_launcher, &ProcessLauncher::processFinished, this, &AppLifecycle::onProcessFinished);
}

QObject *AppLifecycle::foregroundWindow() const
{
    return windowOf(m_foreground);
}

QObject *AppLifecycle::windowOf(const QString &appId) const
{
    const auto it = m_running.constFind(appId);
    return it == m_running.constEnd() ? nullptr : it->window.data();
}

QVariantMap AppLifecycle::runningWindows() const
{
    QVariantMap map;
    for (auto it = m_running.constBegin(); it != m_running.constEnd(); ++it) {
        if (it->window)
            map.insert(it.key(), QVariant::fromValue(it->window.data()));
    }
    return map;
}

QStringList AppLifecycle::runningApps() const
{
    QStringList apps;
    for (const QString &appId : m_recent) {
        if (!m_stopping.contains(appId))
            apps << appId;
    }
    return apps;
}

qint64 AppLifecycle::pidOf(const QString &appId) const
{
    const auto it = m_running.constFind(appId);
    return it == m_running.constEnd() ? -1 : it->pid;
}

LaunchSpec AppLifecycle::launchSpecFor(const QString &appId) const
{
    LaunchSpec spec;
    const AppRegistry::Entry *entry = m_registry->find(appId);
    if (!entry)
        return spec;

    const QString appDir = entry->dir;
    const QString dataDir = QDir(m_config.dataDir()).filePath(appId);

    QProcessEnvironment env;
    QHash<QString, QString> overrides;
    const QString prefix = QString::fromLatin1(AppEnvPrefix);
    for (const QString &key : m_baseEnv.keys()) {
        if (key.startsWith(prefix)) {
            overrides.insert(key.mid(prefix.size()), m_baseEnv.value(key));
            continue;
        }
        // 启动器自身的显示配置不应泄漏给应用。
        if (key.startsWith(QLatin1String("QT_QPA_")) || key == QLatin1String("DISPLAY"))
            continue;
        env.insert(key, m_baseEnv.value(key));
    }

    env.insert(QStringLiteral("WAYLAND_DISPLAY"), m_waylandSocket);
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
    env.insert(QStringLiteral("QT_IM_MODULE"), QStringLiteral("qtvirtualkeyboard"));  // 应用自带软键盘（ADR 0008）
    env.insert(QStringLiteral("PHONE_APP_ID"), appId);
    env.insert(QStringLiteral("PHONE_APP_DIR"), appDir);
    env.insert(QStringLiteral("PHONE_APP_DATA"), dataDir);
    env.insert(QStringLiteral("LD_LIBRARY_PATH"),
               prependPath({ QDir(appDir).filePath(QStringLiteral("lib")), QDir(m_config.root()).filePath(QStringLiteral("lib")) },
                           m_baseEnv.value(QStringLiteral("LD_LIBRARY_PATH"))));
    env.insert(QStringLiteral("QML2_IMPORT_PATH"),
               prependPath({ QDir(m_config.root()).filePath(QStringLiteral("qml")) },
                           m_baseEnv.value(QStringLiteral("QML2_IMPORT_PATH"))));
    for (auto it = overrides.constBegin(); it != overrides.constEnd(); ++it)
        env.insert(it.key(), it.value());

    spec.program = QDir(appDir).filePath(entry->manifest.exec);
    spec.workingDirectory = appDir;
    spec.environment = env;
    spec.logFile = QDir(m_config.logsDir()).filePath(appId + QStringLiteral(".log"));
    return spec;
}

bool AppLifecycle::launch(const QString &appId)
{
    if (m_blocked.contains(appId) || m_stopping.contains(appId)) {
        qCInfo(lcLifecycle) << "launch refused, app is busy:" << appId;
        return false;
    }
    const auto it = m_running.constFind(appId);
    if (it != m_running.constEnd()) {
        if (it->window)
            setForeground(appId);
        // 已启动但窗口未出现：等待窗口，不重复启动。
        return true;
    }

    const LaunchSpec spec = launchSpecFor(appId);
    if (spec.program.isEmpty()) {
        qCWarning(lcLifecycle) << "launch: unknown app" << appId;
        emit launchFailed(appId, QStringLiteral("unknown app"));
        return false;
    }
    QDir().mkpath(spec.environment.value(QStringLiteral("PHONE_APP_DATA")));

    QString error;
    const qint64 pid = m_launcher->start(spec, &error);
    if (pid <= 0) {
        qCWarning(lcLifecycle) << "launch failed:" << appId << error;
        emit launchFailed(appId, error);
        return false;
    }
    qCInfo(lcLifecycle) << "launched" << appId << "pid" << pid;
    m_running.insert(appId, Running { pid, nullptr });
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this, appId] { onStartupTimeout(appId); });
    timer->start(m_config.startupTimeoutMs());
    m_startTimers.insert(appId, timer);
    touch(appId);
    return true;
}

void AppLifecycle::stop(const QString &appId)
{
    if (m_stopping.contains(appId))
        return;
    const auto it = m_running.constFind(appId);
    if (it == m_running.constEnd()) {
        QTimer::singleShot(0, this, [this, appId] { emit appStopped(appId); });
        return;
    }
    const qint64 pid = it->pid;
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    m_stopping.insert(appId, timer);
    emit runningAppsChanged();

    // 逐级升级：close → SIGTERM → SIGKILL。进程退出时 onProcessFinished 会清掉计时器。
    auto giveUp = [this, appId] {
        qCCritical(lcLifecycle) << appId << "still alive after SIGKILL, giving up waiting";
        if (QTimer *t = m_stopping.take(appId))
            t->deleteLater();
        m_unkillable.insert(appId);
        emit runningAppsChanged();  // 仍活着，重新列出
        emit appStopped(appId);
    };
    auto kill = [this, appId, pid, timer, giveUp] {
        qCWarning(lcLifecycle) << appId << "did not exit after SIGTERM, sending SIGKILL";
        m_launcher->kill(pid);
        timer->disconnect();
        connect(timer, &QTimer::timeout, this, giveUp);
        timer->start(m_config.termTimeoutMs());
    };
    auto term = [this, appId, pid, timer, kill] {
        qCInfo(lcLifecycle) << "sending SIGTERM to" << appId;
        m_launcher->terminate(pid);
        timer->disconnect();
        connect(timer, &QTimer::timeout, this, kill);
        timer->start(m_config.termTimeoutMs());
    };
    if (it->window) {
        qCInfo(lcLifecycle) << "asking" << appId << "to close";
        emit closeRequested(it->window);
        connect(timer, &QTimer::timeout, this, term);
        timer->start(m_config.closeTimeoutMs());
    } else {
        term();
    }
}

void AppLifecycle::setLaunchBlocked(const QString &appId, bool blocked)
{
    if (blocked)
        m_blocked.insert(appId);
    else
        m_blocked.remove(appId);
}

void AppLifecycle::goHome()
{
    setForeground(QString());
}

void AppLifecycle::windowCreated(qint64 pid, QObject *window)
{
    const QString appId = appIdForPid(pid);
    if (appId.isEmpty()) {
        qCWarning(lcLifecycle) << "window from unknown client pid" << pid << "ignored";
        return;
    }
    if (m_stopping.contains(appId)) {
        qCInfo(lcLifecycle) << "window from stopping app" << appId << "ignored";
        return;
    }
    cancelStartupTimer(appId);
    Running &r = m_running[appId];
    r.window = window;
    connect(window, &QObject::destroyed, this, &AppLifecycle::onWindowDestroyed, Qt::UniqueConnection);
    qCInfo(lcLifecycle) << "window created for" << appId;
    setForeground(appId);
    emit foregroundChanged();  // 窗口对象可能变化，即使前台 id 未变
    emit runningAppsChanged();  // runningWindows 变了
}

QString AppLifecycle::appIdForPid(qint64 pid) const
{
    for (auto it = m_running.constBegin(); it != m_running.constEnd(); ++it) {
        if (it->pid == pid)
            return it.key();
    }
    return QString();
}

void AppLifecycle::setForeground(const QString &appId)
{
    if (!appId.isEmpty())
        touch(appId);
    if (m_foreground != appId) {
        m_foreground = appId;
        emit foregroundChanged();
    }
    enforceBackgroundLimit();
}

void AppLifecycle::enforceBackgroundLimit()
{
    // 后台应用：有窗口、不在前台、没有在停止中。还没出窗口的应用不计入。
    int kept = 0;
    QStringList victims;
    for (const QString &appId : qAsConst(m_recent)) {
        const auto it = m_running.constFind(appId);
        if (appId == m_foreground || m_stopping.contains(appId) || m_unkillable.contains(appId)
            || it == m_running.constEnd() || !it->window)
            continue;
        if (++kept > m_config.backgroundLimit())
            victims << appId;
    }
    for (const QString &appId : qAsConst(victims)) {
        qCInfo(lcLifecycle) << "background limit" << m_config.backgroundLimit() << "exceeded, stopping" << appId;
        stop(appId);
    }
}

void AppLifecycle::touch(const QString &appId)
{
    if (!m_recent.isEmpty() && m_recent.first() == appId)
        return;
    m_recent.removeOne(appId);
    m_recent.prepend(appId);
    emit runningAppsChanged();
}

void AppLifecycle::onProcessFinished(qint64 pid, int exitCode, bool crashed)
{
    const QString appId = appIdForPid(pid);
    if (appId.isEmpty())
        return;
    qCInfo(lcLifecycle) << appId << "exited, code" << exitCode << (crashed ? "(crashed)" : "");
    const bool expected = m_stopping.contains(appId) || m_unkillable.contains(appId);
    cancelStartupTimer(appId);
    const bool abnormal = crashed || exitCode != 0;
    m_running.remove(appId);
    m_unkillable.remove(appId);
    if (m_recent.removeOne(appId))
        emit runningAppsChanged();
    if (m_foreground == appId)
        setForeground(QString());
    emit appExited(appId, exitCode, crashed);
    if (abnormal && !expected) {
        qCWarning(lcLifecycle) << appId << "crashed";
        emit appCrashed(appId);
    }
    if (QTimer *timer = m_stopping.take(appId)) {
        timer->deleteLater();
        emit appStopped(appId);
    }
}

void AppLifecycle::cancelStartupTimer(const QString &appId)
{
    if (QTimer *timer = m_startTimers.take(appId))
        timer->deleteLater();
}

void AppLifecycle::onStartupTimeout(const QString &appId)
{
    cancelStartupTimer(appId);
    const qint64 pid = pidOf(appId);
    if (pid <= 0 || m_stopping.contains(appId))
        return;
    qCWarning(lcLifecycle) << appId << "created no window within" << m_config.startupTimeoutMs() << "ms, stopping";
    emit launchFailed(appId, QStringLiteral("timeout"));
    stop(appId);  // 没有窗口：SIGTERM → SIGKILL → 放弃等待
}

void AppLifecycle::onWindowDestroyed(QObject *window)
{
    for (auto it = m_running.begin(); it != m_running.end(); ++it) {
        if (it->window == window || it->window.isNull()) {
            if (m_foreground == it.key())
                setForeground(QString());
        }
    }
    emit runningAppsChanged();  // runningWindows 变了（QPointer 此时已清空）
}
