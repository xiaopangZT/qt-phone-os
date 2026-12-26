#include "weathercontroller.h"

#include "mockdata.h"

#include <QDebug>
#include <QDir>
#include <QLocale>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

// 目前只有默认城市，切换城市见工单 05
static const QString kCityName = QStringLiteral("广州番禺");
static constexpr double kLatitude = 22.94;
static constexpr double kLongitude = 113.36;
static constexpr int kUtcOffsetSecs = 8 * 3600;  // 还没有数据时用

// 早于这个时间说明系统还没有对时：TLS 和 JWT 都会失败，所以不发请求
static const QDateTime kEarliestValidTime(QDate(2026, 12, 1), QTime(0, 0), Qt::UTC);

static constexpr int kForecastDays = 5;

static QString chineseDate(const QDate &date, const QString &format)
{
    return QLocale(QLocale::Chinese, QLocale::China).toString(date, format);
}

static QString clockTime(const QDateTime &time) { return time.isValid() ? time.toString(QStringLiteral("HH:mm")) : kNoData; }

static QString degrees(double value) { return QString::number(std::lround(value)); }

WeatherConfig WeatherConfig::forApp(const QString &appDir, const QString &dataDir, const QString &fakeServer, const QString &mockScene)
{
    WeatherConfig config;
    if (!mockScene.isEmpty()) {
        config.mockScene = mockScene;
        config.now = [mockScene] { return MockData::now(mockScene); };
        return config;
    }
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
    connect(&m_tick, &QTimer::timeout, this, &WeatherController::onTick);
    m_tick.start(m_config.tickMs);
    load();
}

QString WeatherController::cityName() const { return kCityName; }

DailyForecast::Day WeatherController::today() const { return m_daily.dayAt(m_config.now()); }

QDate WeatherController::localDate() const
{
    const DailyForecast::Day day = today();
    return day.isValid() ? day.date
                         : m_config.now().toOffsetFromUtc(hasWeather() ? m_weather.utcOffsetSecs : kUtcOffsetSecs).date();
}

QString WeatherController::dateText() const
{
    return m_config.now() < kEarliestValidTime ? QString() : chineseDate(localDate(), QStringLiteral("M月d日 ddd"));
}

bool WeatherController::isNight() const
{
    DailyForecast::Day day = today();
    if (!day.isValid())
        day.start = QDateTime(localDate(), QTime(0, 0), Qt::OffsetFromUTC, hasWeather() ? m_weather.utcOffsetSecs : kUtcOffsetSecs);
    return day.isNightAt(m_config.now());
}

QString WeatherController::conditionIcon() const
{
    return hasWeather() ? m_weather.condition.icon(isNight()) : QString();
}

WeatherController::Background WeatherController::background() const
{
    const Condition::Kind kind = hasWeather() ? m_weather.condition.kind() : Condition::Clear;
    if (isNight())
        return kind == Condition::Rain || kind == Condition::Snow ? WetNight : Night;
    switch (kind) {
    case Condition::Clear: return Clear;
    case Condition::Cloudy: return Cloudy;
    case Condition::Rain: return Rain;
    case Condition::Snow: return Snow;
    case Condition::Haze: return Haze;
    }
    return Cloudy;
}

QString WeatherController::high() const
{
    const DailyForecast::Day day = today();
    return day.isValid() ? degrees(day.high) : kNoData;
}

QString WeatherController::low() const
{
    const DailyForecast::Day day = today();
    return day.isValid() ? degrees(day.low) : kNoData;
}

QString WeatherController::sunrise() const { return clockTime(today().sunrise); }
QString WeatherController::sunset() const { return clockTime(today().sunset); }

QVariantList WeatherController::forecast() const
{
    const QVector<DailyForecast::Day> days = m_daily.daysAfter(localDate(), kForecastDays);
    if (days.isEmpty())
        return {};
    double lowest = days.first().low;
    double highest = days.first().high;
    for (const auto &d : days) {
        lowest = std::min(lowest, d.low);
        highest = std::max(highest, d.high);
    }
    const double range = highest - lowest;

    QVariantList list;
    for (const auto &d : days) {
        list.append(QVariantMap {
            { "weekday", chineseDate(d.date, QStringLiteral("ddd")) },
            { "date", d.date.toString(QStringLiteral("M/d")) },
            { "dayText", d.daytime.isValid() ? d.daytime.text : kNoData },
            { "dayIcon", d.daytime.icon(false) },
            { "nightText", d.nighttime.isValid() ? d.nighttime.text : kNoData },
            { "nightIcon", d.nighttime.icon(true) },
            { "low", degrees(d.low) },
            { "high", degrees(d.high) },
            { "lowValue", d.low },
            { "highValue", d.high },
            { "barStart", range > 0 ? (d.low - lowest) / range : 0 },
            { "barEnd", range > 0 ? (d.high - lowest) / range : 1 },
        });
    }
    return list;
}

void WeatherController::updateShownDay()
{
    m_shownDay = qMakePair(localDate(), isNight());
    emit changed();
}

void WeatherController::onTick()
{
    // 过了日出、日落或零点，界面要跟着变
    if (qMakePair(localDate(), isNight()) != m_shownDay)
        updateShownDay();
}

void WeatherController::retry()
{
    if (canRetry())
        load();
}

void WeatherController::load()
{
    if (!m_config.mockScene.isEmpty()) {
        show(CurrentWeather::fromJson(MockData::current(m_config.mockScene)),
             DailyForecast::fromJson(MockData::daily(m_config.mockScene)));
        return;
    }
    if (m_config.now() < kEarliestValidTime) {
        setStatus(WaitingForClock, QStringLiteral("正在等待系统时间同步"));
        m_recheck.start(m_config.clockCheckMs);
        return;
    }
    setStatus(Loading);  // 要在 fetch() 之前：凭据有问题时会立即回调
    m_pending = 2;
    fetch("current", {}, &m_currentResult);
    // 比要显示的多一天：过了零点、还没刷新时也够 5 天
    fetch("daily", { { "days", QString::number(kForecastDays + 2) } }, &m_dailyResult);
}

void WeatherController::fetch(const char *kind, QUrlQuery query, QWeatherClient::Result *result)
{
    const QString path = QStringLiteral("/weather/v1/%1/%2/%3").arg(QLatin1String(kind))
                             .arg(kLatitude, 0, 'f', 2).arg(kLongitude, 0, 'f', 2);
    query.addQueryItem(QStringLiteral("localTime"), QStringLiteral("true"));
    query.addQueryItem(QStringLiteral("lang"), QStringLiteral("zh"));
    m_client.get(path, query, m_config.now(), [this, result](const QWeatherClient::Result &r) {
        *result = r;
        if (--m_pending == 0)
            onFinished();
    });
}

void WeatherController::onFinished()
{
    using Result = QWeatherClient::Result;
    for (const Result &r : { m_currentResult, m_dailyResult }) {
        if (r.error != Result::None) {
            fail(r.error);
            return;
        }
    }
    const CurrentWeather weather = CurrentWeather::fromJson(m_currentResult.body);
    const DailyForecast daily = DailyForecast::fromJson(m_dailyResult.body);
    if (!weather.isValid() || !daily.isValid()) {
        qWarning("weather: unusable response, current %s, daily %s", weather.isValid() ? "ok" : "bad", daily.isValid() ? "ok" : "bad");
        fail(Result::Service);
        return;
    }
    show(weather, daily);
}

void WeatherController::show(const CurrentWeather &weather, const DailyForecast &daily)
{
    m_weather = weather;
    m_daily = daily;
    m_attributions = weather.attributions;
    for (const QString &source : daily.attributions) {
        if (!m_attributions.contains(source))
            m_attributions.append(source);
    }
    setStatus(Ready);
}

void WeatherController::fail(QWeatherClient::Result::Error error)
{
    using Result = QWeatherClient::Result;
    switch (error) {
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
    case Result::None:
    case Result::Service:
        break;
    }
    setStatus(Failed, QStringLiteral("天气服务暂时不可用"));
}

void WeatherController::setStatus(Status status, const QString &message)
{
    m_status = status;
    m_message = message;
    updateShownDay();
}
