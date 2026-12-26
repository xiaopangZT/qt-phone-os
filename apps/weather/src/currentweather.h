#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

// 实时天气，已转成界面显示的文字。缺少的次要数据显示“--”。
struct CurrentWeather
{
    QString temperature;  // 整数，不带单位
    QString condition;
    QString icon;  // 天气图标名：和风天气代码，不认识的代码是 999
    QString windDirection;
    QString windScale;
    QString humidity;
    QStringList attributions;
    int utcOffsetSecs = 0;  // 城市的时区偏移

    bool isValid() const { return !temperature.isEmpty(); }

    // 缺少温度、天气或时间时返回无效的对象
    static CurrentWeather fromJson(const QJsonObject &o);
};
