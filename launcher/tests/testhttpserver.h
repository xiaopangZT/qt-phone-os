#pragma once

#include <QHash>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <functional>

// 测试用的最小 HTTP/1.1 服务器：按路径（忽略 query）返回预设内容，每个连接只处理一个请求。
// 收到的请求按顺序记在 requests() 里。
class TestHttpServer : public QObject
{
public:
    struct Route
    {
        int status = 200;
        QByteArray body;
        int cutAfter = -1;  // >= 0 时只发这么多字节就断开（Content-Length 仍是完整长度）
        int delayMs = 0;    // 收到请求后等这么久再响应
        QList<QPair<QByteArray, QByteArray>> headers;  // 额外的响应头
    };

    struct Request
    {
        QByteArray method;
        QString path;  // 不含 query
        QUrlQuery query;
        QHash<QByteArray, QByteArray> headers;  // 名称是小写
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
    // 按请求的内容决定怎么响应
    void setHandler(const QString &path, const std::function<Route(const Request &)> &handler) { m_handlers.insert(path, handler); }
    void setFallback(const Route &route) { m_fallback = route; }  // 没有预设的路径用它；默认 404
    const QList<Request> &requests() const { return m_requests; }
    int unfinishedRequests() const { return m_unfinished; }  // 收到了请求，连接还没断开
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
            const Request request = parse(buf.left(buf.indexOf("\r\n\r\n")));
            m_pending.remove(s);
            m_requests.append(request);
            ++m_unfinished;
            connect(s, &QObject::destroyed, this, [this] { --m_unfinished; });
            const Route r = m_handlers.contains(request.path) ? m_handlers.value(request.path)(request)
                                                                 : m_routes.value(request.path, m_fallback);
            if (r.delayMs > 0)
                QTimer::singleShot(r.delayMs, s, [s, r] { respond(s, r); });
            else
                respond(s, r);
        });
    }

    static Request parse(const QByteArray &head)
    {
        QList<QByteArray> lines = head.split('\n');
        const QList<QByteArray> first = lines.takeFirst().trimmed().split(' ');
        const QUrl target = QUrl::fromEncoded(first.value(1));
        Request r { first.value(0), target.path(), QUrlQuery(target), {} };
        for (const QByteArray &line : qAsConst(lines)) {
            const int colon = line.indexOf(':');
            r.headers.insert(line.left(colon).trimmed().toLower(), line.mid(colon + 1).trimmed());
        }
        return r;
    }

    static void respond(QTcpSocket *s, const Route &r)
    {
        QByteArray resp = "HTTP/1.1 " + QByteArray::number(r.status) + " X\r\n"
            + "Content-Length: " + QByteArray::number(r.body.size()) + "\r\n"
            + "Content-Type: application/octet-stream\r\nConnection: close\r\n";
        for (const auto &header : r.headers)
            resp += header.first + ": " + header.second + "\r\n";
        resp += "\r\n";
        if (r.cutAfter >= 0) {
            s->write(resp + r.body.left(r.cutAfter));
            s->flush();
            QTimer::singleShot(50, s, [s] { s->abort(); s->deleteLater(); });
        } else {
            s->write(resp + r.body);
            s->disconnectFromHost();
        }
    }

    int m_unfinished = 0;
    QTcpServer m_server;
    QHash<QString, Route> m_routes;
    QHash<QString, std::function<Route(const Request &)>> m_handlers;
    Route m_fallback { 404, "not found" };
    QList<Request> m_requests;
    QHash<QTcpSocket *, QByteArray> m_pending;
};
