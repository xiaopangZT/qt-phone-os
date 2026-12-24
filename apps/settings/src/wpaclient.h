#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QThread>

#include <functional>

class WpaWorker;

// wpa_supplicant 控制接口（libwpa_client）的异步封装。
// wpa_ctrl_request 最长会阻塞 10 秒，所以命令都在工作线程里按提交顺序执行，回调在本对象所在线程。
// 另开一条 ATTACH 过的连接收事件。wpa_supplicant 重启或还没启动时，每 3 秒重连一次。
class WpaClient : public QObject
{
    Q_OBJECT

public:
    using Callback = std::function<void(bool ok, const QByteArray &reply)>;
    using BatchCallback = std::function<void(bool ok, const QList<QByteArray> &replies)>;

    explicit WpaClient(const QString &ctrlDir, QObject *parent = nullptr);
    ~WpaClient() override;

    void start();
    // 执行完已提交的命令后结束线程；之后不再有回调。
    void stop();

    bool isConnected() const { return m_connected; }
    QString interfaceName() const { return m_interface; }

    void request(const QByteArray &command, const Callback &callback = {});
    // 依次执行。stopOnFailure 时遇到失败就不再执行后面的；ok 表示全部成功。
    void batch(const QList<QByteArray> &commands, bool stopOnFailure, const BatchCallback &callback = {});

signals:
    void connectedChanged();
    void event(const QByteArray &text);  // 已去掉 <3> 这样的级别前缀

private:
    QThread m_thread;
    WpaWorker *m_worker = nullptr;
    bool m_connected = false;
    QString m_interface;
};
