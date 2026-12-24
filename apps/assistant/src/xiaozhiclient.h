#pragma once

#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QWebSocket>

// 小智 WebSocket 协议（版本 1：二进制帧就是裸 Opus）。只负责收发，不管对话状态。
class XiaozhiClient : public QObject
{
    Q_OBJECT

public:
    enum Status { Closed, Connecting, Ready };

    explicit XiaozhiClient(QObject *parent = nullptr);

    Status status() const { return m_status; }
    void open(const QUrl &url, const QString &token, const QString &deviceId, const QString &clientId);
    void close();  // 主动关闭，不发 closed

    void sendListenStart();
    void sendListenStop();
    void sendAbort();
    void sendAudio(const QByteArray &opus);
    void sendMcp(const QJsonObject &payload);

signals:
    void ready(int sampleRate);  // 收到服务器 hello；参数是下行音频的采样率
    void closed(const QString &reason, bool wasReady);
    void sttReceived(const QString &text);
    void ttsStarted();
    void ttsStopped();
    void sentenceReceived(const QString &text);
    void audioReceived(const QByteArray &opus);
    void mcpReceived(const QJsonObject &payload);
    void alertReceived(const QString &message);

private:
    void send(QJsonObject message);
    void onText(const QString &text);
    void drop(const QString &reason);

    QWebSocket m_socket;
    QTimer m_helloTimeout;
    Status m_status = Closed;
    QString m_sessionId;
};
