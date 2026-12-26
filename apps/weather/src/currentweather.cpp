#include "currentweather.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QSet>

#include <cmath>

static const QString kNoData = QStringLiteral("--");

static QString iconName(const QString &code)
{
    // 与 icons/weather/ 里的文件一一对应
    static const QSet<QString> known = [] {
        QSet<QString> codes;
        const int ranges[][2] = { { 100, 104 }, { 150, 153 }, { 300, 318 }, { 350, 351 }, { 399, 410 }, { 456, 457 },
                                  { 499, 504 }, { 507, 515 }, { 900, 901 } };
        for (const auto &range : ranges) {
            for (int code = range[0]; code <= range[1]; ++code)
                codes.insert(QString::number(code));
        }
        return codes;
    }();
    return known.contains(code) ? code : QStringLiteral("999");
}

static QString windDirectionName(const QString &compass)
{
    // 16 方位并成 8 方位：nne、ene 都算东北
    static const QHash<QString, QString> names {
        { "n", "北风" }, { "nne", "东北风" }, { "ne", "东北风" }, { "ene", "东北风" },
        { "e", "东风" }, { "ese", "东南风" }, { "se", "东南风" }, { "sse", "东南风" },
        { "s", "南风" }, { "ssw", "西南风" }, { "sw", "西南风" }, { "wsw", "西南风" },
        { "w", "西风" }, { "wnw", "西北风" }, { "nw", "西北风" }, { "nnw", "西北风" },
        { "none", "无风" }, { "vrb", "风向不定" },
    };
    return names.value(compass, kNoData);
}

CurrentWeather CurrentWeather::fromJson(const QJsonObject &o)
{
    const QJsonValue temperature = o["temperature"]["value"];
    const QJsonObject condition = o["condition"].toObject();
    const QDateTime time = QDateTime::fromString(o["validTime"].toString(), Qt::ISODate);
    const QString text = condition["text"].toString();
    if (!temperature.isDouble() || text.isEmpty() || !time.isValid())
        return {};

    CurrentWeather w;
    w.temperature = QString::number(std::lround(temperature.toDouble()));
    w.condition = text;
    w.icon = iconName(condition["code"].toVariant().toString());
    const QJsonObject wind = o["wind"].toObject();
    w.windDirection = windDirectionName(wind["direction"]["compass"].toString());
    w.windScale = wind["scale"].isDouble() ? QStringLiteral("%1 级").arg(wind["scale"].toInt()) : kNoData;
    const QJsonValue humidity = o["humidity"];
    w.humidity = humidity.isDouble() ? QStringLiteral("%1%").arg(std::lround(humidity.toDouble() * 100)) : kNoData;
    for (const QJsonValue &v : o["metadata"]["attributions"].toArray())
        w.attributions.append(v.toString());
    w.utcOffsetSecs = time.offsetFromUtc();
    return w;
}
