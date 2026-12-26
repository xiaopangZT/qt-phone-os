#include "dailyforecast.h"

#include <QJsonArray>

bool DailyForecast::Day::isNightAt(const QDateTime &time) const
{
    if (sunrise.isValid() && sunset.isValid()) {
        if (sunset < sunrise)  // 日落在零点后：只有日落到日出之间是夜里
            return time >= sunset && time < sunrise;
        return time < sunrise || time >= sunset;
    }
    const int hour = time.toOffsetFromUtc(start.offsetFromUtc()).time().hour();
    return hour < 6 || hour >= 18;
}

DailyForecast::Day DailyForecast::dayAt(const QDateTime &time) const
{
    // 按每天自己的零点判断，这样两天之间时区偏移变了（夏令时）也对
    for (int i = days.size() - 1; i >= 0; --i) {
        const Day &d = days.at(i);
        if (time < d.start)
            continue;
        const bool hasNext = i + 1 < days.size() && days.at(i + 1).date == d.date.addDays(1);
        return hasNext || time < d.start.addDays(1) ? d : Day();
    }
    return {};
}

bool DailyForecast::isNightAt(const QDateTime &time, int utcOffsetSecs) const
{
    Day day = dayAt(time);
    if (!day.isValid())
        day.start = time.toOffsetFromUtc(utcOffsetSecs);
    return day.isNightAt(time);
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
        d.start = time(v["forecastStartTime"]);  // 响应自带时区偏移，所以它的日期就是当地日期
        d.date = d.start.date();
        d.sunrise = time(v["astro"]["sunrise"]);
        d.sunset = time(v["astro"]["sunset"]);
        d.daytime = Condition::fromJson(v["daytime"]["condition"]);
        d.nighttime = Condition::fromJson(v["nighttime"]["condition"]);
        const QJsonValue low = v["temperatureMin"]["value"];
        const QJsonValue high = v["temperatureMax"]["value"];
        if (!d.date.isValid() || !low.isDouble() || !high.isDouble())
            continue;
        d.low = low.toDouble();
        d.high = high.toDouble();
        forecast.days.append(d);
    }
    for (const QJsonValue &v : o["metadata"]["attributions"].toArray())
        forecast.attributions.append(v.toString());
    return forecast;
}
