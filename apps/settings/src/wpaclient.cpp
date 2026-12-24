#include "wpaclient.h"

#include <QDebug>
#include <QDir>
#include <QSocketNotifier>
#include <QTimer>

#include <wpa_ctrl.h>

class WpaWorker : public QObject
{
    Q_OBJECT

public:
    explicit WpaWorker(const QString &dir) : m_dir(dir) {}
    ~WpaWorker() override { close(); }

    void open()
    {
        if (m_ctrl)
            return;
        const QString iface = findInterface();
        if (!iface.isEmpty()) {
            const QByteArray path = QFile::encodeName(QDir(m_dir).filePath(iface));
            m_ctrl = wpa_ctrl_open(path.constData());
            m_monitor = m_ctrl ? wpa_ctrl_open(path.constData()) : nullptr;
            if (m_monitor && wpa_ctrl_attach(m_monitor) == 0) {
                m_notifier = new QSocketNotifier(wpa_ctrl_get_fd(m_monitor), QSocketNotifier::Read, this);
                connect(m_notifier, &QSocketNotifier::activated, this, [this] { readEvents(); });
                emit opened(iface);
                return;
            }
        }
        close();
        retryLater();
    }

    bool execute(const QByteArray &command, QByteArray *reply)
    {
        if (!m_ctrl)
            return false;
        QByteArray buffer(16384, Qt::Uninitialized);
        size_t length = size_t(buffer.size());
        const int rc = wpa_ctrl_request(m_ctrl, command.constData(), size_t(command.size()),
                                        buffer.data(), &length, nullptr);
        if (rc < 0) {
            // 只打命令名：参数里可能有密码
            qWarning() << "wpa_ctrl request failed:" << command.left(command.indexOf(' ')) << rc;
            lost();
            return false;
        }
        *reply = buffer.left(int(length));
        return !reply->startsWith("FAIL") && !reply->startsWith("UNKNOWN COMMAND");
    }

    void close()
    {
        delete m_notifier;
        m_notifier = nullptr;
        if (m_monitor) {
            if (!m_broken)
                wpa_ctrl_detach(m_monitor);
            wpa_ctrl_close(m_monitor);
        }
        if (m_ctrl)
            wpa_ctrl_close(m_ctrl);
        m_ctrl = m_monitor = nullptr;
        m_broken = false;
    }

signals:
    void opened(const QString &iface);
    void closed();
    void event(const QByteArray &text);

private:
    QString findInterface() const
    {
        // 控制目录里每个网卡一个 socket；跳过 p2p-dev-*，优先 wlan0
        const QStringList names = QDir(m_dir).entryList(QDir::System | QDir::Files, QDir::Name);
        if (names.contains(QStringLiteral("wlan0")))
            return QStringLiteral("wlan0");
        for (const QString &name : names) {
            if (!name.startsWith(QLatin1String("p2p-")) && name != QLatin1String("global"))
                return name;
        }
        return QString();
    }

    void readEvents()
    {
        while (m_monitor && wpa_ctrl_pending(m_monitor) > 0) {
            char buffer[4096];
            size_t length = sizeof buffer;
            if (wpa_ctrl_recv(m_monitor, buffer, &length) != 0) {
                lost();
                return;
            }
            QByteArray text(buffer, int(length));
            if (text.startsWith('<'))
                text = text.mid(text.indexOf('>') + 1);
            emit event(text);
            if (text.startsWith(WPA_EVENT_TERMINATING)) {
                lost();
                return;
            }
        }
    }

    void lost()
    {
        m_broken = true;
        // 可能正处在 notifier 的回调里，不能就地 delete
        if (m_notifier) {
            m_notifier->setEnabled(false);
            m_notifier->deleteLater();
            m_notifier = nullptr;
        }
        close();
        emit closed();
        retryLater();
    }

    void retryLater() { QTimer::singleShot(3000, this, [this] { open(); }); }

    QString m_dir;
    wpa_ctrl *m_ctrl = nullptr;
    wpa_ctrl *m_monitor = nullptr;
    QSocketNotifier *m_notifier = nullptr;
    bool m_broken = false;
};

WpaClient::WpaClient(const QString &ctrlDir, QObject *parent)
    : QObject(parent)
    , m_worker(new WpaWorker(ctrlDir))
{
    m_thread.setObjectName(QStringLiteral("wpa-ctrl"));
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &WpaWorker::opened, this, [this](const QString &iface) {
        m_interface = iface;
        m_connected = true;
        emit connectedChanged();
    });
    connect(m_worker, &WpaWorker::closed, this, [this] {
        m_connected = false;
        emit connectedChanged();
    });
    connect(m_worker, &WpaWorker::event, this, &WpaClient::event);
}

WpaClient::~WpaClient()
{
    if (m_worker && !m_thread.isRunning() && !m_thread.isFinished())
        delete m_worker;  // 从没启动过
    else
        stop();
}

void WpaClient::start()
{
    m_thread.start();
    QMetaObject::invokeMethod(m_worker, [w = m_worker] { w->open(); });
}

void WpaClient::stop()
{
    if (!m_thread.isRunning())
        return;
    // 排在所有已提交的命令之后
    QMetaObject::invokeMethod(m_worker, [w = m_worker] { w->close(); }, Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
}

void WpaClient::request(const QByteArray &command, const Callback &callback)
{
    batch({ command }, true, [callback](bool ok, const QList<QByteArray> &replies) {
        if (callback)
            callback(ok, replies.value(0));
    });
}

void WpaClient::batch(const QList<QByteArray> &commands, bool stopOnFailure, const BatchCallback &callback)
{
    QMetaObject::invokeMethod(m_worker, [this, w = m_worker, commands, stopOnFailure, callback] {
        bool allOk = true;
        QList<QByteArray> replies;
        for (const QByteArray &command : commands) {
            QByteArray reply;
            const bool ok = w->execute(command, &reply);
            replies.append(reply);
            allOk = allOk && ok;
            if (!ok && stopOnFailure)
                break;
        }
        if (callback)
            QMetaObject::invokeMethod(this, [callback, allOk, replies] { callback(allOk, replies); }, Qt::QueuedConnection);
    });
}

#include "wpaclient.moc"
