#pragma once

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
        enum Error {
            None,
            MissingCredentials,
            InvalidCredentials,
            Network,       // 断网、超时、TLS 失败
            Unauthorized,  // 401
            Forbidden,     // 403
            RateLimited,   // 429
            Service,       // 其他状态码（包括跳转），或返回的不是 JSON
        };
        Error error = None;
        QJsonObject body;
    };
    using Callback = std::function<void(const Result &)>;

    // apiUrl 为空时用 https://<凭据里的 host>
    QWeatherClient(const QString &credentialsDir, const QUrl &apiUrl, int timeoutMs);

    // 凭据有问题时立即回调，不发请求。对象销毁后不再回调。
    void get(const QString &path, const QUrlQuery &query, const QDateTime &now, const Callback &done);

private:
    static Result toResult(QNetworkReply *reply);

    const QString m_credentialsDir;
    const QUrl m_apiUrl;
    const int m_timeoutMs;
    JwtSigner m_signer;
    QNetworkAccessManager m_nam;
};
