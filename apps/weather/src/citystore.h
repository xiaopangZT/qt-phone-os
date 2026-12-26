#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>

class QSqlDatabase;

// 应用数据目录里的 weather.db（SQLite）。目前只有天气缓存。
// 数据库损坏时改名成 weather.db.bak，再建一个新的；还是用不了时照常运行，只是不保存。
class CityStore
{
public:
    struct Weather
    {
        QJsonObject current;  // 和风的原始响应
        QJsonObject daily;
        QDateTime fetchedAt;  // 没有缓存时无效
    };

    explicit CityStore(const QString &dataDir);  // 空：不保存
    ~CityStore();
    CityStore(const CityStore &) = delete;
    CityStore &operator=(const CityStore &) = delete;

    Weather weather(const QString &cityId) const;
    void saveWeather(const QString &cityId, const Weather &weather);

private:
    enum OpenResult { Opened, Broken, Unavailable };
    OpenResult open(const QString &path);
    QSqlDatabase database() const;

    const QString m_connection;
};
