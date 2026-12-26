#include "weathercontroller.h"

#include "mockdata.h"

#include <QDebug>
#include <QDir>
#include <QLocale>
#include <QSet>
#include <QSettings>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

// 早于这个时间说明系统还没有对时：TLS 和 JWT 都会失败，所以不发请求
static const QDateTime kEarliestValidTime(QDate(2026, 12, 1), QTime(0, 0), Qt::UTC);

static constexpr int kForecastDays = 5;

static constexpr int kRefreshSecs = 30 * 60;
static constexpr int kRetrySecs[] = { 60, 2 * 60, 5 * 60 };  // 断网或服务器出错后的前几次，之后按 kRefreshSecs
static constexpr int kStaleSecs = 60 * 60;  // 超过这么久没更新，就显示更新时间

template<typename DateOrDateTime>
static QString chineseDate(const DateOrDateTime &date, const QString &format)
{
    return QLocale(QLocale::Chinese, QLocale::China).toString(date, format);
}

static QString clockTime(const QDateTime &time) { return time.isValid() ? time.toString(QStringLiteral("HH:mm")) : kNoData; }

static QString degrees(double value) { return QString::number(std::lround(value)); }

static QString settingsFile(const WeatherConfig &config) { return QDir(config.dataDir).filePath(QStringLiteral("settings.ini")); }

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
        config.dataDir = dataDir;
    } else {
        config.apiUrl = QUrl(fakeServer);
        config.credentialsDir = QDir::cleanPath(dataDir + QStringLiteral("/test-credentials"));
        config.dataDir = dataDir + QStringLiteral("/test-data");  // 假数据不能和真的混在一起
    }
    return config;
}

WeatherController::WeatherController(WeatherConfig config, QObject *parent)
    : QObject(parent)
    , m_config(std::move(config))
    , m_client(m_config.credentialsDir, m_config.apiUrl, m_config.requestTimeoutMs)
    , m_store(m_config.dataDir)
    , m_temperatures(m_client, m_store, m_config.now, [this] { updateCityList(); })
    , m_cityList(new CityListModel(this))
    , m_city(savedCity())
{
    m_recheck.setSingleShot(true);
    connect(&m_recheck, &QTimer::timeout, this, &WeatherController::load);
    m_switchWait.setSingleShot(true);
    connect(&m_switchWait, &QTimer::timeout, this, [this] {
        if (!switching())
            return;
        showCache();
        notifyChanged();
    });
    connect(&m_tick, &QTimer::timeout, this, &WeatherController::onTick);
    m_tick.start(m_config.tickMs);

    QStringList cached { m_city.id };
    for (const QVector<City> &cities : { m_store.history(), m_config.hotCities }) {
        for (const City &city : cities)
            cached.append(city.id);
    }
    m_store.pruneWeather(cached);

    updateCityList();
    showCache();  // 先显示缓存，再请求新数据
    load();
}

QString WeatherController::notice() const
{
    if (!hasWeather() || (m_status == Failed && !m_onlyManualRetry))
        return QString();
    return m_message;
}

bool WeatherController::clockIsValid() const { return m_config.now() >= kEarliestValidTime; }

int WeatherController::utcOffsetSecs() const { return hasWeather() ? m_weather.utcOffsetSecs : m_shownCity.utcOffsetSecs; }

QDateTime WeatherController::displayTime() const
{
    return !clockIsValid() && hasWeather() ? m_fetchedAt : m_config.now();
}

DailyForecast::Day WeatherController::today() const { return m_daily.dayAt(displayTime()); }

QDate WeatherController::localDateAt(const QDateTime &time) const
{
    const DailyForecast::Day day = m_daily.dayAt(time);
    return day.isValid() ? day.date : time.toOffsetFromUtc(utcOffsetSecs()).date();
}

QDate WeatherController::localDate() const { return localDateAt(displayTime()); }

QString WeatherController::dateText() const
{
    return !clockIsValid() ? QString() : chineseDate(localDate(), QStringLiteral("M月d日 ddd"));
}

QString WeatherController::updatedText() const
{
    if (!hasWeather())
        return QString();
    if (clockIsValid() && qAbs(m_fetchedAt.secsTo(m_config.now())) <= kStaleSecs)
        return QString();
    const QDateTime updated = m_fetchedAt.toOffsetFromUtc(utcOffsetSecs());
    const bool sameDay = clockIsValid() && updated.date() == localDate();
    return chineseDate(updated, sameDay ? QStringLiteral("更新于 HH:mm") : QStringLiteral("更新于 M月d日 HH:mm"));
}

bool WeatherController::isNight() const
{
    return m_daily.isNightAt(displayTime(), utcOffsetSecs());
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

WeatherController::TimeState WeatherController::timeState() const { return { localDate(), isNight(), updatedText() }; }

void WeatherController::notifyChanged()
{
    m_shownState = timeState();
    emit changed();
}

void WeatherController::onTick()
{
    // 过了日出、日落或零点，或者数据变旧了，界面要跟着变
    if (timeState() != m_shownState)
        notifyChanged();
    if (m_visibleRows.second >= 0)
        updateVisibleCities();  // 过期的温度重新请求，图标随昼夜变化
    if (m_pending > 0)
        return;
    const bool newDay = m_status == Ready && localDateAt(m_lastLoad) != localDate();  // 出错时按重试的时间来
    // 对时把时钟往回拨了，原来安排的时间就不对了，也马上请求
    const bool due = m_nextLoad.isValid() && (m_config.now() >= m_nextLoad || m_config.now() < m_lastLoad);
    if (newDay || due)
        load();
}

void WeatherController::retry()
{
    if (!canRetry())
        return;
    startOver();
    if (m_pending == 0)  // 可能正好在自动重试
        load();
}

void WeatherController::startOver()
{
    m_onlyManualRetry = false;
    m_failures = 0;
    setStatus(Loading);
}

City WeatherController::savedCity() const
{
    if (m_config.dataDir.isEmpty())
        return City::initial();
    const QSettings settings(settingsFile(m_config), QSettings::IniFormat);
    const auto text = [&](const char *key) { return settings.value(QStringLiteral("city/") + QLatin1String(key)).toString(); };
    bool ok[3];
    const City city { text("id"), text("name"), text("nameEn"), text("adm2"), text("adm1"), text("country"),
                      text("latitude").toDouble(&ok[0]), text("longitude").toDouble(&ok[1]), text("utcOffset").toInt(&ok[2]) };
    return city.isValid() && ok[0] && ok[1] && ok[2] ? city : City::initial();
}

void WeatherController::saveCity() const
{
    if (m_config.dataDir.isEmpty())
        return;
    QSettings settings(settingsFile(m_config), QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("city"));
    settings.setValue(QStringLiteral("id"), m_city.id);
    settings.setValue(QStringLiteral("name"), m_city.name);
    settings.setValue(QStringLiteral("nameEn"), m_city.nameEn);
    settings.setValue(QStringLiteral("adm2"), m_city.adm2);
    settings.setValue(QStringLiteral("adm1"), m_city.adm1);
    settings.setValue(QStringLiteral("country"), m_city.country);
    settings.setValue(QStringLiteral("latitude"), m_city.latitude);
    settings.setValue(QStringLiteral("longitude"), m_city.longitude);
    settings.setValue(QStringLiteral("utcOffset"), m_city.utcOffsetSecs);
}

void WeatherController::updateCityList()
{
    QVector<CityListModel::Row> rows;
    QSet<QString> listed;
    const auto append = [&](const QVector<City> &cities, bool history) {
        for (const City &city : cities) {
            if (listed.contains(city.id))
                continue;
            listed.insert(city.id);
            rows.append({ city, history, city.id == m_city.id, m_temperatures.temperature(city), m_temperatures.icon(city) });
        }
    };
    append(m_store.history(), true);
    append(m_config.hotCities, false);
    m_cityList->setRows(rows);
    emit listAttributionsChanged();
}

void WeatherController::setVisibleRows(int first, int last)
{
    m_visibleRows = { first, last };
    updateVisibleCities();
}

void WeatherController::updateVisibleCities()
{
    if (!clockIsValid())
        return;
    QVector<City> cities;
    for (int i = qMax(m_visibleRows.first, 0); i <= m_visibleRows.second && i < m_cityList->rowCount(); ++i)
        cities.append(m_cityList->rows().at(i).city);
    if (!m_config.mockScene.isEmpty()) {
        for (const City &city : cities)
            m_temperatures.update(city, { MockData::current(m_config.mockScene), m_config.now(), {}, {} });
    }
    m_temperatures.setVisible(cities);
    updateCityList();
}

void WeatherController::selectCity(const QString &cityId)
{
    const auto &rows = m_cityList->rows();
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const CityListModel::Row &r) { return r.city.id == cityId; });
    if (row == rows.end())
        return;
    const bool sameCity = cityId == m_city.id;
    m_city = row->city;
    m_store.addToHistory(m_city, m_config.now());
    saveCity();
    updateCityList();
    if (sameCity && m_pending > 0)
        return;
    startOver();
    load();  // 上一个城市还没完成的请求作废
    if (switching())
        m_switchWait.start(m_config.switchWaitMs);
}

void WeatherController::removeCity(const QString &cityId)
{
    m_store.removeFromHistory(cityId);
    updateCityList();
    updateVisibleCities();  // 后面的行会移上来
}

void WeatherController::showCache()
{
    if (show(m_store.weather(m_city.id)))
        return;
    m_shownCity = m_city;
    m_weather = {};
    m_daily = {};
    m_fetchedAt = {};
    m_attributions.clear();
}

void WeatherController::load()
{
    m_lastLoad = m_config.now();
    // 取消其他安排，还没完成的请求也作废，免得同时加载两次
    ++m_loadId;
    m_pending = 0;
    m_nextLoad = QDateTime();
    m_recheck.stop();
    if (!m_config.mockScene.isEmpty()) {
        show({ MockData::current(m_config.mockScene), m_config.now(), MockData::daily(m_config.mockScene), m_config.now() });
        setStatus(Ready);
        return;
    }
    if (!clockIsValid()) {
        if (switching())
            showCache();
        setStatus(WaitingForClock, QStringLiteral("正在等待系统时间同步"));
        m_recheck.start(m_config.clockCheckMs);
        return;
    }
    if (m_status != Ready && m_status != Failed)  // 自动刷新和重试时，界面保持原样
        setStatus(Loading);  // 要在 fetch() 之前：凭据有问题时会立即回调
    m_pending = 2;
    fetch("current", {}, &m_currentResult);
    // 比要显示的多一天：过了零点、还没刷新时也够 5 天
    fetch("daily", { { "days", QString::number(kForecastDays + 2) } }, &m_dailyResult);
}

void WeatherController::fetch(const char *kind, const QUrlQuery &query, QWeatherClient::Result *result)
{
    m_client.getWeather(kind, m_city, query, m_config.now(), [this, result, id = m_loadId](const QWeatherClient::Result &r) {
        if (id != m_loadId)
            return;  // 已经切换了城市
        *result = r;
        if (--m_pending == 0)
            onFinished();
    });
}

void WeatherController::onFinished()
{
    using Result = QWeatherClient::Result;
    const Result::Error error = std::max(m_currentResult.error, m_dailyResult.error);
    if (error != Result::None) {
        fail(error);
        return;
    }
    const QDateTime now = m_config.now();
    const CityStore::Weather weather { m_currentResult.body, now, m_dailyResult.body, now };
    if (!show(weather)) {
        fail(Result::Service);
        return;
    }
    m_store.saveWeather(m_city.id, weather);
    m_failures = 0;
    m_nextLoad = now.addSecs(kRefreshSecs);
    setStatus(Ready);
    m_temperatures.update(m_city, weather);
    m_temperatures.resume();
}

bool WeatherController::show(const CityStore::Weather &source)
{
    if (!source.isComplete())
        return false;
    const CurrentWeather weather = CurrentWeather::fromJson(source.current);
    const DailyForecast daily = DailyForecast::fromJson(source.daily);
    if (!weather.isValid() || !daily.isValid()) {
        qWarning("weather: unusable data, current %s, daily %s", weather.isValid() ? "ok" : "bad", daily.isValid() ? "ok" : "bad");
        return false;
    }
    m_shownCity = m_city;
    m_weather = weather;
    m_daily = daily;
    m_fetchedAt = source.fetchedAt();
    m_attributions = weather.attributions;
    for (const QString &attribution : daily.attributions) {
        if (!m_attributions.contains(attribution))
            m_attributions.append(attribution);
    }
    return true;
}

void WeatherController::fail(QWeatherClient::Result::Error error)
{
    using Result = QWeatherClient::Result;
    // 和风会冻结反复报错的账号，所以认证失败后不自动重试
    m_onlyManualRetry = error == Result::Unauthorized || error == Result::Forbidden;
    m_temperatures.onError(error);
    if (switching())
        showCache();
    switch (error) {
    case Result::MissingCredentials:
        setStatus(MissingCredentials, QStringLiteral("缺少和风凭据"));
        m_recheck.start(m_config.credentialsCheckMs);
        return;
    case Result::InvalidCredentials:
        setStatus(InvalidCredentials, QStringLiteral("和风凭据格式不对"));
        m_recheck.start(m_config.credentialsCheckMs);
        return;
    case Result::Unauthorized:
        setStatus(Failed, QStringLiteral("和风认证失败"));
        return;
    case Result::Forbidden:
        setStatus(Failed, QStringLiteral("和风额度或权限异常"));
        return;
    case Result::RateLimited:
        m_nextLoad = m_config.now().addSecs(kRefreshSecs);
        setStatus(Failed, QStringLiteral("请求过于频繁，请稍后再试"));
        return;
    case Result::Network:
    case Result::Service:
    case Result::None:
        break;
    }
    const bool early = m_failures < int(std::size(kRetrySecs));
    m_nextLoad = m_config.now().addSecs(early ? kRetrySecs[m_failures++] : kRefreshSecs);
    setStatus(Failed, error == Result::Network ? QStringLiteral("网络连接失败") : QStringLiteral("天气服务暂时不可用"));
}

void WeatherController::setStatus(Status status, const QString &message)
{
    m_status = status;
    m_message = message;
    notifyChanged();
}
