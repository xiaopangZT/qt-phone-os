#pragma once

#include <QJsonValue>
#include <QString>

// 天气现象。code 统一成白天的代码，不认识的是 999；夜间样式由 icon() 决定。
struct Condition
{
    enum Kind { Clear, Cloudy, Rain, Snow, Haze };

    QString text;
    QString code;

    bool isValid() const { return !text.isEmpty(); }
    QString icon(bool night) const;  // icons/weather/ 里的文件名，不带后缀
    Kind kind() const;               // 决定背景

    static Condition fromJson(const QJsonValue &v);
};
