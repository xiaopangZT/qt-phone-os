#include "condition.h"

#include <QHash>
#include <QJsonObject>
#include <QSet>
#include <QVariant>

// 有夜间样式的代码：白天 → 夜间
static const QHash<QString, QString> &nightCodes()
{
    static const QHash<QString, QString> codes {
        { "100", "150" }, { "101", "151" }, { "102", "152" }, { "103", "153" },
        { "300", "350" }, { "301", "351" }, { "406", "456" }, { "407", "457" },
    };
    return codes;
}

static bool isKnown(const QString &code)
{
    // 与 icons/weather/ 里白天的图标一一对应
    static const QSet<QString> known = [] {
        QSet<QString> codes;
        const int ranges[][2] = { { 100, 104 }, { 300, 318 }, { 399, 410 }, { 499, 504 }, { 507, 515 }, { 900, 901 } };
        for (const auto &range : ranges) {
            for (int code = range[0]; code <= range[1]; ++code)
                codes.insert(QString::number(code));
        }
        return codes;
    }();
    return known.contains(code);
}

Condition Condition::fromJson(const QJsonValue &v)
{
    const QString raw = v["code"].toVariant().toString();
    const QString code = nightCodes().key(raw, raw);
    return { v["text"].toString(), isKnown(code) ? code : QStringLiteral("999") };
}

QString Condition::icon(bool night) const
{
    return night ? nightCodes().value(code, code) : code;
}

Condition::Kind Condition::kind() const
{
    switch (code.at(0).toLatin1()) {
    case '3': return Rain;
    case '4': return Snow;
    case '5': return Haze;
    }
    static const QSet<QString> clear { "100", "102", "103", "900" };
    return clear.contains(code) ? Clear : Cloudy;
}
