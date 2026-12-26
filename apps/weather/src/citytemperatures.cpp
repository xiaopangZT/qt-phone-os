#include "citytemperatures.h"

#include "refreshpolicy.h"

static constexpr int kMaxRunning = 4;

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
    return e.current.isValid() && isWithin(e.fetchedAt, m_now(), kStaleSecs + 1) ? &e : nullptr;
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
    if (m_visible.isEmpty()) {  // 刚打开面板：之前失败过的，重试间隔从最短的开始
        for (Entry &e : m_entries)
            e.failures = qMin(e.failures, 1);
    }
    m_visible = cities;
    refresh();
}

bool CityTemperatures::needsFetch(const City &city) const
{
    const Entry &e = entry(city);
    return !e.loading && !isWithin(e.fetchedAt, m_now(), kRefreshSecs) && !(e.failures > 0 && isWithin(e.triedAt, m_now(), retryDelaySecs(e.failures)));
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
        ++e.failures;  // 成功时由 update() 清零
        if (result.error == QWeatherClient::Result::None && CurrentWeather::fromJson(result.body).isValid()) {
            const CityStore::Weather weather { result.body, m_now(), {}, {} };
            m_store.saveWeather(city.id, weather);
            update(city, weather);
        } else {
            onError(result);
        }
        refresh();
    });
}

void CityTemperatures::update(const City &city, const CityStore::Weather &weather)
{
    Entry &e = entry(city);
    e.current = CurrentWeather::fromJson(weather.current);
    e.fetchedAt = weather.currentAt;
    e.failures = 0;
    if (!weather.daily.isEmpty())
        e.daily = DailyForecast::fromJson(weather.daily);
    m_changed();
}

void CityTemperatures::onError(const QWeatherClient::Result &result)
{
    if (result.isAuthError())
        m_stopped = true;
    else if (result.error == QWeatherClient::Result::RateLimited)
        m_pausedUntil = m_now().addSecs(kRefreshSecs);
}

void CityTemperatures::resume()
{
    m_stopped = false;
    refresh();
}
