#pragma once

#include "qweatherclient.h"

#include <QDateTime>

// 决定附带的请求（列表温度、城市搜索）还能不能发，避免反复报错。主界面的请求有自己的重试安排，
// 不受这里限制，但结果也通知这里。
// 认证失败后一直不能发，直到 resume()；429 之后停 30 分钟。
class RequestGate
{
public:
    void onError(QWeatherClient::Result::Error error, const QDateTime &now);
    void resume();  // 认证又成功了
    QWeatherClient::Result::Error blockedBy(const QDateTime &now) const;  // None：可以发

private:
    QWeatherClient::Result::Error m_authError = QWeatherClient::Result::None;
    QDateTime m_pausedUntil;
};
