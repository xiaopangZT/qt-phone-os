#pragma once

#include <QObject>
#include <QString>

// 应用设置，保存在数据目录的 config.json。服务器返回的 token 不写进文件。
class AppSettings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY changed)
    Q_PROPERTY(QString otaUrl READ otaUrl NOTIFY changed)
    Q_PROPERTY(QString defaultOtaUrl READ defaultOtaUrl CONSTANT)
    Q_PROPERTY(QString deviceId READ deviceId CONSTANT)

public:
    // netDir：读 MAC 地址的目录，测试时可以换
    explicit AppSettings(const QString &path, const QString &netDir = QStringLiteral("/sys/class/net"), QObject *parent = nullptr);

    bool darkMode() const { return m_darkMode; }
    void setDarkMode(bool dark);
    QString otaUrl() const { return m_otaUrl; }
    static QString defaultOtaUrl() { return QStringLiteral("https://api.tenclass.net/xiaozhi/ota/"); }
    QString deviceId() const { return m_deviceId; }  // 网卡 MAC 地址，没有网卡时为空
    QString clientId() const { return m_clientId; }

    // 返回错误说明，成功返回空。空字符串表示恢复默认地址
    Q_INVOKABLE QString saveOtaUrl(const QString &url);

signals:
    void changed();
    void otaUrlChanged();

private:
    void save();
    QString m_path, m_otaUrl, m_deviceId, m_clientId;
    bool m_darkMode = false;
};
