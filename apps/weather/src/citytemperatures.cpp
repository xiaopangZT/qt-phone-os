#include "citytemperatures.h"

static constexpr int kMaxRunning = 4;
static constexpr int kKeepSecs = 30 * 60;
static constexpr int kRetrySecs = 60;       // 某个城市失败后，隔多久再试
static constexpr int kMaxAgeSecs = 60 * 60;  // 列表里不写更新时间，所以太旧的不显示

CityTemperatures::CityTemperatures(QWeatherClient &client, CityStore &store, Clock now, std::function<void()> changed)
    : m_client(client), m_store(store), m_now(std::move(now)), m_changed(std::move(changed))
{
}

CityTemperatures::Entry &CityTemperatures::entry(const City &city) const
{
    auto it = m_entries.find(city.id);
    if (it == m_entries.end()) {
        const CityStore::Weather cached = m_store.weather(city.id);
        it = m_entries.insert(city.id, { CurrentWeather::fromJson(cached.current), DailyForecast::fromJson(cached.daily), cached.currentAt });
    }
    return *it;
}

// 时钟可能往回拨过，所以都用时间差的绝对值
static bool isWithin(const QDateTime &time, const QDateTime &now, int secs) { return time.isValid() && qAbs(time.secsTo(now)) < secs; }

const CityTemperatures::Entry *CityTemperatures::fresh(const City &city) const
{
    const Entry &e = entry(city);
    return e.current.isValid() && isWithin(e.fetchedAt, m_now(), kMaxAgeSecs + 1) ? &e : nullptr;
}

QString CityTemperatures::temperature(const City &city) const
{
    const Entry *e = fresh(city);
    return e ? e->current.temperature : kNoData;
}

QString CityTemperatures::icon(const City &city) const
{
    const Entry *e = fresh(city);
    return e ? e->current.condition.icon(e->daily.isNightAt(m_now(), e->current.utcOffsetSecs)) : QString();
}

QStringList CityTemperatures::attributions() const
{
    QStringList list;
    for (const City &city : m_visible) {
        if (const Entry *e = fresh(city))
            list += e->current.attributions;
    }
    list.removeDuplicates();
    return list;
}

void CityTemperatures::setVisible(const QVector<City> &cities)
{
    m_visible = cities;
    refresh();
}

bool CityTemperatures::needsFetch(const City &city) const
{
    const Entry &e = entry(city);
    return !e.loading && !isWithin(e.fetchedAt, m_now(), kKeepSecs) && !isWithin(e.triedAt, m_now(), kRetrySecs);
}

void CityTemperatures::refresh()
{
    for (const City &city : QVector<City>(m_visible)) {
        const bool paused = m_pausedUntil.isValid() && m_now() < m_pausedUntil;
        if (m_running >= kMaxRunning || m_stopped || paused)
            return;
        if (needsFetch(city))
            fetch(city);
    }
}

void CityTemperatures::fetch(const City &city)
{
    ++m_running;
    entry(city).loading = true;
    // 凭据有问题时会立即回调
    m_client.getWeather("current", city, {}, m_now(), [this, city](const QWeatherClient::Result &result) {
        --m_running;
        Entry &e = entry(city);
        e.loading = false;
        e.triedAt = m_now();
        if (result.error == QWeatherClient::Result::None && CurrentWeather::fromJson(result.body).isValid()) {
            const CityStore::Weather weather { result.body, m_now(), {}, {} };
            m_store.saveWeather(city.id, weather);
            update(city, weather);
        } else {
            onError(result.error);
        }
        refresh();
    });
}

void CityTemperatures::update(const City &city, const CityStore::Weather &weather)
{
    Entry &e = entry(city);
    e.current = CurrentWeather::fromJson(weather.current);
    e.fetchedAt = weather.currentAt;
    if (!weather.daily.isEmpty())
        e.daily = DailyForecast::fromJson(weather.daily);
    m_changed();
}

void CityTemperatures::onError(QWeatherClient::Result::Error error)
{
    using Result = QWeatherClient::Result;
    if (error == Result::Unauthorized || error == Result::Forbidden)
        m_stopped = true;
    else if (error == Result::RateLimited)
        m_pausedUntil = m_now().addSecs(kKeepSecs);
}

void CityTemperatures::resume()
{
    m_stopped = false;
    refresh();
}
