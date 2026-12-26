#include "city.h"

#include <QHash>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>

// 只留字母和数字，去掉声调，不分大小写："Xi'an" → "xian"
static QString simplified(const QString &text)
{
    QString result;
    for (const QChar c : text.normalized(QString::NormalizationForm_D)) {
        if (c.isLetterOrNumber())
            result += c;
    }
    return result.toCaseFolded();
}

struct PopularCity
{
    City city;
    QString initials;  // 拼音首字母
};

static const QVector<PopularCity> &popularCities()
{
    static const QVector<PopularCity> cities {
        { { "101010100", "北京", "Beijing", "北京", "北京市", "中国", 39.90, 116.41 }, "bj" },
        { { "101020100", "上海", "Shanghai", "上海", "上海市", "中国", 31.23, 121.47 }, "sh" },
        { { "101280101", "广州", "Guangzhou", "广州", "广东省", "中国", 23.13, 113.28 }, "gz" },
        { { "101280601", "深圳", "Shenzhen", "深圳", "广东省", "中国", 22.55, 114.09 }, "sz" },
        { { "101210101", "杭州", "Hangzhou", "杭州", "浙江省", "中国", 30.25, 120.21 }, "hz" },
        { { "101270101", "成都", "Chengdu", "成都", "四川省", "中国", 30.57, 104.07 }, "cd" },
        { { "101040100", "重庆", "Chongqing", "重庆", "重庆市", "中国", 29.56, 106.55 }, "cq" },
        { { "101200101", "武汉", "Wuhan", "武汉", "湖北省", "中国", 30.58, 114.30 }, "wh" },
        { { "101110101", "西安", "Xi'an", "西安", "陕西省", "中国", 34.34, 108.94 }, "xa" },
        { { "101190101", "南京", "Nanjing", "南京", "江苏省", "中国", 32.04, 118.77 }, "nj" },
    };
    return cities;
}

bool City::isDomestic() const { return country == QStringLiteral("中国"); }

bool City::matches(const QString &text) const
{
    const QString wanted = simplified(text);
    if (wanted.isEmpty())
        return false;
    if (std::any_of(wanted.begin(), wanted.end(), [](QChar c) { return c.script() == QChar::Script_Han; }))
        return simplified(name).contains(wanted);
    // 选过的热门城市在历史里，也要能用首字母找到，所以按 id 查
    for (const PopularCity &popular : popularCities()) {
        if (popular.city.id == id && popular.initials.startsWith(wanted))
            return true;
    }
    // 整个名称的开头，或者其中一个词的开头，如 New York 的 york
    for (const QString &candidate : { nameEn, name }) {
        if (simplified(candidate).startsWith(wanted))
            return true;
        const QStringList words = candidate.split(QRegularExpression(QStringLiteral("[\\s-]+")), Qt::SkipEmptyParts);
        if (std::any_of(words.begin(), words.end(), [&](const QString &word) { return simplified(word).startsWith(wanted); }))
            return true;
    }
    return false;
}

QString City::region() const
{
    QStringList parts;
    for (const QString &part : { isDomestic() ? QString() : country, adm1, adm2 }) {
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
    QVector<City> cities;
    for (const PopularCity &popular : popularCities())
        cities.append(popular.city);
    return cities;
}
