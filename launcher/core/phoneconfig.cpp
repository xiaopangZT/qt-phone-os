#include "phoneconfig.h"

#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QSaveFile>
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

    cfg.m_serverUrl = normalizeServerUrl(s.value(QStringLiteral("store/serverUrl")).toString());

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

QUrl PhoneConfig::normalizeServerUrl(const QString &text, QString *error)
{
    const auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return QUrl();
    };
    QString t = text.trimmed();
    if (t.isEmpty())
        return fail(QStringLiteral("地址不能为空"));
    if (!t.contains(QLatin1String("://")))
        t.prepend(QLatin1String("http://"));
    QUrl url(t, QUrl::StrictMode);
    if (!url.isValid())
        return fail(QStringLiteral("地址格式不对"));
    if (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https"))
        return fail(QStringLiteral("只支持 http 和 https"));
    if (url.host().isEmpty())
        return fail(QStringLiteral("缺少主机名"));
    if (!url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment())
        return fail(QStringLiteral("地址不能包含用户名、密码、? 或 #"));
    // phone.conf 是 INI：QSettings 把 , 读成列表，; 当注释，" 和 \ 是转义
    for (const char c : { ',', ';', '"', '\\' }) {
        if (url.toString(QUrl::FullyEncoded).contains(QLatin1Char(c)))
            return fail(QStringLiteral("地址不能包含 , ; \" \\"));
    }
    QString path = url.path();
    while (path.endsWith(QLatin1Char('/')))
        path.chop(1);
    url.setPath(path);
    if (error)
        error->clear();
    return url;
}

bool PhoneConfig::saveServerUrl(const QUrl &url, QString *error)
{
    // FullyEncoded：%20 不会被还原成空格，非 ASCII 字符也编码掉
    const QUrl normalized = normalizeServerUrl(url.toString(QUrl::FullyEncoded), error);
    if (normalized.isEmpty())
        return false;
    const QByteArray keyLine = "serverUrl=" + normalized.toString(QUrl::FullyEncoded).toUtf8();

    QList<QByteArray> lines;
    {
        QFile in(m_configPath);
        if (in.open(QIODevice::ReadOnly))
            lines = in.readAll().split('\n');
        else if (in.exists()) {
            if (error)
                *error = QStringLiteral("cannot read %1: %2").arg(m_configPath, in.errorString());
            return false;
        }
    }
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();

    // 找到 [store] 节里的 serverUrl 并替换；只有节没有键时插到节内最后一个非空行之后
    int sectionStart = -1;
    int insertAt = -1;
    bool done = false;
    for (int i = 0; i < lines.size() && !done; ++i) {
        const QByteArray t = lines.at(i).trimmed();
        if (t.startsWith('[') && t.endsWith(']')) {
            if (sectionStart >= 0)
                break;  // 离开了 [store]
            if (t == "[store]")
                sectionStart = insertAt = i + 1;
            continue;
        }
        if (sectionStart < 0)
            continue;
        if (!t.isEmpty())
            insertAt = i + 1;
        if (!t.startsWith(';') && !t.startsWith('#') && t.contains('=')
            && t.left(t.indexOf('=')).trimmed() == "serverUrl") {
            lines[i] = keyLine;
            done = true;
        }
    }
    if (!done) {
        if (sectionStart >= 0) {
            lines.insert(insertAt, keyLine);
        } else {
            if (!lines.isEmpty())
                lines << QByteArray();
            lines << "[store]" << keyLine;
        }
    }

    QDir().mkpath(QFileInfo(m_configPath).absolutePath());
    QSaveFile out(m_configPath);
    if (!out.open(QIODevice::WriteOnly) || out.write(lines.join('\n') + '\n') < 0 || !out.commit()) {
        if (error)
            *error = QStringLiteral("cannot write %1: %2").arg(m_configPath, out.errorString());
        return false;
    }
    m_configFileFound = true;
    m_serverUrl = normalized;
    return true;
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
