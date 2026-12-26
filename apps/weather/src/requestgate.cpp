#include "requestgate.h"

#include "refreshpolicy.h"

using Result = QWeatherClient::Result;

void RequestGate::onError(Result::Error error, const QDateTime &now)
{
    if (Result::isAuthError(error))
        m_authError = error;
    else if (error == Result::RateLimited)
        m_pausedUntil = now.addSecs(kRefreshSecs);
}

void RequestGate::resume() { m_authError = Result::None; }

Result::Error RequestGate::blockedBy(const QDateTime &now) const
{
    if (m_authError != Result::None)
        return m_authError;
    return m_pausedUntil.isValid() && now < m_pausedUntil ? Result::RateLimited : Result::None;
}
