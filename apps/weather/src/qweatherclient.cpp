#include "qweatherclient.h"

#include <QDebug>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

QWeatherClient::QWeatherClient(const QString &credentialsDir, const QUrl &apiUrl, int timeoutMs)
    : m_credentialsDir(credentialsDir), m_apiUrl(apiUrl), m_timeoutMs(timeoutMs)
{
}

bool QWeatherClient::isClockSet(const QDateTime &now)
{
    static const QDateTime earliest(QDate(2026, 12, 1), QTime(0, 0), Qt::UTC);
    return now >= earliest;
}

void QWeatherClient::get(const QString &path, const QUrlQuery &query, const QDateTime &now, const Callback &done)
{
    if (!isClockSet(now)) {
        done({ Result::ClockNotSet, {} });
        return;
    }
    Credentials credentials;
    const Credentials::State state = Credentials::load(m_credentialsDir, &credentials);
    if (state != Credentials::Ok) {
        done({ state == Credentials::Missing ? Result::MissingCredentials : Result::InvalidCredentials, {} });
        return;
    }
    const QByteArray token = m_signer.token(credentials, now);
    if (token.isEmpty()) {
        done({ Result::InvalidCredentials, {} });
        return;
    }

    QUrl url = m_apiUrl;
    if (url.isEmpty()) {
        url.setScheme(QStringLiteral("https"));
        url.setHost(credentials.host);
    }
    url.setPath(path);
    url.setQuery(query);
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", "Bearer " + token);
    // 不跟随跳转，JWT 不会被带到别的域名
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    QNetworkReply *reply = m_nam.get(request);
    // 限制整个请求的时间。setTransferTimeout() 收到数据就重新计时，很慢的连接会一直等下去
    QTimer::singleShot(m_timeoutMs, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, done] {
        reply->deleteLater();
        done(toResult(reply));
    });
}

void QWeatherClient::getWeather(const char *kind, const City &city, QUrlQuery query, const QDateTime &now, const Callback &done)
{
    // 经纬度最多两位小数
    const QString path = QStringLiteral("/weather/v1/%1/%2/%3").arg(QLatin1String(kind))
                             .arg(city.latitude, 0, 'f', 2).arg(city.longitude, 0, 'f', 2);
    query.addQueryItem(QStringLiteral("localTime"), QStringLiteral("true"));
    query.addQueryItem(QStringLiteral("lang"), QStringLiteral("zh"));
    get(path, query, now, done);
}

void QWeatherClient::findCities(const QString &text, int count, const char *lang, const QDateTime &now, const Callback &done)
{
    QUrlQuery query;
    // 先编码：QUrlQuery 不会编码“+”和“%”
    query.addQueryItem(QStringLiteral("location"), QString::fromLatin1(QUrl::toPercentEncoding(text)));
    query.addQueryItem(QStringLiteral("number"), QString::number(count));
    query.addQueryItem(QStringLiteral("lang"), QLatin1String(lang));
    get(QStringLiteral("/geo/v2/city/lookup"), query, now, done);
}

QWeatherClient::Result QWeatherClient::toResult(QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
    if (status == 200 && reply->error() == QNetworkReply::NoError && doc.isObject())
        return { Result::None, doc.object() };

    qWarning("qweather: status %d, error %d, %s", status, int(reply->error()), qUtf8Printable(reply->url().path()));
    switch (status) {
    case 0: return { Result::Network, {} };
    case 200: return { reply->error() == QNetworkReply::NoError ? Result::Service : Result::Network, {} };
    case 400: return { Result::BadRequest, {} };
    case 401: return { Result::Unauthorized, {} };
    case 403: return { Result::Forbidden, {} };
    case 429: return { Result::RateLimited, {} };
    default: return { Result::Service, {} };
    }
}
