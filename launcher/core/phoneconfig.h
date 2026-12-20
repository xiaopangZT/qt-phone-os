#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>

// 系统配置（phone.conf，INI 格式）及由根目录派生的标准路径。
//
// 解析顺序：
//   配置文件：显式 configPath > <rootOverride>/config/phone.conf > /opt/phone/config/phone.conf
//   根目录：  rootOverride > 配置文件 [system] root > /opt/phone
// 缺失或非法的取值回落到默认值，不视为错误。
class PhoneConfig
{
public:
    enum class LogLevel { Debug, Info, Warning };

    static constexpr const char *DefaultRoot = "/opt/phone";
    static constexpr int DefaultBackgroundLimit = 4;
    static constexpr int DefaultStartupTimeoutMs = 10000;
    static constexpr int DefaultCloseTimeoutMs = 3000;
    static constexpr int DefaultTermTimeoutMs = 3000;
    static constexpr int MaxDockApps = 4;

    static PhoneConfig load(const QString &configPath = QString(),
                            const QString &rootOverride = QString());

    QString configPath() const { return m_configPath; }
    bool configFileFound() const { return m_configFileFound; }

    QString root() const { return m_root; }
    QString appsDir() const;
    QString stagingDir() const;
    QString dataDir() const;
    QString logsDir() const;
    QString cacheDir() const;

    QUrl serverUrl() const { return m_serverUrl; }
    int backgroundLimit() const { return m_backgroundLimit; }
    int startupTimeoutMs() const { return m_startupTimeoutMs; }
    // 停止应用：发 xdg close 后等多久再 SIGTERM，SIGTERM 后等多久再 SIGKILL。
    int closeTimeoutMs() const { return m_closeTimeoutMs; }
    int termTimeoutMs() const { return m_termTimeoutMs; }
    LogLevel logLevel() const { return m_logLevel; }
    // Dock 里的应用 id（[desktop] dock，逗号分隔，去重，最多 MaxDockApps 个）；未配置时只有商店。
    QStringList dockApps() const { return m_dockApps; }

    // 创建根目录下的标准子目录；失败时返回 false 并写入 error。
    bool ensureDirectories(QString *error = nullptr) const;

    // 按 logLevel 设置 QLoggingCategory 过滤规则。
    void applyLogging() const;

private:
    QString m_configPath;
    bool m_configFileFound = false;
    QString m_root = QString::fromLatin1(DefaultRoot);
    QUrl m_serverUrl;
    int m_backgroundLimit = DefaultBackgroundLimit;
    int m_startupTimeoutMs = DefaultStartupTimeoutMs;
    int m_closeTimeoutMs = DefaultCloseTimeoutMs;
    int m_termTimeoutMs = DefaultTermTimeoutMs;
    LogLevel m_logLevel = LogLevel::Info;
    QStringList m_dockApps;
};
