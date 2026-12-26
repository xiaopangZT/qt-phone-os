#pragma once

#include "credentials.h"

#include <QDateTime>

// 签发和风要求的 JWT（EdDSA）。有效期 15 分钟，到期前 1 分钟重新签发。
class JwtSigner
{
public:
    // 私钥不可用时返回空
    QByteArray token(const Credentials &credentials, const QDateTime &now);

private:
    Credentials m_credentials;
    QByteArray m_token;
    qint64 m_issuedAt = 0;
};
