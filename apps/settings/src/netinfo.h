#pragma once

#include <QString>
#include <QStringList>

// 网卡的 IPv4 信息，直接读内核和 resolv.conf。
struct NetInfo
{
    QString address;
    QString netmask;
    QString gateway;
    QStringList dns;

    static NetInfo read(const QString &interface);
    // /proc/net/route 的内容 → 该网卡默认路由的网关
    static QString parseGateway(const QByteArray &routes, const QString &interface);
    static QStringList parseNameservers(const QByteArray &resolvConf);
};
