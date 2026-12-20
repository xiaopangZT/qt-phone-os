#include "packagemanager.h"

#include "applifecycle.h"
#include "appregistry.h"

#include <QDateTime>
#include <QDir>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcPackages, "phone.packages")

PackageManager::PackageManager(const PhoneConfig &config, AppRegistry *registry, AppLifecycle *lifecycle,
                               PackageInstaller *installer, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_registry(registry)
    , m_lifecycle(lifecycle)
    , m_installer(installer)
{
    connect(lifecycle, &AppLifecycle::appStopped, this, [this](const QString &appId) {
        if (const auto action = m_afterStop.take(appId))
            action();
    });
    connect(installer, &PackageInstaller::progress, this, &PackageManager::progress);
    connect(installer, &PackageInstaller::finished, this, [this](const QString &appId, bool ok, const QString &error) {
        if (!m_busy.contains(appId))
            return;
        setBusy(appId, false);
        emit installFinished(appId, ok, error);
    });
}

bool PackageManager::install(const PackageRef &ref)
{
    if (!PackageInstaller::isValidRef(ref) || isBusy(ref.appId) || m_installer->isInstalling(ref.appId))
        return false;
    setBusy(ref.appId, true);
    afterStopping(ref.appId, [this, ref] {
        if (!m_installer->install(ref)) {
            setBusy(ref.appId, false);
            emit installFinished(ref.appId, false, QStringLiteral("无法开始安装"));
        }
    });
    return true;
}

bool PackageManager::uninstall(const QString &appId)
{
    if (m_registry->isBuiltin(appId) || !m_registry->find(appId) || isBusy(appId) || m_installer->isInstalling(appId))
        return false;
    setBusy(appId, true);
    afterStopping(appId, [this, appId] {
        const QString error = removeInstalled(appId);
        setBusy(appId, false);
        if (error.isEmpty())
            qCInfo(lcPackages) << "uninstalled" << appId;
        else
            qCWarning(lcPackages).noquote() << "uninstall of" << appId << "failed:" << error;
        emit uninstallFinished(appId, error.isEmpty(), error);
    });
    return true;
}

void PackageManager::afterStopping(const QString &appId, std::function<void()> action)
{
    m_afterStop.insert(appId, std::move(action));
    m_lifecycle->stop(appId);
}

void PackageManager::setBusy(const QString &appId, bool busy)
{
    if (busy == m_busy.contains(appId))
        return;
    if (busy)
        m_busy.insert(appId);
    else
        m_busy.remove(appId);
    m_lifecycle->setLaunchBlocked(appId, busy);
    emit busyChanged(appId, busy);
}

QString PackageManager::removeInstalled(const QString &appId)
{
    // 先整体挪进 staging，应用目录瞬间消失；再慢慢删
    const QString appDir = QDir(m_config.appsDir()).filePath(appId);
    const QString trash = QDir(m_config.stagingDir())
                              .filePath(QStringLiteral("%1.removing-%2").arg(appId).arg(QDateTime::currentMSecsSinceEpoch()));
    QDir().mkpath(m_config.stagingDir());
    if (!QDir().rename(appDir, trash))
        return QStringLiteral("无法删除应用目录");
    m_registry->rescan();
    QDir(trash).removeRecursively();
    const QString dataDir = QDir(m_config.dataDir()).filePath(appId);
    if (!QDir(dataDir).removeRecursively())
        return QStringLiteral("应用已删除，但数据目录没有删干净");
    return QString();
}
