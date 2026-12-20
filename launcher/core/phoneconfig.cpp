#include "phoneconfig.h"

#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QSettings>

namespace {

int readPositiveInt(const QSettings &s, const QString &key, int fallback)
{
    bool ok = false;
    const int v = s.value(key).toInt(&ok);
    return (ok && v > 0) ? v : fallback;
}

PhoneConfig::LogLevel parseLogLevel(const QString &text)
{
    const QString t = text.trimmed().toLower();
    if (t == QLatin1String("debug"))
        return PhoneConfig::LogLevel::Debug;
    if (t == QLatin1String("warning") || t == QLatin1String("warn"))
        return PhoneConfig::LogLevel::Warning;
    return PhoneConfig::LogLevel::Info;
}

} // namespace

PhoneConfig PhoneConfig::load(const QString &configPath, const QString &rootOverride)
{
    PhoneConfig cfg;

    if (!configPath.isEmpty())
        cfg.m_configPath = configPath;
    else if (!rootOverride.isEmpty())
        cfg.m_configPath = QDir(rootOverride).filePath(QStringLiteral("config/phone.conf"));
    else
        cfg.m_configPath = QDir(QString::fromLatin1(DefaultRoot)).filePath(QStringLiteral("config/phone.conf"));

    cfg.m_configFileFound = QFileInfo(cfg.m_configPath).isFile();

    QSettings s(cfg.m_configPath, QSettings::IniFormat);

    const QString fileRoot = s.value(QStringLiteral("system/root")).toString().trimmed();
    if (!rootOverride.isEmpty())
        cfg.m_root = rootOverride;
    else if (!fileRoot.isEmpty())
        cfg.m_root = fileRoot;
    cfg.m_root = QDir::cleanPath(QDir(cfg.m_root).absolutePath());

    cfg.m_logLevel = parseLogLevel(s.value(QStringLiteral("system/logLevel")).toString());

    const QUrl url = QUrl::fromUserInput(s.value(QStringLiteral("store/serverUrl")).toString().trimmed());
    if (url.isValid() && (url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https")))
        cfg.m_serverUrl = url;

    cfg.m_backgroundLimit = readPositiveInt(s, QStringLiteral("lifecycle/backgroundLimit"), DefaultBackgroundLimit);
    cfg.m_startupTimeoutMs = readPositiveInt(s, QStringLiteral("lifecycle/startupTimeoutMs"), DefaultStartupTimeoutMs);

    cfg.m_closeTimeoutMs = readPositiveInt(s, QStringLiteral("lifecycle/closeTimeoutMs"), DefaultCloseTimeoutMs);
    cfg.m_termTimeoutMs = readPositiveInt(s, QStringLiteral("lifecycle/termTimeoutMs"), DefaultTermTimeoutMs);

    // QSettings 把含逗号的值解析成列表，不含逗号的是单个字符串
    const QString dockKey = QStringLiteral("desktop/dock");
    const QStringList dockRaw = s.contains(dockKey) ? s.value(dockKey).toStringList() : QStringList { QStringLiteral("system.store") };
    for (const QString &raw : dockRaw) {
        const QString id = raw.trimmed();
        if (!id.isEmpty() && !cfg.m_dockApps.contains(id) && cfg.m_dockApps.size() < MaxDockApps)
            cfg.m_dockApps << id;
    }

    return cfg;
}

QString PhoneConfig::appsDir() const { return QDir(m_root).filePath(QStringLiteral("apps")); }
QString PhoneConfig::stagingDir() const { return QDir(appsDir()).filePath(QStringLiteral(".staging")); }
QString PhoneConfig::dataDir() const { return QDir(m_root).filePath(QStringLiteral("data")); }
QString PhoneConfig::logsDir() const { return QDir(m_root).filePath(QStringLiteral("logs")); }
QString PhoneConfig::cacheDir() const { return QDir(m_root).filePath(QStringLiteral("cache")); }

bool PhoneConfig::ensureDirectories(QString *error) const
{
    for (const QString &dir : { appsDir(), stagingDir(), dataDir(), logsDir(), cacheDir() }) {
        if (!QDir().mkpath(dir)) {
            if (error)
                *error = QStringLiteral("cannot create directory: %1").arg(dir);
            return false;
        }
    }
    return true;
}

void PhoneConfig::applyLogging() const
{
    switch (m_logLevel) {
    case LogLevel::Debug:
        QLoggingCategory::setFilterRules(QStringLiteral("phone.*.debug=true"));
        break;
    case LogLevel::Info:
        QLoggingCategory::setFilterRules(QStringLiteral("phone.*.debug=false"));
        break;
    case LogLevel::Warning:
        QLoggingCategory::setFilterRules(QStringLiteral("phone.*.debug=false\nphone.*.info=false"));
        break;
    }
}
