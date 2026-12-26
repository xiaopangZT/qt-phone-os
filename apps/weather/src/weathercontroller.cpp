#include "weathercontroller.h"

#include <QDebug>
#include <QDir>
#include <QLocale>

// 目前只有默认城市，切换城市见工单 05
static const QString kCityName = QStringLiteral("广州番禺");
static constexpr double kLatitude = 22.94;
static constexpr double kLongitude = 113.36;

// 早于这个时间说明系统还没有对时：TLS 和 JWT 都会失败，所以不发请求
static const QDateTime kEarliestValidTime(QDate(2026, 12, 1), QTime(0, 0), Qt::UTC);

WeatherConfig WeatherConfig::forApp(const QString &appDir, const QString &dataDir, const QString &fakeServer)
{
    WeatherConfig config;
    if (fakeServer.isEmpty()) {
        config.credentialsDir = QDir::cleanPath(appDir + QStringLiteral("/../../config/weather"));
    } else {
        config.apiUrl = QUrl(fakeServer);
        config.credentialsDir = QDir::cleanPath(dataDir + QStringLiteral("/test-credentials"));
    }
    return config;
}

WeatherController::WeatherController(WeatherConfig config, QObject *parent)
    : QObject(parent)
    , m_config(std::move(config))
    , m_client(m_config.credentialsDir, m_config.apiUrl, m_config.requestTimeoutMs)
{
    m_recheck.setSingleShot(true);
    connect(&m_recheck, &QTimer::timeout, this, &WeatherController::load);
    load();
}

QString WeatherController::cityName() const { return kCityName; }

QString WeatherController::dateText() const
{
    const QDateTime now = m_config.now();
    if (now < kEarliestValidTime)
        return QString();
    const QDate date = hasWeather() ? now.toOffsetFromUtc(m_weather.utcOffsetSecs).date() : now.date();
    return QLocale(QLocale::Chinese, QLocale::China).toString(date, QStringLiteral("M月d日 ddd"));
}

void WeatherController::retry()
{
    if (canRetry())
        load();
}

void WeatherController::load()
{
    const QDateTime now = m_config.now();
    if (now < kEarliestValidTime) {
        setStatus(WaitingForClock, QStringLiteral("正在等待系统时间同步"));
        m_recheck.start(m_config.clockCheckMs);
        return;
    }
    const QString path = QStringLiteral("/weather/v1/current/%1/%2").arg(kLatitude, 0, 'f', 2).arg(kLongitude, 0, 'f', 2);
    const QUrlQuery query { { "localTime", "true" }, { "lang", "zh" } };
    setStatus(Loading);  // 要在 get() 之前：凭据有问题时它会立即回调
    m_client.get(path, query, now, [this](const QWeatherClient::Result &r) { onFinished(r); });
}

void WeatherController::onFinished(const QWeatherClient::Result &result)
{
    using Result = QWeatherClient::Result;
    switch (result.error) {
    case Result::None: {
        const CurrentWeather weather = CurrentWeather::fromJson(result.body);
        if (!weather.isValid()) {
            qWarning("weather: current weather response lacks temperature, condition or validTime");
            break;
        }
        m_weather = weather;
        setStatus(Ready);
        return;
    }
    case Result::MissingCredentials:
        setStatus(MissingCredentials, QStringLiteral("缺少和风凭据"));
        m_recheck.start(m_config.credentialsCheckMs);
        return;
    case Result::InvalidCredentials:
        setStatus(InvalidCredentials, QStringLiteral("和风凭据格式不对"));
        m_recheck.start(m_config.credentialsCheckMs);
        return;
    case Result::Network:
        setStatus(Failed, QStringLiteral("网络连接失败"));
        return;
    case Result::Unauthorized:
        setStatus(Failed, QStringLiteral("和风认证失败"));
        return;
    case Result::Forbidden:
        setStatus(Failed, QStringLiteral("和风额度或权限异常"));
        return;
    case Result::RateLimited:
        setStatus(Failed, QStringLiteral("请求过于频繁，请稍后再试"));
        return;
    case Result::Service:
        break;
    }
    setStatus(Failed, QStringLiteral("天气服务暂时不可用"));
}

void WeatherController::setStatus(Status status, const QString &message)
{
    m_status = status;
    m_message = message;
    emit changed();
}
