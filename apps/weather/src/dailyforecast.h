#pragma once

#include "condition.h"

#include <QDateTime>
#include <QJsonObject>
#include <QStringList>
#include <QVector>

// 每日预报，从今天开始。日期和时间都是城市当地的。
struct DailyForecast
{
    struct Day
    {
        QDate date;
        QDateTime start;  // 当地零点，带当天的时区偏移
        double low = 0;
        double high = 0;
        QDateTime sunrise;  // 极昼、极夜时无效
        QDateTime sunset;   // 极圈附近的夏天可能在零点后，这时早于 sunrise
        Condition daytime;  // 可能没有
        Condition nighttime;

        bool isValid() const { return date.isValid(); }
        // time 要在这一天里；没有日出日落时按当地 6:00–18:00 算白天
        bool isNightAt(const QDateTime &time) const;
    };
    QVector<Day> days;
    QStringList attributions;

    bool isValid() const { return !days.isEmpty(); }
    Day dayAt(const QDateTime &time) const;  // time 所在的那一天；没有时返回无效的
    // 没有 time 那一天的预报时，按时区偏移和 6:00–18:00 判断
    bool isNightAt(const QDateTime &time, int utcOffsetSecs) const;
    QVector<Day> daysAfter(const QDate &date, int count) const;

    static DailyForecast fromJson(const QJsonObject &o);
};
