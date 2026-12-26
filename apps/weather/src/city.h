#pragma once

#include <QString>
#include <QVector>

// 和风的城市资料
struct City
{
    QString id;
    QString name;
    QString nameEn;  // 可以为空
    QString adm2;    // 上级行政区，如“广州”
    QString adm1;    // 再上一级，如“广东省”
    QString country;
    double latitude = 0;
    double longitude = 0;
    int utcOffsetSecs = 8 * 3600;  // 还没有天气数据时，用来算当地日期

    bool isValid() const { return !id.isEmpty() && !name.isEmpty(); }
    QString region() const;  // 列表里显示的上级行政区，用来区分同名城市

    static City initial();          // 第一次启动时的城市
    static QVector<City> popular();  // 内置的热门城市
};
