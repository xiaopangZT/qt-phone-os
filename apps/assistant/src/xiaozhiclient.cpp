#include "xiaozhiclient.h"

#include <QDebug>
#include <QJsonDocument>
#include <QNetworkRequest>

XiaozhiClient::XiaozhiClient(QObject *parent) : QObject(parent)
{
    m_helloTimeout.setSingleShot(true);
    m_helloTimeout.setInterval(10000);
    connect(&m_helloTimeout, &QTimer::timeout, this, [this] { drop(QStringLiteral("服务器没有响应")); });
    connect(&m_socket, &QWebSocket::connected, this, [this] {
        send({ { "type", "hello" },
               { "version", 1 },
               { "transport", "websocket" },
               { "features", QJsonObject { { "mcp", true }, { "mcp_20260728", true } } },
               { "audio_params", QJsonObject { { "format", "opus" }, { "sample_rate", 16000 }, { "channels", 1 }, { "frame_duration", 60 } } } });
    });
    connect(&m_socket, &QWebSocket::disconnected, this, [this] { drop(QStringLiteral("连接已断开")); });
    connect(&m_socket, QOverload<QAbstractSocket::SocketError>::of(&QWebSocket::error), this, [this] {
        if (m_status == Closed)
            return;
        qWarning() << "websocket error:" << m_socket.errorString();
        drop(m_status == Ready ? QStringLiteral("连接已断开") : QStringLiteral("连不上小智服务器"));
    });
    connect(&m_socket, &QWebSocket::textMessageReceived, this, &XiaozhiClient::onText);
    connect(&m_socket, &QWebSocket::binaryMessageReceived, this, [this](const QByteArray &data) {
        if (m_status == Ready)
            emit audioReceived(data);
    });
}

void XiaozhiClient::open(const QUrl &url, const QString &token, const QString &deviceId, const QString &clientId)
{
    close();
    m_status = Connecting;
    m_sessionId.clear();
    QNetworkRequest request(url);
    if (!token.isEmpty())
        request.setRawHeader("Authorization", (token.contains(' ') ? token : QStringLiteral("Bearer ") + token).toUtf8());
    request.setRawHeader("Protocol-Version", "1");
    request.setRawHeader("Device-Id", deviceId.toLatin1());
    request.setRawHeader("Client-Id", clientId.toLatin1());
    m_helloTimeout.start();
    m_socket.open(request);
}

void XiaozhiClient::close()
{
    m_status = Closed;
    m_helloTimeout.stop();
    if (m_socket.state() != QAbstractSocket::UnconnectedState)
        m_socket.abort();
}

void XiaozhiClient::drop(const QString &reason)
{
    if (m_status == Closed)
        return;
    const bool wasReady = m_status == Ready;
    close();
    emit closed(reason, wasReady);
}

void XiaozhiClient::sendListenStart()
{
    send({ { "type", "listen" }, { "state", "start" }, { "mode", "manual" } });
}

void XiaozhiClient::sendListenStop()
{
    send({ { "type", "listen" }, { "state", "stop" }, { "mode", "manual" } });
}

void XiaozhiClient::sendAbort()
{
    send({ { "type", "abort" }, { "reason", "user_interrupted" } });
}

void XiaozhiClient::sendAudio(const QByteArray &opus)
{
    if (m_status == Ready)
        m_socket.sendBinaryMessage(opus);
}

void XiaozhiClient::sendMcp(const QJsonObject &payload)
{
    send({ { "type", "mcp" }, { "payload", payload } });
}

void XiaozhiClient::send(QJsonObject message)
{
    if (m_status == Closed || m_socket.state() != QAbstractSocket::ConnectedState)
        return;
    if (!m_sessionId.isEmpty())
        message.insert("session_id", m_sessionId);
    m_socket.sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
}

void XiaozhiClient::onText(const QString &text)
{
    const QJsonObject root = QJsonDocument::fromJson(text.toUtf8()).object();
    const QString type = root.value("type").toString();
    if (type == QLatin1String("hello")) {
        if (m_status != Connecting)
            return;
        m_helloTimeout.stop();
        m_sessionId = root.value("session_id").toString();
        m_status = Ready;
        emit ready(root.value("audio_params").toObject().value("sample_rate").toInt(24000));
        return;
    }
    if (m_status != Ready)
        return;
    if (type == QLatin1String("stt")) {
        emit sttReceived(root.value("text").toString());
    } else if (type == QLatin1String("tts")) {
        const QString state = root.value("state").toString();
        if (state == QLatin1String("start"))
            emit ttsStarted();
        else if (state == QLatin1String("stop"))
            emit ttsStopped();
        else if (state == QLatin1String("sentence_start"))
            emit sentenceReceived(root.value("text").toString());
    } else if (type == QLatin1String("mcp")) {
        emit mcpReceived(root.value("payload").toObject());
    } else if (type == QLatin1String("alert")) {
        emit alertReceived(root.value("message").toString());
    }
    // llm（表情）不显示；system（远程重启）故意不支持
}
