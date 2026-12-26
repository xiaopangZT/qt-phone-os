#pragma once

#include "city.h"

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

class QSqlDatabase;
class QSqlQuery;

// 应用数据目录里的 settings.ini（当前城市）和 weather.db（SQLite：历史城市和天气缓存）。
// 数据库损坏时改名成 weather.db.bak，再建一个新的；还是用不了时改用内存里的，照常运行，只是退出后不保留。
class CityStore
{
public:
    // 和风的原始响应和获取时间。只有列表温度的城市没有每日预报
    struct Weather
    {
        QJsonObject current;
        QDateTime currentAt;
        QJsonObject daily;
        QDateTime dailyAt;

        bool isComplete() const { return !current.isEmpty() && !daily.isEmpty(); }
        QDateTime fetchedAt() const { return qMin(currentAt, dailyAt); }
    };

    explicit CityStore(const QString &dataDir);  // 空：只存在内存里
    ~CityStore();
    CityStore(const CityStore &) = delete;
    CityStore &operator=(const CityStore &) = delete;

    City currentCity() const;  // 没有保存过时是 City::initial()
    void setCurrentCity(const City &city);

    QVector<City> history() const;  // 最近选的在最前
    void addToHistory(const City &city, const QDateTime &selectedAt);  // 排到最前；最多留 20 个
    void setEnglishName(const QString &cityId, const QString &name);
    void removeFromHistory(const QString &cityId);

    Weather weather(const QString &cityId) const;
    void saveWeather(const QString &cityId, const Weather &weather);  // 空的部分保持原样
    void pruneWeather(const QStringList &cityIdsToKeep);

private:
    enum OpenResult { Opened, Broken, Unavailable };
    OpenResult open(const QString &path);
    bool openFile(const QString &dataDir);
    void commit(bool ok, const QSqlQuery &query);
    QSqlDatabase database() const;

    const QString m_settingsFile;  // 空：不保存
    const QString m_connection;
};
