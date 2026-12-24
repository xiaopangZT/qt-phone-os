#include "netinfo.h"

#include <QFile>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>

namespace {

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QString ipv4(const in_addr &addr)
{
    char text[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &addr, text, sizeof text);
    return QString::fromLatin1(text);
}

} // namespace

QString NetInfo::parseGateway(const QByteArray &routes, const QString &interface)
{
    for (const QByteArray &line : routes.split('\n')) {
        const QList<QByteArray> cols = line.simplified().split(' ');
        if (cols.size() < 4 || QString::fromLatin1(cols.at(0)) != interface || cols.at(1) != "00000000")
            continue;
        in_addr addr {};
        // 内核按本机字节序打印网络字节序的整数，原样放回即可
        addr.s_addr = cols.at(2).toUInt(nullptr, 16);
        if (addr.s_addr != 0)
            return ipv4(addr);
    }
    return QString();
}

QStringList NetInfo::parseNameservers(const QByteArray &resolvConf)
{
    QStringList list;
    for (const QByteArray &line : resolvConf.split('\n')) {
        const QList<QByteArray> cols = line.simplified().split(' ');
        if (cols.size() >= 2 && cols.at(0) == "nameserver")
            list.append(QString::fromLatin1(cols.at(1)));
    }
    return list;
}

NetInfo NetInfo::read(const QString &interface)
{
    NetInfo info;
    ifaddrs *addrs = nullptr;
    if (getifaddrs(&addrs) == 0) {
        for (const ifaddrs *a = addrs; a; a = a->ifa_next) {
            if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || interface != QLatin1String(a->ifa_name))
                continue;
            info.address = ipv4(reinterpret_cast<const sockaddr_in *>(a->ifa_addr)->sin_addr);
            if (a->ifa_netmask)
                info.netmask = ipv4(reinterpret_cast<const sockaddr_in *>(a->ifa_netmask)->sin_addr);
            break;
        }
        freeifaddrs(addrs);
    }
    info.gateway = parseGateway(readFile(QStringLiteral("/proc/net/route")), interface);
    info.dns = parseNameservers(readFile(QStringLiteral("/etc/resolv.conf")));
    return info;
}
