#include "citysearch.h"

#include <QJsonArray>
#include <QUrlQuery>

#include <algorithm>

using Result = QWeatherClient::Result;

static bool isLongEnough(const QString &text)
{
    int letters = 0;
    for (const QChar c : text) {
        if (c.script() == QChar::Script_Han)
            return true;
        letters += c.isLetter();
    }
    return letters >= 2;
}

static QVector<City> parseCities(const QJsonObject &body)
{
    QVector<City> cities;
    for (const QJsonValue &v : body["location"].toArray()) {
        const auto number = [&v](const char *key, bool *ok) { return v[QLatin1String(key)].toVariant().toDouble(ok); };
        bool ok[2];
        City city { v["id"].toString(), v["name"].toString(), QString(), v["adm2"].toString(), v["adm1"].toString(),
                    v["country"].toString(), number("lat", &ok[0]), number("lon", &ok[1]) };
        // 如“+08:00”
        const QDateTime offset = QDateTime::fromString(QStringLiteral("2000-01-01T00:00:00") + v["utcOffset"].toString(), Qt::ISODate);
        if (offset.isValid() && offset.timeSpec() == Qt::OffsetFromUTC)
            city.utcOffsetSecs = offset.offsetFromUtc();
        else if (offset.isValid() && offset.timeSpec() == Qt::UTC)
            city.utcOffsetSecs = 0;
        if (city.isValid() && ok[0] && ok[1])
            cities.append(city);
    }
    // 和风按自己的相关度排序，输入 bei 时奥地利的小镇在最前面
    std::stable_partition(cities.begin(), cities.end(), [](const City &c) { return c.isDomestic(); });
    return cities;
}

CitySearch::CitySearch(QWeatherClient &client, Clock now, int delayMs, std::function<void()> changed)
    : m_client(client), m_now(std::move(now)), m_changed(std::move(changed))
{
    m_pause.setSingleShot(true);
    m_pause.setInterval(delayMs);
    QObject::connect(&m_pause, &QTimer::timeout, &m_pause, [this] { search(); });
}

void CitySearch::setText(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed == m_text)
        return;
    m_text = trimmed;
    ++m_searchId;
    m_results.clear();
    m_error = Result::None;
    if (isLongEnough(m_text)) {
        m_state = Searching;
        m_pause.start();
    } else {
        m_state = Idle;
        m_pause.stop();
    }
    m_changed();
}

void CitySearch::search()
{
    if (const Error blocked = m_gate.blockedBy(m_now())) {
        finish(blocked);
        return;
    }
    m_client.findCities(m_text, 20, "zh", m_now(), [this, id = m_searchId](const Result &result) {
        m_gate.onError(result.error, m_now());
        if (id != m_searchId)
            return;
        // 没有结果时，和风返回 400
        finish(result.error == Result::BadRequest ? Result::None : result.error, parseCities(result.body));
    });
}

void CitySearch::finish(Error error, const QVector<City> &results)
{
    m_state = Finished;
    m_error = error;
    m_results = results;
    m_changed();
}

void CitySearch::findEnglishName(const City &city, const std::function<void(const QString &)> &done)
{
    if (m_gate.blockedBy(m_now()))
        return;
    m_client.findCities(city.id, 1, "en", m_now(), [this, id = city.id, done](const Result &result) {
        m_gate.onError(result.error, m_now());
        for (const City &found : parseCities(result.body)) {
            if (found.id == id)
                done(found.name);
        }
    });
}
