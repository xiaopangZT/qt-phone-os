#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QThread>

// 假的 wpa_supplicant：在 <dir>/wlan0 监听 unix 数据报 socket，实现设置应用用到的那部分控制协议。
// 宿主机仿真和单元测试用，因此 wpa_ctrl 的收发路径在宿主机上也能走到。
class FakeSupplicant : public QObject
{
    Q_OBJECT

public:
    struct Ap
    {
        QByteArray ssid;
        int level;
        QByteArray flags;
        QByteArray password;     // 空表示开放网络
        bool responsive = true;  // false：连接请求没有任何回应，用来测试超时
    };
    struct Network
    {
        int id;
        QByteArray ssid;
        QByteArray password;
        int priority = 0;
        bool enabled = true;
    };

    explicit FakeSupplicant(const QString &dir, QObject *parent = nullptr);
    ~FakeSupplicant() override;

    void addDemoNetworks();

    QList<Ap> aps;
    QList<Network> networks;       // 内存里的
    QList<Network> savedNetworks;  // SAVE_CONFIG 写下的
    int currentId = -1;
    bool disconnected = false;
    int delayMs = 20;
    QList<QByteArray> log;         // 收到的命令

    void associate();              // 挑一个可用的网络连接
    void emitEvent(const QByteArray &text);

private:
    void onReadable();
    QByteArray handle(const QByteArray &command, const QByteArray &peer);
    Network *find(int id);
    const Ap *findAp(const QByteArray &ssid) const;
    static QByteArray encode(const QByteArray &ssid);

    QByteArray m_path;
    int m_fd = -1;
    int m_nextId = 0;
    int m_attempt = 0;
    QSocketNotifier *m_notifier = nullptr;
    QSet<QByteArray> m_monitors;
};

// 在独立线程里运行 FakeSupplicant：WifiManager 析构时会同步等命令执行完，
// 假服务和它在同一个线程就会互相等待。真的 wpa_supplicant 本来就是另一个进程。
class FakeSupplicantThread
{
public:
    explicit FakeSupplicantThread(const QString &dir)
        : fake(new FakeSupplicant(dir))
    {
        fake->moveToThread(&m_thread);
        QObject::connect(&m_thread, &QThread::finished, fake, &QObject::deleteLater);
        m_thread.start();
    }
    ~FakeSupplicantThread()
    {
        m_thread.quit();
        m_thread.wait();
    }

    // 在假服务的线程里执行 fn 并等它完成；访问 fake 的成员都要经过这里
    template <typename Fn>
    void run(Fn fn)
    {
        QMetaObject::invokeMethod(fake, [&] { fn(*fake); }, Qt::BlockingQueuedConnection);
    }

private:
    FakeSupplicant *fake;
    QThread m_thread;
};
