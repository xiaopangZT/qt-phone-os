#pragma once

#include <QHash>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

// 测试用的最小 HTTP/1.1 服务器：按路径（忽略 query）返回预设内容，每个连接只处理一个请求。
class TestHttpServer : public QObject
{
public:
    struct Route
    {
        int status = 200;
        QByteArray body;
        int cutAfter = -1;  // >= 0 时只发这么多字节就断开（Content-Length 仍是完整长度）
    };

    TestHttpServer()
    {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = m_server.nextPendingConnection())
                handle(s);
        });
        if (!m_server.listen(QHostAddress::LocalHost))
            qFatal("TestHttpServer: listen failed");
    }

    void setRoute(const QString &path, const Route &route) { m_routes.insert(path, route); }
    QUrl url(const QString &path) const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(path));
    }

private:
    void handle(QTcpSocket *s)
    {
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QTcpSocket::readyRead, s, [this, s] {
            QByteArray &buf = m_pending[s];
            buf += s->readAll();
            if (!buf.contains("\r\n\r\n"))
                return;
            const QList<QByteArray> line = buf.left(buf.indexOf("\r\n")).split(' ');
            m_pending.remove(s);
            const QString path = QString::fromLatin1(line.value(1)).section('?', 0, 0);
            const Route r = m_routes.value(path, Route { 404, "not found", -1 });
            QByteArray resp = "HTTP/1.1 " + QByteArray::number(r.status) + " X\r\n"
                + "Content-Length: " + QByteArray::number(r.body.size()) + "\r\n"
                + "Content-Type: application/octet-stream\r\nConnection: close\r\n\r\n";
            if (r.cutAfter >= 0) {
                s->write(resp + r.body.left(r.cutAfter));
                s->flush();
                QTimer::singleShot(50, s, [s] { s->abort(); s->deleteLater(); });
            } else {
                s->write(resp + r.body);
                s->disconnectFromHost();
            }
        });
    }

    QTcpServer m_server;
    QHash<QString, Route> m_routes;
    QHash<QTcpSocket *, QByteArray> m_pending;
};
