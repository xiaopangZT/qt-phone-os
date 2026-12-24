#pragma once

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>

// wpa_supplicant 控制接口文本的解析，都是纯函数。
namespace WifiParser {

enum class Security { Open, Psk, Sae, Unsupported };

struct Bss
{
    int id = -1;
    QByteArray ssid;  // 原始字节，不一定是 UTF-8
    QByteArray bssid;
    int freq = 0;
    int level = -100;  // dBm
    QByteArray flags;
};

struct SavedNetwork
{
    int id = -1;
    QByteArray ssid;
    QByteArray flags;
};

// 还原 wpa_supplicant 的 printf_encode 转义（\xNN、\"、\\、\n、\r、\t、\e）
QByteArray decodeSsid(const QByteArray &text);
QMap<QByteArray, QByteArray> parseKeyValues(const QByteArray &text);
QList<Bss> parseBssRange(const QByteArray &text);
QList<SavedNetwork> parseNetworks(const QByteArray &text);

Security securityFromFlags(const QByteArray &flags);
QString securityName(Security security);
// 信号格数 0–3，阈值和 Launcher 状态栏（boardstatus.cpp）一致
int barsForDbm(int dbm);
int channelForFrequency(int mhz);
// 事件里的 key=value，例如 id=3、reason=WRONG_KEY；没有则返回空
QByteArray eventField(const QByteArray &event, const QByteArray &key);

// 密码不合规时返回提示，合规返回空
QString checkPassword(Security security, const QString &password);
// 新网络除 ssid 以外要设置的变量（变量名、值），值已按配置文件语法加好引号
QList<QPair<QByteArray, QByteArray>> credentials(Security security, const QString &password);

} // namespace WifiParser
