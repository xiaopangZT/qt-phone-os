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
        double low = 0;
        double high = 0;
        QDateTime sunrise;  // 极昼、极夜时无效
        QDateTime sunset;
        Condition daytime;
        Condition nighttime;
    };
    QVector<Day> days;
    QStringList attributions;

    bool isValid() const { return !days.isEmpty(); }
    Day day(const QDate &date) const;                      // 没有这一天时 date 无效
    QVector<Day> daysAfter(const QDate &date, int count) const;

    static DailyForecast fromJson(const QJsonObject &o);
};
