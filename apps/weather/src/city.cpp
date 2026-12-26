#include "city.h"

#include <QStringList>

QString City::region() const
{
    QStringList parts;
    for (const QString &part : { country == QStringLiteral("中国") ? QString() : country, adm1, adm2 }) {
        if (!part.isEmpty() && part != name && !parts.contains(part))
            parts.append(part);
    }
    return parts.join(QLatin1Char(' '));
}

City City::initial()
{
    return { "101280102", "广州番禺", "Panyu", "广州", "广东省", "中国", 22.94, 113.36 };
}

QVector<City> City::popular()
{
    return {
        { "101010100", "北京", "Beijing", "北京", "北京市", "中国", 39.90, 116.41 },
        { "101020100", "上海", "Shanghai", "上海", "上海市", "中国", 31.23, 121.47 },
        { "101280101", "广州", "Guangzhou", "广州", "广东省", "中国", 23.13, 113.28 },
        { "101280601", "深圳", "Shenzhen", "深圳", "广东省", "中国", 22.55, 114.09 },
        { "101210101", "杭州", "Hangzhou", "杭州", "浙江省", "中国", 30.25, 120.21 },
        { "101270101", "成都", "Chengdu", "成都", "四川省", "中国", 30.57, 104.07 },
        { "101040100", "重庆", "Chongqing", "重庆", "重庆市", "中国", 29.56, 106.55 },
        { "101200101", "武汉", "Wuhan", "武汉", "湖北省", "中国", 30.58, 114.30 },
        { "101110101", "西安", "Xi'an", "西安", "陕西省", "中国", 34.34, 108.94 },
        { "101190101", "南京", "Nanjing", "南京", "江苏省", "中国", 32.04, 118.77 },
    };
}
