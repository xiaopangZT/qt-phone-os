#include "otaclient.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>

OtaClient::OtaClient(QObject *parent) : QObject(parent)
{
    m_next.setSingleShot(true);
    connect(&m_next, &QTimer::timeout, this, [this] { m_polling ? poll() : query(); });
}

void OtaClient::start(const Identity &identity)
{
    stop();
    m_identity = identity;
    m_running = true;
    query();
}

void OtaClient::stop()
{
    m_running = false;
    m_next.stop();
    if (QNetworkReply *reply = m_reply) {
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

QUrl OtaClient::activateUrl(const QUrl &otaUrl)
{
    QUrl url = otaUrl;
    url.setPath(url.path() + (url.path().endsWith('/') ? "activate" : "/activate"));
    return url;
}

QNetworkReply *OtaClient::post(const QUrl &url, const QByteArray &body)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Activation-Version", "1");
    request.setRawHeader("User-Agent", "taishanpi-rk3566/" + m_identity.appVersion.toLatin1());
    request.setRawHeader("Device-Id", m_identity.deviceId.toLatin1());
    request.setRawHeader("Client-Id", m_identity.clientId.toLatin1());
    request.setRawHeader("Accept-Language", "zh-CN");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(10000);
    return m_network.post(request, body);
}

void OtaClient::query()
{
    const QJsonObject features { { "mcp", true }, { "mcp_20260728", true } };
    const QJsonObject body {
        { "version", 2 },
        { "language", "zh-CN" },
        { "mac_address", m_identity.deviceId },
        { "uuid", m_identity.clientId },
        { "application", QJsonObject { { "name", "phone-assistant" }, { "version", m_identity.appVersion } } },
        { "board", QJsonObject { { "type", "taishanpi-rk3566" }, { "name", "taishanpi-rk3566" }, { "mac", m_identity.deviceId } } },
        { "protocol", QJsonObject { { "features", features } } },
    };
    m_reply = post(m_identity.url, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(m_reply, &QNetworkReply::finished, this, [this] {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->deleteLater();
        onQueried(reply);
    });
}

void OtaClient::fail(const QString &error)
{
    m_running = false;
    emit failed(error);
}

void OtaClient::onQueried(QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError) {
        qWarning() << "OTA query failed:" << status << reply->errorString();
        fail(status ? QStringLiteral("服务器返回错误 %1").arg(status) : QStringLiteral("连不上服务器，请检查网络"));
        return;
    }
    const QJsonObject root = QJsonDocument::fromJson(reply->readAll()).object();
    const QJsonObject activation = root.value("activation").toObject();
    if (!activation.isEmpty()) {
        m_challenge = activation.value("challenge").toString();
        emit activationRequired(activation.value("code").toString());
        m_polls = 0;
        m_polling = true;
        m_next.start(m_pollMs);
        return;
    }
    const QJsonObject websocket = root.value("websocket").toObject();
    const QUrl url(websocket.value("url").toString());
    if (!url.isValid() || (url.scheme() != QLatin1String("ws") && url.scheme() != QLatin1String("wss"))) {
        fail(QStringLiteral("服务器没有返回 WebSocket 地址"));
        return;
    }
    m_running = false;
    emit ready(url, websocket.value("token").toString());
}

void OtaClient::poll()
{
    const QJsonObject body = m_challenge.isEmpty() ? QJsonObject() : QJsonObject { { "challenge", m_challenge } };
    m_reply = post(activateUrl(m_identity.url), QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(m_reply, &QNetworkReply::finished, this, [this] {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->deleteLater();
        onPolled(reply);
    });
}

void OtaClient::onPolled(QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    // 202：还没绑定，继续等。每 100 次重新查询一次，以便换新的激活码
    if (status == 202 && ++m_polls < 100) {
        m_next.start(m_pollMs);
        return;
    }
    m_polling = false;
    if (status == 200) {  // 已绑定：重新查询，拿到绑定后的连接参数
        query();
        return;
    }
    if (status != 202)
        qWarning() << "activation poll:" << status << reply->errorString();
    m_next.start(m_pollMs);
}
