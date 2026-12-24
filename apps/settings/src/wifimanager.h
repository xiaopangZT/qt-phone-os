#pragma once

#include "networklistmodel.h"
#include "wifiparser.h"
#include "wpaclient.h"

#include <QElapsedTimer>
#include <QTimer>
#include <QVariantMap>

// WiFi 的状态和操作，给 QML 用。全部经 WpaClient 异步执行，不阻塞界面。
//
// 连接流程（失败必须能回到原来的网络，因为板子只能通过 WiFi 登录）：
//   记下当前网络 → [新网络] ADD_NETWORK + SET_NETWORK → SELECT_NETWORK → 等事件
//   成功：提高优先级 → 重新启用其他网络 → SAVE_CONFIG
//   失败、超时、应用退出：[新网络] REMOVE_NETWORK → SELECT_NETWORK 原网络 → 启用其他网络，不写配置文件
// SELECT_NETWORK 会禁用其他所有网络，所以必须先启用再 SAVE_CONFIG，否则重启后连不回去。
class WifiManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ isAvailable NOTIFY changed)
    Q_PROPERTY(bool enabled READ isEnabled WRITE setEnabled NOTIFY changed)
    Q_PROPERTY(bool scanning READ isScanning NOTIFY changed)
    Q_PROPERTY(bool busy READ isBusy NOTIFY changed)            // 正在连接或正在恢复原网络
    Q_PROPERTY(QString connectingKey READ connectingKey NOTIFY changed)
    Q_PROPERTY(QString connectingSsid READ connectingSsid NOTIFY changed)
    Q_PROPERTY(QVariantMap current READ current NOTIFY changed)  // 没连接时为空
    Q_PROPERTY(QVariantList details READ details NOTIFY changed) // 信息页：[{label, value}]
    Q_PROPERTY(NetworkListModel *savedNetworks READ savedNetworks CONSTANT)
    Q_PROPERTY(NetworkListModel *foundNetworks READ foundNetworks CONSTANT)

public:
    // offFlagPath：WiFi 被用户关掉的标记。放在 tmpfs 上，重启后自然消失（重启后自动恢复连接）。
    // infoInterface：读 IP 信息用的网卡，空表示和 wpa_supplicant 的网卡相同（宿主机仿真时另外指定）。
    WifiManager(const QString &ctrlDir, const QString &offFlagPath,
                const QString &infoInterface = QString(), QObject *parent = nullptr);
    ~WifiManager() override;

    void setConnectTimeout(int ms) { m_connectTimer.setInterval(ms); }

    bool isAvailable() const { return m_client.isConnected(); }
    bool isEnabled() const { return m_enabled; }
    bool isScanning() const { return m_scanning; }
    bool isBusy() const { return m_attempt.active || m_restoring; }
    QString connectingKey() const { return m_attempt.active ? QString::fromLatin1(m_attempt.ssid.toHex()) : QString(); }
    QString connectingSsid() const { return m_attempt.active ? QString::fromUtf8(m_attempt.ssid) : QString(); }
    QVariantMap current() const { return m_current; }
    QVariantList details() const { return m_details; }
    NetworkListModel *savedNetworks() { return &m_saved; }
    NetworkListModel *foundNetworks() { return &m_found; }

    void setEnabled(bool enabled);
    Q_INVOKABLE void scan();
    // WiFi 页面显示时为 true：刷新更勤，并定期扫描
    Q_INVOKABLE void setPageActive(bool active);
    // 密码不合规时返回提示
    Q_INVOKABLE QString checkPassword(const QString &key, const QString &password) const;
    Q_INVOKABLE void connectNew(const QString &key, const QString &password);
    Q_INVOKABLE void connectSaved(int netId);
    Q_INVOKABLE void forget(int netId);

signals:
    void changed();
    void connected(const QString &ssid);
    // retryKey 非空：是新网络且可能是密码问题，界面可以重新弹出密码框
    void connectFailed(const QString &ssid, const QString &message, const QString &retryKey);
    void message(const QString &text);

private:
    struct Attempt
    {
        bool active = false;
        bool finishing = false;  // 已连上，正在保存
        bool isNew = false;
        int netId = -1;
        int previousId = -1;
        int failures = 0;
        bool notFound = false;
        QByteArray ssid;
    };

    void onConnectedChanged();
    void onEvent(const QByteArray &event);
    void refresh();
    void readBss(int fromId, int generation, const QList<WifiParser::Bss> &found);
    void rebuild();
    void beginAttempt(const QByteArray &ssid, int netId);
    void attemptSucceeded();
    void attemptFailed(const QString &text, bool passwordProblem);
    QList<QByteArray> rollbackCommands() const;
    // 按 SSID（十六进制）在扫描结果里找信号最强的 BSS
    const WifiParser::Bss *findBss(const QString &key) const;
    void endScan();

    WpaClient m_client;
    QString m_offFlag;
    QString m_infoInterface;
    QTimer m_refreshTimer;  // 合并短时间内的多次刷新
    QTimer m_pollTimer;
    QTimer m_scanTimeout;
    QTimer m_connectTimer;
    QElapsedTimer m_lastScan;
    bool m_enabled = true;
    bool m_scanning = false;
    bool m_scanFinished = false;  // 扫描已结束，等结果读完再停掉转圈，免得列表先空一下
    bool m_restoring = false;
    bool m_pageActive = false;
    int m_generation = 0;
    Attempt m_attempt;

    QMap<QByteArray, QByteArray> m_status;
    QMap<QByteArray, QByteArray> m_signal;
    QList<WifiParser::SavedNetwork> m_networks;
    QList<WifiParser::Bss> m_bss;
    QVariantMap m_current;
    QVariantList m_details;
    NetworkListModel m_saved;
    NetworkListModel m_found;
};
