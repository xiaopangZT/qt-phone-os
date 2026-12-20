#pragma once

#include <QObject>
#include <QString>

class QTimer;

// 板级状态（状态栏用）：电池、网络、背光。
// SysfsBoardStatus 读真实板子；FakeBoardStatus 给宿主机仿真用假数据。
class BoardStatus : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool batteryPresent READ batteryPresent NOTIFY changed)
    Q_PROPERTY(int batteryLevel READ batteryLevel NOTIFY changed)
    Q_PROPERTY(bool charging READ charging NOTIFY changed)
    Q_PROPERTY(NetworkType networkType READ networkType NOTIFY changed)
    Q_PROPERTY(int wifiStrength READ wifiStrength NOTIFY changed)
    Q_PROPERTY(int brightness READ brightness WRITE setBrightness NOTIFY changed)

public:
    enum NetworkType { NoNetwork, Wifi, Ethernet };
    Q_ENUM(NetworkType)

    static constexpr int MaxWifiStrength = 3;
    static constexpr int MinBrightness = 5;  // 设亮度时的下限（百分比），免得把屏幕调黑

    struct State
    {
        bool batteryPresent = false;
        int batteryLevel = 0;      // 0–100
        bool charging = false;
        NetworkType networkType = NoNetwork;
        int wifiStrength = 0;      // 0–MaxWifiStrength 格
        int brightness = -1;       // 0–100；-1 表示没有背光
        bool operator==(const State &o) const;
        bool operator!=(const State &o) const { return !(*this == o); }
    };

    using QObject::QObject;

    bool batteryPresent() const { return m_state.batteryPresent; }
    int batteryLevel() const { return m_state.batteryLevel; }
    bool charging() const { return m_state.charging; }
    NetworkType networkType() const { return m_state.networkType; }
    int wifiStrength() const { return m_state.wifiStrength; }
    int brightness() const { return m_state.brightness; }

    // 设置背光亮度（百分比，夹到 MinBrightness–100）。
    void setBrightness(int percent);

    // 重新读取状态；有变化时发 changed。
    virtual void refresh() = 0;

    // 每隔 intervalMs 自动 refresh()。
    void startPolling(int intervalMs);

signals:
    void changed();

protected:
    void setState(const State &state);
    State state() const { return m_state; }
    // 写入亮度（百分比，已夹好）；成功返回 true。
    virtual bool writeBrightness(int percent) = 0;

private:
    State m_state;
    QTimer *m_poll = nullptr;
};

// 宿主机仿真用的假数据：每次 refresh() 电量降 1%（到 15% 后开始充电，充到 100% 再放电），
// WiFi 信号在 0–3 格之间循环。用来在 WSLg 上看状态栏是否刷新。
class FakeBoardStatus : public BoardStatus
{
    Q_OBJECT

public:
    explicit FakeBoardStatus(QObject *parent = nullptr);
    void refresh() override;

protected:
    bool writeBrightness(int percent) override;

private:
    State m_next;
};

// 从 <root>/sys/class/{power_supply,net,backlight} 和 <root>/proc/net/wireless 读状态。
class SysfsBoardStatus : public BoardStatus
{
    Q_OBJECT

public:
    explicit SysfsBoardStatus(const QString &root = QStringLiteral("/"), QObject *parent = nullptr);
    void refresh() override;

protected:
    bool writeBrightness(int percent) override;

private:
    QString path(const QString &rel) const;
    int wifiBars(const QString &iface) const;
    QString backlightDir() const;
    QString m_root;
};
