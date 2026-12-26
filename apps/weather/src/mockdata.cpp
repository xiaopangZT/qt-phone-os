#include "mockdata.h"

#include <QDebug>
#include <QHash>
#include <QJsonArray>

namespace {

struct Scene
{
    const char *text;
    const char *code;
    double temperature;
    bool night;
};

Scene find(const QString &name)
{
    static const QHash<QString, Scene> scenes {
        { "sunny", { "晴", "100", 26.4, false } },
        { "cloudy", { "阴", "104", 17.2, false } },
        { "rain", { "中雨", "306", 19.8, false } },
        { "snow", { "大雪", "402", -6.3, false } },
        { "haze", { "中度霾", "511", 9.1, false } },
        { "night", { "晴", "100", 15.5, true } },
        { "rain_night", { "雷阵雨", "302", 22.7, true } },
        { "snow_night", { "小雪", "400", -18.4, true } },
        { "long_text", { "大暴雨到特大暴雨", "317", 28.9, false } },
    };
    if (!scenes.contains(name))
        qWarning("weather: unknown mock scene, using sunny");
    return scenes.value(name, scenes.value(QStringLiteral("sunny")));
}

const QDate kToday(2026, 12, 26);

QString localTime(const QDate &date, const char *time)
{
    return date.toString(Qt::ISODate) + QLatin1Char('T') + QLatin1String(time) + QStringLiteral("+08:00");
}

QJsonObject condition(const char *text, const char *code) { return { { "text", text }, { "code", code } }; }

QJsonObject metadata()
{
    return { { "attributions", QJsonArray { "https://developer.qweather.com/attribution.html" } } };
}

} // namespace

QDateTime MockData::now(const QString &scene)
{
    return QDateTime::fromString(localTime(kToday, find(scene).night ? "21:30" : "14:00"), Qt::ISODate);
}

QJsonObject MockData::current(const QString &name)
{
    const Scene scene = find(name);
    return {
        { "metadata", metadata() },
        { "validTime", now(name).toString(Qt::ISODate) },
        { "condition", condition(scene.text, scene.code) },
        { "temperature", QJsonObject { { "value", scene.temperature } } },
        { "humidity", 0.65 },
        { "wind", QJsonObject { { "direction", QJsonObject { { "compass", "ne" } } }, { "scale", 3 } } },
    };
}

QJsonObject MockData::daily(const QString &name)
{
    const Scene scene = find(name);
    const struct { double low, high; const char *text, *code; } offsets[] = {
        { -5, 2, scene.text, scene.code }, { -7, 1, "多云", "101" }, { -4, 4, scene.text, scene.code }, { -9, -2, "小雨", "305" },
        { -6, 3, "阴", "104" }, { -3, 6, scene.text, scene.code }, { -5, 2, "晴", "100" },
    };
    QJsonArray days;
    for (int i = 0; i < 7; ++i) {
        const QDate date = kToday.addDays(i);
        const auto &day = offsets[i];
        const auto &night = offsets[(i + 2) % 7];
        days.append(QJsonObject {
            { "forecastStartTime", localTime(date, "00:00") },
            { "astro", QJsonObject { { "sunrise", localTime(date, "07:05") }, { "sunset", localTime(date, "17:48") } } },
            { "temperatureMin", QJsonObject { { "value", scene.temperature + day.low } } },
            { "temperatureMax", QJsonObject { { "value", scene.temperature + day.high } } },
            { "daytime", QJsonObject { { "condition", condition(day.text, day.code) } } },
            { "nighttime", QJsonObject { { "condition", condition(night.text, night.code) } } },
        });
    }
    return { { "metadata", metadata() }, { "days", days } };
}
