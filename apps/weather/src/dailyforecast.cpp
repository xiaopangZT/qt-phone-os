#include "dailyforecast.h"

#include <QJsonArray>

DailyForecast::Day DailyForecast::day(const QDate &date) const
{
    for (const Day &d : days) {
        if (d.date == date)
            return d;
    }
    return {};
}

QVector<DailyForecast::Day> DailyForecast::daysAfter(const QDate &date, int count) const
{
    QVector<Day> result;
    for (const Day &d : days) {
        if (d.date > date && result.size() < count)
            result.append(d);
    }
    return result;
}

DailyForecast DailyForecast::fromJson(const QJsonObject &o)
{
    const auto time = [](const QJsonValue &v) { return QDateTime::fromString(v.toString(), Qt::ISODate); };
    DailyForecast forecast;
    for (const QJsonValue &v : o["days"].toArray()) {
        Day d;
        d.date = time(v["forecastStartTime"]).date();  // 响应自带时区偏移，这就是当地日期
        d.sunrise = time(v["astro"]["sunrise"]);
        d.sunset = time(v["astro"]["sunset"]);
        d.daytime = Condition::fromJson(v["daytime"]["condition"]);
        d.nighttime = Condition::fromJson(v["nighttime"]["condition"]);
        const QJsonValue low = v["temperatureMin"]["value"];
        const QJsonValue high = v["temperatureMax"]["value"];
        if (!d.date.isValid() || !low.isDouble() || !high.isDouble() || !d.daytime.isValid() || !d.nighttime.isValid())
            continue;
        d.low = low.toDouble();
        d.high = high.toDouble();
        forecast.days.append(d);
    }
    for (const QJsonValue &v : o["metadata"]["attributions"].toArray())
        forecast.attributions.append(v.toString());
    return forecast;
}
