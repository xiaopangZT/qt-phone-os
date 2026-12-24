#include "wifiparser.h"

namespace WifiParser {

QByteArray decodeSsid(const QByteArray &text)
{
    QByteArray out;
    for (int i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 >= text.size()) {
            out += text[i];
            continue;
        }
        const char c = text[++i];
        switch (c) {
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'e': out += '\033'; break;
        case 'x': {
            bool ok = false;
            const int value = text.mid(i + 1, 2).toInt(&ok, 16);
            if (ok) {
                out += char(value);
                i += 2;
            }
            break;
        }
        default: out += c; break;  // \\ 和 \"
        }
    }
    return out;
}

QMap<QByteArray, QByteArray> parseKeyValues(const QByteArray &text)
{
    QMap<QByteArray, QByteArray> map;
    for (const QByteArray &line : text.split('\n')) {
        const int eq = line.indexOf('=');
        if (eq > 0)
            map.insert(line.left(eq), line.mid(eq + 1));
    }
    return map;
}

QList<Bss> parseBssRange(const QByteArray &text)
{
    QList<Bss> list;
    Bss bss;
    for (const QByteArray &line : text.split('\n')) {
        if (line == "====") {
            if (bss.id >= 0)
                list.append(bss);
            bss = Bss();
            continue;
        }
        const int eq = line.indexOf('=');
        if (eq < 0)
            continue;
        const QByteArray key = line.left(eq);
        const QByteArray value = line.mid(eq + 1);
        if (key == "id")
            bss.id = value.toInt();
        else if (key == "ssid")
            bss.ssid = decodeSsid(value);
        else if (key == "bssid")
            bss.bssid = value;
        else if (key == "freq")
            bss.freq = value.toInt();
        else if (key == "level")
            bss.level = value.toInt();
        else if (key == "flags")
            bss.flags = value;
    }
    return list;
}

QList<SavedNetwork> parseNetworks(const QByteArray &text)
{
    QList<SavedNetwork> list;
    for (const QByteArray &line : text.split('\n')) {
        const QList<QByteArray> cols = line.split('\t');
        bool ok = false;
        const int id = cols.first().toInt(&ok);
        if (!ok || cols.size() < 2)  // 第一行是表头
            continue;
        list.append({ id, decodeSsid(cols.at(1)), cols.value(3) });
    }
    return list;
}

Security securityFromFlags(const QByteArray &flags)
{
    // 同时支持 PSK 和 SAE 的过渡模式按 PSK 连接，对网卡驱动的要求最低
    if (flags.contains("PSK"))
        return Security::Psk;
    if (flags.contains("SAE"))
        return Security::Sae;
    if (flags.contains("OWE-TRANS-OPEN"))
        return Security::Open;
    if (flags.contains("EAP") || flags.contains("WEP") || flags.contains("OWE") || flags.contains("[WPA")
        || flags.contains("OSEN"))
        return Security::Unsupported;
    return Security::Open;
}

QString securityName(Security security)
{
    switch (security) {
    case Security::Open: return QStringLiteral("无");
    case Security::Psk: return QStringLiteral("WPA/WPA2 个人级");
    case Security::Sae: return QStringLiteral("WPA3 个人级");
    case Security::Unsupported: break;
    }
    return QStringLiteral("不支持的加密方式");
}

int barsForDbm(int dbm)
{
    return dbm >= -55 ? 3 : dbm >= -70 ? 2 : dbm >= -85 ? 1 : 0;
}

int channelForFrequency(int mhz)
{
    if (mhz == 2484)
        return 14;
    if (mhz >= 2412 && mhz <= 2472)
        return (mhz - 2407) / 5;
    if (mhz >= 5955)
        return (mhz - 5950) / 5;
    if (mhz >= 5000)
        return (mhz - 5000) / 5;
    return 0;
}

QByteArray eventField(const QByteArray &event, const QByteArray &key)
{
    // 从后往前找：ssid="..." 在前面，内容由对方决定，不能让它冒充后面的字段
    int pos = event.size();
    while ((pos = event.lastIndexOf(key + '=', pos)) >= 0) {
        if (pos == 0 || event[pos - 1] == ' ' || event[pos - 1] == '[') {
            int end = pos + key.size() + 1;
            const int start = end;
            while (end < event.size() && event[end] != ' ' && event[end] != ']')
                ++end;
            return event.mid(start, end - start);
        }
        if (--pos < 0)
            break;
    }
    return QByteArray();
}

static bool isHexKey(const QString &s)
{
    if (s.size() != 64)
        return false;
    for (const QChar c : s) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
            return false;
    }
    return true;
}

QString checkPassword(Security security, const QString &password)
{
    if (security != Security::Psk && security != Security::Sae)
        return QString();
    for (const QChar c : password) {
        if (c.unicode() < 32 || c.unicode() > 126)
            return QStringLiteral("密码只能包含英文字母、数字和符号");
    }
    if (security == Security::Sae)
        return password.isEmpty() ? QStringLiteral("请输入密码") : QString();
    if (password.size() < 8 || (password.size() > 63 && !isHexKey(password)))
        return QStringLiteral("密码长度应为 8 到 63 个字符");
    return QString();
}

QList<QPair<QByteArray, QByteArray>> credentials(Security security, const QString &password)
{
    const QByteArray raw = password.toLatin1();
    // 值里的引号不用转义：wpa_supplicant 以最后一个引号作为结尾
    const QByteArray quoted = '"' + raw + '"';
    switch (security) {
    case Security::Psk:
        return { { "key_mgmt", "WPA-PSK" }, { "psk", isHexKey(password) ? raw : quoted } };
    case Security::Sae:
        return { { "key_mgmt", "SAE" }, { "ieee80211w", "2" }, { "sae_password", quoted } };
    default:
        return { { "key_mgmt", "NONE" } };
    }
}

} // namespace WifiParser
