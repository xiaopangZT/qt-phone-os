#pragma once

#include "condition.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

// 没有数据时显示的文字
inline const QString kNoData = QStringLiteral("--");

// 实时天气，已转成界面显示的文字。缺少的次要数据显示“--”。
struct CurrentWeather
{
    QString temperature;  // 整数，不带单位
    Condition condition;
    QString windDirection;
    QString windScale;
    QString humidity;
    QStringList attributions;
    int utcOffsetSecs = 0;  // 城市的时区偏移

    bool isValid() const { return !temperature.isEmpty(); }

    // 缺少温度、天气或时间时返回无效的对象
    static CurrentWeather fromJson(const QJsonObject &o);
};
