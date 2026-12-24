#include "wifimanager.h"

#include "netinfo.h"

#include <QDebug>
#include <QFile>

#include <algorithm>

using namespace WifiParser;

namespace {

constexpr int AutoScanMs = 20000;

QByteArray enableQuietly(int id)
{
    // no-connect：只取消禁用，不打断当前连接
    return "ENABLE_NETWORK " + QByteArray::number(id) + " no-connect";
}

} // namespace

WifiManager::WifiManager(const QString &ctrlDir, const QString &offFlagPath, const QString &infoInterface, QObject *parent)
    : QObject(parent)
    , m_client(ctrlDir)
    , m_offFlag(offFlagPath)
    , m_infoInterface(infoInterface)
{
    m_enabled = !QFile::exists(m_offFlag);

    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(100);
    connect(&m_refreshTimer, &QTimer::timeout, this, &WifiManager::refresh);
    m_scanTimeout.setSingleShot(true);
    m_scanTimeout.setInterval(15000);
    connect(&m_scanTimeout, &QTimer::timeout, this, &WifiManager::endScan);
    m_connectTimer.setSingleShot(true);
    m_connectTimer.setInterval(20000);
    connect(&m_connectTimer, &QTimer::timeout, this, [this] {
        if (m_attempt.notFound && m_attempt.failures == 0)
            attemptFailed(QStringLiteral("找不到该网络，可能已超出范围"), false);
        else if (m_attempt.failures > 0)
            attemptFailed(QStringLiteral("连接失败，请检查密码后重试"), true);
        else
            attemptFailed(QStringLiteral("连接超时，请稍后重试"), false);
    });
    m_pollTimer.setInterval(10000);
    connect(&m_pollTimer, &QTimer::timeout, this, [this] {
        m_refreshTimer.start();
        if (m_pageActive && (!m_lastScan.isValid() || m_lastScan.elapsed() > AutoScanMs))
            scan();
    });

    connect(&m_client, &WpaClient::connectedChanged, this, &WifiManager::onConnectedChanged);
    connect(&m_client, &WpaClient::event, this, &WifiManager::onEvent);
    m_client.start();
    m_pollTimer.start();
}

WifiManager::~WifiManager()
{
    // 连接到一半退出：把恢复命令交给工作线程执行完再结束，不能让板子停在错误的网络上
    if (m_attempt.active && !m_attempt.finishing)
        m_client.batch(rollbackCommands(), false);
    m_client.stop();
}

void WifiManager::onConnectedChanged()
{
    if (!m_client.isConnected()) {
        m_status.clear();
        m_signal.clear();
        m_networks.clear();
        m_bss.clear();
        m_restoring = false;
        m_scanning = false;
        if (m_attempt.active) {
            // wpa_supplicant 没了：未保存的改动也随之消失，不需要恢复
            const QString ssid = connectingSsid();
            m_attempt = Attempt();
            m_connectTimer.stop();
            emit connectFailed(ssid, QStringLiteral("WLAN 服务已停止"), QString());
        }
        rebuild();
        return;
    }
    refresh();
    if (m_pageActive)
        scan();
}

void WifiManager::onEvent(const QByteArray &event)
{
    if (event.startsWith("CTRL-EVENT-SCAN-STARTED")) {
        m_scanning = true;
        m_scanFinished = false;
        m_scanTimeout.start();
        emit changed();
        return;
    }
    if (event.startsWith("CTRL-EVENT-SCAN-RESULTS") || event.startsWith("CTRL-EVENT-SCAN-FAILED")) {
        m_scanFinished = true;
        m_refreshTimer.start();
        return;
    }
    if (event.startsWith("CTRL-EVENT-BSS-"))
        return;  // 太频繁，等扫描结束统一刷新

    if (m_attempt.active && !m_attempt.finishing && m_attempt.netId >= 0) {
        const bool mine = eventField(event, "id") == QByteArray::number(m_attempt.netId);
        if (event.startsWith("CTRL-EVENT-CONNECTED") && mine) {
            attemptSucceeded();
        } else if (event.startsWith("CTRL-EVENT-SSID-TEMP-DISABLED") && mine) {
            ++m_attempt.failures;
            if (eventField(event, "reason") == "WRONG_KEY")
                attemptFailed(QStringLiteral("密码错误"), true);
            else if (m_attempt.failures >= 2)
                attemptFailed(QStringLiteral("连接失败，请检查密码后重试"), true);
        } else if (event.startsWith("CTRL-EVENT-NETWORK-NOT-FOUND")) {
            m_attempt.notFound = true;
        } else if (event.startsWith("CTRL-EVENT-ASSOC-REJECT") || event.startsWith("CTRL-EVENT-AUTH-REJECT")) {
            m_attempt.notFound = false;
        }
    }
    m_refreshTimer.start();
}

void WifiManager::endScan()
{
    m_scanTimeout.stop();
    m_scanFinished = false;
    if (m_scanning) {
        m_scanning = false;
        emit changed();
    }
}

void WifiManager::refresh()
{
    if (!m_client.isConnected())
        return;
    const int generation = ++m_generation;
    m_client.batch({ "STATUS", "SIGNAL_POLL", "LIST_NETWORKS" }, false,
                   [this, generation](bool, const QList<QByteArray> &replies) {
        if (generation != m_generation || !m_client.isConnected())
            return;
        m_status = parseKeyValues(replies.value(0));
        m_signal = parseKeyValues(replies.value(1));  // 没连接时是 FAIL，解析结果为空
        m_networks = parseNetworks(replies.value(2));
        readBss(0, generation, {});
    });
}

void WifiManager::readBss(int fromId, int generation, const QList<Bss> &found)
{
    // 分页读，每页能放多少放多少：SCAN_RESULTS 在网络很多时会被截断
    // MASK：id | bssid | freq | level | flags | ssid | 分隔行
    m_client.request("BSS RANGE=" + QByteArray::number(fromId) + "- MASK=0x21887",
                     [this, generation, found, fromId](bool ok, const QByteArray &reply) {
        if (generation != m_generation || !m_client.isConnected())
            return;
        const QList<Bss> page = ok ? parseBssRange(reply) : QList<Bss>();
        if (!page.isEmpty() && page.last().id >= fromId) {
            readBss(page.last().id + 1, generation, found + page);
            return;
        }
        m_bss = found;
        const bool scanFinished = m_scanFinished;
        rebuild();
        if (scanFinished)
            endScan();
    });
}

void WifiManager::rebuild()
{
    const bool associated = m_status.value("wpa_state") == "COMPLETED";
    const int currentId = m_status.value("id", "-1").toInt();
    const QByteArray currentSsid = decodeSsid(m_status.value("ssid"));

    if (associated && !m_enabled && !m_attempt.active) {
        // 别的程序重新连上了
        QFile::remove(m_offFlag);
        m_enabled = true;
    }

    // 同名网络合并，取信号最强的
    QMap<QByteArray, Bss> strongest;
    for (const Bss &bss : qAsConst(m_bss)) {
        if (bss.ssid.isEmpty() || bss.ssid.count('\0') == bss.ssid.size())
            continue;  // 隐藏网络
        const auto it = strongest.constFind(bss.ssid);
        if (it == strongest.constEnd() || it->level < bss.level)
            strongest.insert(bss.ssid, bss);
    }

    const auto makeItem = [&](const QByteArray &ssid, int netId) {
        NetworkItem item;
        item.ssid = ssid;
        item.netId = netId;
        const auto it = strongest.constFind(ssid);
        item.inRange = it != strongest.constEnd();
        if (item.inRange) {
            item.security = securityFromFlags(it->flags);
            item.secured = item.security != Security::Open;
            item.bars = barsForDbm(it->level);
        }
        return item;
    };
    const auto byStrength = [](const NetworkItem &a, const NetworkItem &b) {
        if (a.inRange != b.inRange)
            return a.inRange;
        if (a.bars != b.bars)
            return a.bars > b.bars;
        return a.ssid.toLower() < b.ssid.toLower();
    };

    QList<NetworkItem> saved, found;
    QSet<QByteArray> known;
    for (const SavedNetwork &network : qAsConst(m_networks)) {
        // 正在尝试的新网络还没保存，留在“其他网络”里显示进度
        if (m_attempt.active && m_attempt.isNew && network.ssid == m_attempt.ssid)
            continue;
        if (network.flags.contains("P2P-PERSISTENT") || known.contains(network.ssid))
            continue;
        known.insert(network.ssid);
        if (!(associated && network.ssid == currentSsid))
            saved.append(makeItem(network.ssid, network.id));
    }
    for (auto it = strongest.cbegin(); it != strongest.cend(); ++it) {
        if (!known.contains(it.key()) && !(associated && it.key() == currentSsid))
            found.append(makeItem(it.key(), -1));
    }
    std::sort(saved.begin(), saved.end(), byStrength);
    std::sort(found.begin(), found.end(), byStrength);
    m_saved.setItems(saved);
    m_found.setItems(found);

    m_current.clear();
    m_details.clear();
    if (associated) {
        const NetworkItem item = makeItem(currentSsid, currentId);
        bool haveRssi = false;
        int rssi = m_signal.value("RSSI").toInt(&haveRssi);
        if (!haveRssi || rssi <= -9999) {
            haveRssi = item.inRange;
            rssi = item.inRange ? strongest.value(currentSsid).level : -100;
        }
        const QByteArray keyMgmt = m_status.value("key_mgmt");
        const NetInfo info = NetInfo::read(m_infoInterface.isEmpty() ? m_client.interfaceName() : m_infoInterface);
        const int freq = m_status.value("freq").toInt();

        m_current = { { "ssid", QString::fromUtf8(currentSsid) }, { "netId", currentId },
                      { "bars", barsForDbm(rssi) }, { "secured", keyMgmt != "NONE" }, { "address", info.address } };
        const auto add = [this](const QString &label, const QString &value) {
            m_details.append(QVariantMap { { "label", label }, { "value", value.isEmpty() ? QStringLiteral("—") : value } });
        };
        add(QStringLiteral("网络名称"), QString::fromUtf8(currentSsid));
        add(QStringLiteral("安全性"), keyMgmt == "NONE" ? QStringLiteral("无") : QString::fromLatin1(keyMgmt));
        add(QStringLiteral("信号强度"), haveRssi ? QStringLiteral("%1 dBm").arg(rssi) : QString());
        add(QStringLiteral("频段"), freq > 0 ? QStringLiteral("%1 GHz，信道 %2")
                                                   .arg(freq < 3000 ? QStringLiteral("2.4") : freq < 5950 ? QStringLiteral("5") : QStringLiteral("6"))
                                                   .arg(channelForFrequency(freq)) : QString());
        const int speed = m_signal.value("LINKSPEED").toInt();
        add(QStringLiteral("连接速率"), speed > 0 ? QStringLiteral("%1 Mbps").arg(speed) : QString());
        add(QStringLiteral("IP 地址"), info.address);
        add(QStringLiteral("子网掩码"), info.netmask);
        add(QStringLiteral("网关"), info.gateway);
        add(QStringLiteral("DNS"), info.dns.join(QStringLiteral("、")));
        add(QStringLiteral("MAC 地址"), QString::fromLatin1(m_status.value("address")).toUpper());
        add(QStringLiteral("路由器 BSSID"), QString::fromLatin1(m_status.value("bssid")).toUpper());
    }
    emit changed();
}

void WifiManager::setEnabled(bool enabled)
{
    if (enabled == m_enabled || !m_client.isConnected() || isBusy())
        return;
    m_enabled = enabled;
    if (enabled) {
        QFile::remove(m_offFlag);
        m_client.request("RECONNECT");
        scan();
    } else {
        QFile flag(m_offFlag);
        if (!flag.open(QIODevice::WriteOnly))
            qWarning() << "cannot write" << m_offFlag << flag.errorString();
        m_client.request("DISCONNECT");
        // 立刻反映到界面，不等下一次刷新（否则旧状态会被当成“别的程序重新连上了”）
        ++m_generation;
        m_status.clear();
        m_signal.clear();
        endScan();
        rebuild();
    }
    m_refreshTimer.start();
    emit changed();
}

void WifiManager::scan()
{
    if (!m_client.isConnected() || !m_enabled || m_scanning || isBusy())
        return;
    m_scanning = true;
    m_lastScan.start();
    m_scanTimeout.start();
    emit changed();
    m_client.request("SCAN", [this](bool ok, const QByteArray &reply) {
        // FAIL-BUSY：已有扫描在进行，等它的结果就行
        if (!ok && !reply.startsWith("FAIL-BUSY"))
            endScan();
    });
}

void WifiManager::setPageActive(bool active)
{
    if (active == m_pageActive)
        return;
    m_pageActive = active;
    m_pollTimer.start(active ? 3000 : 10000);
    if (active) {
        m_refreshTimer.start();
        scan();
    }
}

const Bss *WifiManager::findBss(const QString &key) const
{
    const QByteArray ssid = QByteArray::fromHex(key.toLatin1());
    const Bss *best = nullptr;
    for (const Bss &bss : m_bss) {
        if (!ssid.isEmpty() && bss.ssid == ssid && (!best || bss.level > best->level))
            best = &bss;
    }
    return best;
}

QString WifiManager::checkPassword(const QString &key, const QString &password) const
{
    const Bss *bss = findBss(key);
    return bss ? WifiParser::checkPassword(securityFromFlags(bss->flags), password)
               : QStringLiteral("找不到该网络，可能已超出范围");
}

void WifiManager::beginAttempt(const QByteArray &ssid, int netId)
{
    m_attempt = Attempt();
    m_attempt.active = true;
    m_attempt.isNew = netId < 0;
    m_attempt.netId = netId;
    m_attempt.ssid = ssid;
    if (m_status.value("wpa_state") == "COMPLETED")
        m_attempt.previousId = m_status.value("id", "-1").toInt();
    m_connectTimer.start();
    emit changed();
}

void WifiManager::connectNew(const QString &key, const QString &password)
{
    const Bss *bss = findBss(key);
    if (!m_client.isConnected() || !m_enabled || isBusy() || !bss)
        return;
    const Security security = securityFromFlags(bss->flags);
    if (security == Security::Unsupported || !WifiParser::checkPassword(security, password).isEmpty())
        return;
    const QByteArray ssid = bss->ssid;
    const auto settings = credentials(security, password);
    beginAttempt(ssid, -1);

    m_client.request("ADD_NETWORK", [this, ssid, settings](bool ok, const QByteArray &reply) {
        bool isId = false;
        const int id = reply.trimmed().toInt(&isId);
        if (!m_attempt.active)
            return;
        if (!ok || !isId) {
            attemptFailed(QStringLiteral("无法添加网络"), false);
            return;
        }
        m_attempt.netId = id;
        const QByteArray prefix = "SET_NETWORK " + QByteArray::number(id) + ' ';
        QList<QByteArray> commands { prefix + "ssid " + ssid.toHex() };  // 十六进制，不受特殊字符影响
        for (const auto &setting : settings)
            commands.append(prefix + setting.first + ' ' + setting.second);
        commands.append("SELECT_NETWORK " + QByteArray::number(id));
        m_client.batch(commands, true, [this, id](bool ok, const QList<QByteArray> &) {
            if (!ok && m_attempt.active && m_attempt.netId == id)
                attemptFailed(QStringLiteral("网络参数无效"), false);
        });
    });
}

void WifiManager::connectSaved(int netId)
{
    if (!m_client.isConnected() || !m_enabled || isBusy())
        return;
    for (const NetworkItem &item : m_saved.items()) {
        if (item.netId != netId)
            continue;
        beginAttempt(item.ssid, netId);
        m_client.request("SELECT_NETWORK " + QByteArray::number(netId), [this, netId](bool ok, const QByteArray &) {
            if (!ok && m_attempt.active && m_attempt.netId == netId)
                attemptFailed(QStringLiteral("无法切换到该网络"), false);
        });
        return;
    }
}

void WifiManager::attemptSucceeded()
{
    m_attempt.finishing = true;
    m_connectTimer.stop();
    const int id = m_attempt.netId;
    m_client.request("LIST_NETWORKS", [this, id](bool, const QByteArray &reply) {
        QList<int> others;
        QList<QByteArray> queries;
        for (const SavedNetwork &network : parseNetworks(reply)) {
            if (network.id != id && !network.flags.contains("P2P-PERSISTENT")) {
                others.append(network.id);
                queries.append("GET_NETWORK " + QByteArray::number(network.id) + " priority");
            }
        }
        m_client.batch(queries, false, [this, id, others](bool, const QList<QByteArray> &priorities) {
            int highest = 0;
            for (const QByteArray &p : priorities)
                highest = qMax(highest, p.trimmed().toInt());
            // 最近连上的优先级最高，重启后先连它
            QList<QByteArray> commands { "SET_NETWORK " + QByteArray::number(id) + " priority " + QByteArray::number(highest + 1) };
            for (int other : others)
                commands.append(enableQuietly(other));
            commands.append("SAVE_CONFIG");
            m_client.batch(commands, false, [this](bool ok, const QList<QByteArray> &) {
                if (!m_attempt.active)
                    return;
                const QString ssid = connectingSsid();
                m_attempt = Attempt();
                refresh();
                emit changed();
                emit connected(ssid);
                if (!ok)
                    emit message(QStringLiteral("已连接，但网络没能保存，重启后需要重新连接"));
            });
        });
    });
}

QList<QByteArray> WifiManager::rollbackCommands() const
{
    QList<QByteArray> commands;
    if (m_attempt.isNew && m_attempt.netId >= 0)
        commands.append("REMOVE_NETWORK " + QByteArray::number(m_attempt.netId));
    if (m_attempt.previousId >= 0)
        commands.append("SELECT_NETWORK " + QByteArray::number(m_attempt.previousId));
    for (const SavedNetwork &network : m_networks) {
        const bool attempted = network.id == m_attempt.netId;
        if (network.id != m_attempt.previousId && !(attempted && m_attempt.isNew)
            && !network.flags.contains("P2P-PERSISTENT"))
            commands.append(enableQuietly(network.id));
    }
    if (m_attempt.previousId < 0)
        commands.append("RECONNECT");
    return commands;
}

void WifiManager::attemptFailed(const QString &text, bool passwordProblem)
{
    if (!m_attempt.active)
        return;
    m_connectTimer.stop();
    const Attempt attempt = m_attempt;
    const QList<QByteArray> commands = rollbackCommands();
    const QString ssid = connectingSsid();
    m_attempt = Attempt();
    m_restoring = true;
    ++m_generation;  // 丢掉还在路上的旧状态
    m_client.batch(commands, false, [this](bool, const QList<QByteArray> &) {
        m_restoring = false;
        refresh();
        emit changed();
    });
    emit changed();

    QString full = text;
    if (passwordProblem && !attempt.isNew)
        full += QStringLiteral("。如果路由器改过密码，请忘记此网络后重新连接");
    emit connectFailed(ssid, full,
                       passwordProblem && attempt.isNew ? QString::fromLatin1(attempt.ssid.toHex()) : QString());
}

void WifiManager::forget(int netId)
{
    if (!m_client.isConnected() || isBusy())
        return;
    const bool wasCurrent = m_current.value("netId", -1).toInt() == netId;
    QList<QByteArray> commands;
    // 同一个 SSID 可能存了多份，一起删掉，否则列表里还会出现
    QByteArray ssid;
    for (const SavedNetwork &network : qAsConst(m_networks)) {
        if (network.id == netId)
            ssid = network.ssid;
    }
    for (const SavedNetwork &network : qAsConst(m_networks)) {
        if (network.ssid == ssid)
            commands.append("REMOVE_NETWORK " + QByteArray::number(network.id));
    }
    if (commands.isEmpty())
        return;
    commands.append("SAVE_CONFIG");
    if (wasCurrent && m_enabled)
        commands.append("REASSOCIATE");  // 换到其他已保存的网络
    m_client.batch(commands, false, [this](bool ok, const QList<QByteArray> &) {
        if (!ok)
            emit message(QStringLiteral("忘记网络时出错"));
        refresh();
    });
}
