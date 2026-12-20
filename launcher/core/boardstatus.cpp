#include "boardstatus.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>

namespace {

QString readText(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    return QString::fromUtf8(f.readAll()).trimmed();
}

// 无线信号强度（dBm）换算成格数
int barsForDbm(int dbm)
{
    if (dbm >= -55)
        return 3;
    if (dbm >= -70)
        return 2;
    if (dbm >= -85)
        return 1;
    return 0;
}

} // namespace

bool BoardStatus::State::operator==(const State &o) const
{
    return batteryPresent == o.batteryPresent && batteryLevel == o.batteryLevel && charging == o.charging
        && networkType == o.networkType && wifiStrength == o.wifiStrength && brightness == o.brightness;
}

void BoardStatus::setState(const State &state)
{
    if (state == m_state)
        return;
    m_state = state;
    emit changed();
}

void BoardStatus::setBrightness(int percent)
{
    if (m_state.brightness < 0)
        return;
    percent = qBound(MinBrightness, percent, 100);
    if (writeBrightness(percent))
        refresh();
}

void BoardStatus::startPolling(int intervalMs)
{
    if (!m_poll) {
        m_poll = new QTimer(this);
        connect(m_poll, &QTimer::timeout, this, &BoardStatus::refresh);
    }
    m_poll->start(intervalMs);
    refresh();
}

FakeBoardStatus::FakeBoardStatus(QObject *parent)
    : BoardStatus(parent)
{
    m_next.batteryPresent = true;
    m_next.batteryLevel = 80;
    m_next.networkType = Wifi;
    m_next.wifiStrength = MaxWifiStrength;
    m_next.brightness = 100;
}

void FakeBoardStatus::refresh()
{
    setState(m_next);
    // 为下一次准备变化
    if (m_next.charging) {
        m_next.batteryLevel = qMin(100, m_next.batteryLevel + 5);
        m_next.charging = m_next.batteryLevel < 100;
    } else {
        m_next.batteryLevel -= 1;
        m_next.charging = m_next.batteryLevel <= 15;
    }
    m_next.wifiStrength = (m_next.wifiStrength + MaxWifiStrength) % (MaxWifiStrength + 1);
}

bool FakeBoardStatus::writeBrightness(int percent)
{
    m_next.brightness = percent;
    return true;
}

SysfsBoardStatus::SysfsBoardStatus(const QString &root, QObject *parent)
    : BoardStatus(parent)
    , m_root(root)
{
}

QString SysfsBoardStatus::path(const QString &rel) const
{
    return QDir(m_root).filePath(rel);
}

void SysfsBoardStatus::refresh()
{
    State s;

    // 电池：第一个 type 为 Battery 的 power_supply
    const QDir supplies(path(QStringLiteral("sys/class/power_supply")));
    for (const QString &name : supplies.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString dir = supplies.filePath(name);
        if (readText(dir + QStringLiteral("/type")) != QLatin1String("Battery"))
            continue;
        s.batteryPresent = true;
        s.batteryLevel = qBound(0, readText(dir + QStringLiteral("/capacity")).toInt(), 100);
        const QString status = readText(dir + QStringLiteral("/status"));
        s.charging = status == QLatin1String("Charging") || status == QLatin1String("Full");
        break;
    }

    // 网络：operstate 为 up 的网卡（unknown 不算），有 wireless 目录的是无线；优先显示无线
    const QDir nets(path(QStringLiteral("sys/class/net")));
    QString wifiIface;
    bool wiredUp = false;
    for (const QString &name : nets.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (name == QLatin1String("lo") || readText(nets.filePath(name) + QStringLiteral("/operstate")) != QLatin1String("up"))
            continue;
        if (QFileInfo(nets.filePath(name) + QStringLiteral("/wireless")).isDir()) {
            if (wifiIface.isEmpty())
                wifiIface = name;
        } else {
            wiredUp = true;
        }
    }
    if (!wifiIface.isEmpty()) {
        s.networkType = Wifi;
        s.wifiStrength = wifiBars(wifiIface);
    } else if (wiredUp) {
        s.networkType = Ethernet;
    }

    // 背光：第一个 backlight 设备
    const QString bl = backlightDir();
    if (!bl.isEmpty()) {
        const int max = readText(bl + QStringLiteral("/max_brightness")).toInt();
        if (max > 0)
            s.brightness = qBound(0, qRound(readText(bl + QStringLiteral("/brightness")).toInt() * 100.0 / max), 100);
    }

    setState(s);
}

QString SysfsBoardStatus::backlightDir() const
{
    const QDir dir(path(QStringLiteral("sys/class/backlight")));
    const QStringList devices = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    return devices.isEmpty() ? QString() : dir.filePath(devices.first());
}

int SysfsBoardStatus::wifiBars(const QString &iface) const
{
    // /proc/net/wireless：" wlan0: 0000    5.  -32.  -91. ..."，第 4 列是 level（dBm）
    const QStringList lines = readText(path(QStringLiteral("proc/net/wireless"))).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.startsWith(iface + QLatin1Char(':')))
            continue;
        const QStringList cols = trimmed.mid(iface.size() + 1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (cols.size() < 3)
            return 0;
        bool ok = false;
        int level = int(cols.at(2).toDouble(&ok));
        if (!ok)
            return 0;
        if (level > 0)  // 有的驱动按无符号字节报 dBm
            level -= 256;
        return barsForDbm(level);
    }
    return 0;
}

bool SysfsBoardStatus::writeBrightness(int percent)
{
    // 只写 brightness，不碰 bl_power（DSI 面板关掉后点不亮，见 CLAUDE.md）
    const QString bl = backlightDir();
    const int max = readText(bl + QStringLiteral("/max_brightness")).toInt();
    if (bl.isEmpty() || max <= 0)
        return false;
    QFile f(bl + QStringLiteral("/brightness"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return f.write(QByteArray::number(qRound(percent * max / 100.0)) + '\n') > 0;
}
