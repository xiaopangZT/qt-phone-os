#include "appsettings.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUrl>
#include <QUuid>

// 优先 wlan0，其次有线网卡
static QString findMac(const QString &netDir)
{
    QStringList names = QDir(netDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    const auto rank = [](const QString &n) { return n.startsWith("wl") ? 0 : n.startsWith('e') ? 1 : 2; };
    std::stable_sort(names.begin(), names.end(), [&](const QString &a, const QString &b) { return rank(a) < rank(b); });
    for (const QString &name : names) {
        if (rank(name) == 2)  // lo、docker0、tun0 等不代表这台设备
            break;
        QFile f(netDir + '/' + name + QStringLiteral("/address"));
        const QString mac = f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()).trimmed().toLower() : QString();
        if (mac.size() == 17 && mac != QLatin1String("00:00:00:00:00:00"))
            return mac;
    }
    return QString();
}

AppSettings::AppSettings(const QString &path, const QString &netDir, QObject *parent)
    : QObject(parent)
    , m_path(path)
    , m_deviceId(findMac(netDir))
{
    QFile f(path);
    QJsonObject root;
    if (f.open(QIODevice::ReadOnly))
        root = QJsonDocument::fromJson(f.readAll()).object();
    m_otaUrl = root.value("ota_url").toString(defaultOtaUrl());
    m_darkMode = root.value("dark_mode").toBool();
    m_clientId = root.value("client_id").toString();
    if (m_clientId.isEmpty()) {
        m_clientId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        save();
    }
}

void AppSettings::setDarkMode(bool dark)
{
    if (m_darkMode == dark)
        return;
    m_darkMode = dark;
    save();
    emit changed();
}

QString AppSettings::saveOtaUrl(const QString &text)
{
    const QString trimmed = text.trimmed();
    QUrl url(trimmed.isEmpty() ? defaultOtaUrl() : trimmed, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")))
        return QStringLiteral("地址应以 http:// 或 https:// 开头");
    if (url.toString() != m_otaUrl) {
        m_otaUrl = url.toString();
        save();
        emit changed();
        emit otaUrlChanged();
    }
    return QString();
}

void AppSettings::save()
{
    QDir().mkpath(m_path.section('/', 0, -2));
    QSaveFile f(m_path);
    const QJsonObject root { { "ota_url", m_otaUrl }, { "dark_mode", m_darkMode }, { "client_id", m_clientId } };
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(root).toJson()) < 0 || !f.commit())
        qWarning() << "cannot save" << m_path << f.errorString();
}
