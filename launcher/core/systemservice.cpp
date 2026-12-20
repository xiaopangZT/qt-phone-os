#include "systemservice.h"

#include "applifecycle.h"
#include "appregistry.h"

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcSystem, "phone.system")

SystemService::SystemService(const PhoneConfig &config, AppRegistry *registry, AppLifecycle *lifecycle,
                             int systemVersion, QObject *parent)
    : PhoneSystemSimpleSource(parent)
    , m_registry(registry)
    , m_lifecycle(lifecycle)
{
    setSystemVersion(systemVersion);
    setServerUrl(config.serverUrl().toString());
}

QString SystemService::checkForeground(const QString &callerId, const char *what) const
{
    if (!callerId.isEmpty() && callerId == m_lifecycle->foregroundAppId())
        return QString();
    qCInfo(lcSystem) << what << "refused, caller is not in foreground:" << callerId;
    return QStringLiteral("only the foreground app can do this");
}

QString SystemService::requestHome(const QString &callerId)
{
    if (const QString error = checkForeground(callerId, "requestHome"); !error.isEmpty())
        return error;
    qCInfo(lcSystem) << callerId << "requested home";
    m_lifecycle->goHome();
    emit homeRequested();
    return QString();
}

QString SystemService::launchApp(const QString &callerId, const QString &appId)
{
    if (const QString error = checkForeground(callerId, "launchApp"); !error.isEmpty())
        return error;
    qCInfo(lcSystem) << callerId << "launches" << appId;
    if (m_registry->isBuiltin(appId)) {
        emit builtinOpenRequested(appId);
        return QString();
    }
    if (!m_registry->find(appId))
        return QStringLiteral("unknown app: %1").arg(appId);
    if (!m_lifecycle->launch(appId))
        return QStringLiteral("cannot launch %1 now").arg(appId);
    return QString();
}

QString SystemService::showToast(const QString &callerId, const QString &text)
{
    if (text.trimmed().isEmpty())
        return QStringLiteral("empty text");
    qCInfo(lcSystem) << callerId << "shows toast" << text;
    emit toastRequested(callerId, text);
    return QString();
}
