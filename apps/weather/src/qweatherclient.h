#pragma once

#include "city.h"
#include "jwtsigner.h"

#include <QDateTime>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QUrl>
#include <QUrlQuery>

#include <functional>

// 向和风发 GET 请求。日志里只写状态码和路径：错误文字可能带 API Host，不能用 QNetworkReply::errorString()。
class QWeatherClient
{
public:
    struct Result
    {
        // 按严重程度排列：几个请求一起失败时，以最大的为准
        enum Error {
            None,
            BadRequest,    // 400。城市搜索没有结果时也是它
            Service,       // 其他状态码（包括跳转），或返回的不是 JSON
            Network,       // 断网、超时、TLS 失败
            RateLimited,   // 429
            Forbidden,     // 403
            Unauthorized,  // 401
            MissingCredentials,
            InvalidCredentials,
            ClockNotSet,   // 系统时间还没同步，TLS 和 JWT 都会失败
        };
        Error error = None;
        static bool isAuthError(Error error) { return error == Unauthorized || error == Forbidden; }
        QJsonObject body;
    };
    using Callback = std::function<void(const Result &)>;

    // apiUrl 为空时用 https://<凭据里的 host>
    QWeatherClient(const QString &credentialsDir, const QUrl &apiUrl, int timeoutMs);

    static bool isClockSet(const QDateTime &now);

    // 凭据有问题或系统时间不对时立即回调，不发请求。对象销毁后不再回调。
    void get(const QString &path, const QUrlQuery &query, const QDateTime &now, const Callback &done);

    // 实时天气（kind 是 "current"）或每日预报（"daily"），时间是城市当地的
    void getWeather(const char *kind, const City &city, QUrlQuery query, const QDateTime &now, const Callback &done);
    // 搜索城市，text 可以是名称或城市 id，lang 是 "zh" 或 "en"
    void findCities(const QString &text, int count, const char *lang, const QDateTime &now, const Callback &done);

private:
    static Result toResult(QNetworkReply *reply);

    const QString m_credentialsDir;
    const QUrl m_apiUrl;
    const int m_timeoutMs;
    JwtSigner m_signer;
    QNetworkAccessManager m_nam;
};
