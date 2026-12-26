#include "jwtsigner.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <openssl/evp.h>
#include <openssl/pem.h>

#include <memory>

static constexpr int kLifetimeSecs = 15 * 60;
static constexpr int kBackdateSecs = 30;  // 容忍板子的时间比服务器快一点
static constexpr int kRenewBeforeSecs = 60;

static QByteArray base64Url(const QByteArray &data)
{
    return data.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

static QByteArray sign(const QByteArray &pem, const QByteArray &message)
{
    const std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new_mem_buf(pem.constData(), pem.size()), &BIO_free);
    // 私钥有密码时直接失败，不在终端上询问
    const auto noPassword = [](char *, int, int, void *) { return -1; };
    const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(
        PEM_read_bio_PrivateKey(bio.get(), nullptr, noPassword, nullptr), &EVP_PKEY_free);
    if (!key || EVP_PKEY_base_id(key.get()) != EVP_PKEY_ED25519)
        return QByteArray();

    const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
    size_t size = 64;  // Ed25519 签名固定 64 字节
    QByteArray signature(int(size), Qt::Uninitialized);
    if (EVP_DigestSignInit(ctx.get(), nullptr, nullptr, nullptr, key.get()) != 1
        || EVP_DigestSign(ctx.get(), reinterpret_cast<uchar *>(signature.data()), &size,
                          reinterpret_cast<const uchar *>(message.constData()), size_t(message.size())) != 1)
        return QByteArray();
    return signature;
}

QByteArray JwtSigner::token(const Credentials &credentials, const QDateTime &now)
{
    const qint64 time = now.toSecsSinceEpoch();
    const bool fresh = time >= m_issuedAt && time < m_issuedAt + kLifetimeSecs - kRenewBeforeSecs;
    if (!m_token.isEmpty() && fresh && credentials == m_credentials)
        return m_token;

    const QJsonObject header { { "alg", "EdDSA" }, { "kid", QString::fromLatin1(credentials.kid) } };
    QJsonObject payload { { "sub", QString::fromLatin1(credentials.sub) },
                          { "iat", time - kBackdateSecs },
                          { "exp", time - kBackdateSecs + kLifetimeSecs } };
    if (!credentials.iss.isEmpty())
        payload.insert(QStringLiteral("iss"), QString::fromLatin1(credentials.iss));

    const QByteArray message = base64Url(QJsonDocument(header).toJson(QJsonDocument::Compact)) + '.'
        + base64Url(QJsonDocument(payload).toJson(QJsonDocument::Compact));
    const QByteArray signature = sign(credentials.privateKeyPem, message);
    m_token = signature.isEmpty() ? QByteArray() : message + '.' + base64Url(signature);
    m_issuedAt = time - kBackdateSecs;
    m_credentials = credentials;
    return m_token;
}
