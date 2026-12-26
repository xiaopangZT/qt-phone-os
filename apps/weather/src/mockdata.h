#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>

// 内置的模拟数据，用来看界面和截图（环境变量 PHONE_WEATHER_MOCK）。格式和真实响应一样。
// 场景：sunny、cloudy、rain、snow、haze、night、rain_night、snow_night、long_text（最长的天气文字）。
// 不认识的场景当作 sunny。
namespace MockData {
QDateTime now(const QString &scene);  // 场景里的当前时间，白天或夜里
QJsonObject current(const QString &scene);
QJsonObject daily(const QString &scene);
}
