#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <QUrl>

class QNetworkReply;

// 向 OTA 地址查询连接参数；设备没有绑定时给出激活码并轮询，直到绑定完成。
class OtaClient : public QObject
{
    Q_OBJECT

public:
    struct Identity
    {
        QUrl url;
        QString deviceId, clientId, appVersion;
    };

    explicit OtaClient(QObject *parent = nullptr);

    void start(const Identity &identity);  // 正在进行的查询会被放弃
    void stop();
    bool isRunning() const { return m_running; }
    void setPollInterval(int ms) { m_pollMs = ms; }

    static QUrl activateUrl(const QUrl &otaUrl);

signals:
    void ready(const QUrl &url, const QString &token);
    void activationRequired(const QString &code);
    void failed(const QString &error);

private:
    void query();
    void poll();
    void onQueried(QNetworkReply *reply);
    void onPolled(QNetworkReply *reply);
    void fail(const QString &error);
    QNetworkReply *post(const QUrl &url, const QByteArray &body);

    QNetworkAccessManager m_network;
    QNetworkReply *m_reply = nullptr;
    QTimer m_next;
    bool m_polling = false;  // m_next 到时后轮询还是重新查询
    Identity m_identity;
    QString m_challenge;
    int m_pollMs = 3000;
    int m_polls = 0;
    bool m_running = false;
};
