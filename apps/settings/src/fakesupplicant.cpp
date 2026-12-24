#include "fakesupplicant.h"

#include <QDir>
#include <QTimer>

#include <algorithm>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

FakeSupplicant::FakeSupplicant(const QString &dir, QObject *parent)
    : QObject(parent)
{
    QDir().mkpath(dir);
    m_path = QFile::encodeName(QDir(dir).filePath(QStringLiteral("wlan0")));
    ::unlink(m_path.constData());
    m_fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    qstrncpy(addr.sun_path, m_path.constData(), sizeof addr.sun_path);
    if (m_fd < 0 || ::bind(m_fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0)
        qFatal("FakeSupplicant: cannot bind %s", m_path.constData());
    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, [this] { onReadable(); });
}

FakeSupplicant::~FakeSupplicant()
{
    emitEvent("CTRL-EVENT-TERMINATING ");
    delete m_notifier;
    ::close(m_fd);
    ::unlink(m_path.constData());
}

void FakeSupplicant::addDemoNetworks()
{
    aps = {
        { "Home-5G", -48, "[WPA2-PSK-CCMP][ESS]", "12345678" },
        { "客厅的路由器", -60, "[WPA-PSK-CCMP+TKIP][WPA2-PSK-CCMP+TKIP][ESS]", "12345678" },
        { "Office", -66, "[WPA2-PSK-CCMP][ESS]", "12345678" },
        { "CoffeeShop Free", -58, "[ESS]", "" },
        { "WPA3-Only", -72, "[WPA2-SAE-CCMP][ESS]", "12345678" },
        { "Timeout-AP", -75, "[WPA2-PSK-CCMP][ESS]", "12345678", false },
        { "Company-EAP", -69, "[WPA2-EAP-CCMP][ESS]", "x" },
        { "Neighbor_2.4G", -83, "[WPA2-PSK-CCMP][ESS]", "12345678" },
        { "TP-LINK_8A20", -88, "[WPA2-PSK-CCMP][ESS]", "12345678" },
    };
    networks = { { 0, "Home-5G", "12345678", 1 }, { 1, "Office", "12345678" }, { 2, "已搬走的网络", "12345678" } };
    savedNetworks = networks;
    m_nextId = 3;
    currentId = 0;
}

FakeSupplicant::Network *FakeSupplicant::find(int id)
{
    for (Network &network : networks) {
        if (network.id == id)
            return &network;
    }
    return nullptr;
}

const FakeSupplicant::Ap *FakeSupplicant::findAp(const QByteArray &ssid) const
{
    for (const Ap &ap : aps) {
        if (ap.ssid == ssid)
            return &ap;
    }
    return nullptr;
}

QByteArray FakeSupplicant::encode(const QByteArray &ssid)
{
    QByteArray out;
    for (const char c : ssid) {
        if (c == '"' || c == '\\')
            out += QByteArray("\\") + c;
        else if (uchar(c) >= 32 && uchar(c) < 127)
            out += c;
        else
            out += "\\x" + QByteArray(1, c).toHex();
    }
    return out;
}

void FakeSupplicant::emitEvent(const QByteArray &text)
{
    const QByteArray message = "<3>" + text;
    for (const QByteArray &peer : qAsConst(m_monitors))
        ::sendto(m_fd, message.constData(), size_t(message.size()), 0,
                 reinterpret_cast<const sockaddr *>(peer.constData()), socklen_t(peer.size()));
}

void FakeSupplicant::onReadable()
{
    char buffer[4096];
    sockaddr_un from {};
    socklen_t fromLength = sizeof from;
    ssize_t n;
    while ((n = ::recvfrom(m_fd, buffer, sizeof buffer, 0, reinterpret_cast<sockaddr *>(&from), &fromLength)) >= 0) {
        const QByteArray peer(reinterpret_cast<const char *>(&from), int(fromLength));
        const QByteArray reply = handle(QByteArray(buffer, int(n)), peer);
        ::sendto(m_fd, reply.constData(), size_t(reply.size()), 0, reinterpret_cast<sockaddr *>(&from), fromLength);
        fromLength = sizeof from;
    }
}

void FakeSupplicant::associate()
{
    const int attempt = ++m_attempt;
    if (disconnected)
        return;
    Network *best = nullptr;
    for (Network &network : networks) {
        if (network.enabled && findAp(network.ssid) && (!best || network.priority > best->priority))
            best = &network;
    }
    if (!best) {
        QTimer::singleShot(delayMs, this, [this] { emitEvent("CTRL-EVENT-NETWORK-NOT-FOUND "); });
        return;
    }
    const int id = best->id;
    if (!findAp(best->ssid)->responsive)
        return;
    QTimer::singleShot(delayMs, this, [this, id, attempt] {
        Network *network = find(id);
        if (attempt != m_attempt || !network)
            return;
        const Ap *ap = findAp(network->ssid);
        if (ap && ap->password == network->password) {
            currentId = id;
            emitEvent("CTRL-EVENT-CONNECTED - Connection to 02:00:00:00:00:01 completed [id=" + QByteArray::number(id) + " id_str=]");
        } else {
            emitEvent("CTRL-EVENT-SSID-TEMP-DISABLED id=" + QByteArray::number(id) + " ssid=\"" + encode(network->ssid)
                      + "\" auth_failures=1 duration=10 reason=WRONG_KEY");
        }
    });
}

QByteArray FakeSupplicant::handle(const QByteArray &command, const QByteArray &peer)
{
    log.append(command);
    const QList<QByteArray> args = command.split(' ');
    const QByteArray name = args.first();
    const int id = args.value(1).toInt();

    if (name == "ATTACH") {
        m_monitors.insert(peer);
        return "OK\n";
    }
    if (name == "DETACH") {
        m_monitors.remove(peer);
        return "OK\n";
    }
    if (name == "STATUS") {
        const Network *network = find(currentId);
        QByteArray text;
        if (network)
            text = "bssid=02:00:00:00:00:01\nfreq=5180\nssid=" + encode(network->ssid) + "\nid=" + QByteArray::number(currentId)
                + "\nkey_mgmt=" + (network->password.isEmpty() ? "NONE" : "WPA2-PSK") + "\nwpa_state=COMPLETED\n";
        else
            text = disconnected ? "wpa_state=DISCONNECTED\n" : "wpa_state=SCANNING\n";
        return text + "address=02:00:00:00:00:99\n";
    }
    if (name == "SIGNAL_POLL") {
        const Network *network = find(currentId);
        const Ap *ap = network ? findAp(network->ssid) : nullptr;
        return ap ? "RSSI=" + QByteArray::number(ap->level) + "\nLINKSPEED=433\nFREQUENCY=5180\n" : QByteArray("FAIL\n");
    }
    if (name == "LIST_NETWORKS") {
        QByteArray text = "network id / ssid / bssid / flags\n";
        for (const Network &network : qAsConst(networks))
            text += QByteArray::number(network.id) + '\t' + encode(network.ssid) + "\tany\t"
                + (network.id == currentId ? "[CURRENT]" : network.enabled ? "" : "[DISABLED]") + '\n';
        return text;
    }
    if (name == "BSS") {
        // 每页只回 3 个，顺便测试分页
        QByteArray text;
        const int from = args.value(1).mid(6).chopped(1).toInt();
        for (int i = from; i < aps.size() && i < from + 3; ++i)
            text += "id=" + QByteArray::number(i) + "\nbssid=02:00:00:00:00:0" + QByteArray::number(i % 10) + "\nfreq=2437\nlevel="
                + QByteArray::number(aps[i].level) + "\nflags=" + aps[i].flags + "\nssid=" + encode(aps[i].ssid) + "\n====\n";
        return text;
    }
    if (name == "SCAN") {
        QTimer::singleShot(0, this, [this] { emitEvent("CTRL-EVENT-SCAN-STARTED "); });
        QTimer::singleShot(delayMs * 2, this, [this] { emitEvent("CTRL-EVENT-SCAN-RESULTS "); });
        return "OK\n";
    }
    if (name == "ADD_NETWORK") {
        networks.append({ m_nextId, {}, {}, 0, false });
        return QByteArray::number(m_nextId++) + '\n';
    }
    if (name == "SAVE_CONFIG") {
        savedNetworks = networks;
        return "OK\n";
    }
    if (name == "DISCONNECT") {
        disconnected = true;
        currentId = -1;
        ++m_attempt;
        emitEvent("CTRL-EVENT-DISCONNECTED bssid=02:00:00:00:00:01 reason=3 locally_generated=1");
        return "OK\n";
    }
    if (name == "RECONNECT" || name == "REASSOCIATE") {
        disconnected = false;
        if (name == "REASSOCIATE" || currentId < 0)
            associate();
        return "OK\n";
    }

    Network *network = find(id);
    if (!network)
        return "FAIL\n";
    if (name == "SET_NETWORK") {
        const QByteArray key = args.value(2);
        const QByteArray value = command.mid(command.indexOf(' ' + key + ' ') + key.size() + 2);
        if (key == "ssid")
            network->ssid = QByteArray::fromHex(value);
        else if (key == "psk" || key == "sae_password")
            network->password = value.startsWith('"') ? value.mid(1, value.lastIndexOf('"') - 1) : value;
        else if (key == "priority")
            network->priority = value.toInt();
        return "OK\n";
    }
    if (name == "GET_NETWORK")
        return QByteArray::number(network->priority);
    if (name == "ENABLE_NETWORK") {
        network->enabled = true;
        return "OK\n";
    }
    if (name == "SELECT_NETWORK") {
        disconnected = false;
        for (Network &n : networks)
            n.enabled = n.id == id;
        if (currentId != id) {
            currentId = -1;
            associate();
        }
        return "OK\n";
    }
    if (name == "REMOVE_NETWORK") {
        networks.erase(std::remove_if(networks.begin(), networks.end(), [id](const Network &n) { return n.id == id; }), networks.end());
        if (currentId == id)
            currentId = -1;
        ++m_attempt;
        return "OK\n";
    }
    return "UNKNOWN COMMAND\n";
}
