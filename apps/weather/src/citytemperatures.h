#pragma once

#include "city.h"
#include "citystore.h"
#include "currentweather.h"
#include "dailyforecast.h"
#include "qweatherclient.h"

#include <QDateTime>
#include <QHash>
#include <QVector>

#include <functional>

// 城市列表里每个城市的温度和图标。和风没有批量接口，要一个个请求，
// 所以只请求看得见的，最多同时 4 个，30 分钟内不重复请求。
class CityTemperatures
{
public:
    using Clock = std::function<QDateTime()>;

    CityTemperatures(QWeatherClient &client, CityStore &store, Clock now, std::function<void()> changed);

    QString temperature(const City &city) const;  // 没有或太旧时是“--”
    QString icon(const City &city) const;         // 没有或太旧时为空
    QStringList attributions() const;

    void setVisible(const QVector<City> &cities);
    void refresh();  // 请求看得见的城市里缺少或过期的

    // 主界面也会请求同一个接口，结果和错误都通知这里
    void update(const City &city, const CityStore::Weather &weather);
    void onError(const QWeatherClient::Result &result);  // 认证失败后不再请求，直到 resume()；429 时停 30 分钟
    void resume();

private:
    struct Entry
    {
        CurrentWeather current;
        DailyForecast daily;  // 只有打开过的城市才有，用来判断昼夜
        QDateTime fetchedAt;
        QDateTime triedAt;
        int failures = 0;
        bool loading = false;
    };

    Entry &entry(const City &city) const;
    const Entry *fresh(const City &city) const;
    bool needsFetch(const City &city) const;
    void fetch(const City &city);

    QWeatherClient &m_client;
    CityStore &m_store;
    const Clock m_now;
    const std::function<void()> m_changed;
    QVector<City> m_visible;
    mutable QHash<QString, Entry> m_entries;  // 第一次用到时从缓存里读
    int m_running = 0;
    bool m_stopped = false;
    QDateTime m_pausedUntil;
};
