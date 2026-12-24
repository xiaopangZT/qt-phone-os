// 真机检查工具：不经界面直接驱动 WifiManager / BrightnessControl / AudioControl，在板子上通过 SSH 运行。
//   settings_boardcheck status | scan | wrong-password <ssid> | reconnect | brightness | audio
#include "audiocontrol.h"
#include "brightnesscontrol.h"
#include "wifimanager.h"

#include <QCoreApplication>
#include <QTextStream>
#include <QTime>
#include <QTimer>

static void say(const QString &text)
{
    QTextStream(stdout) << QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz ")) << text << '\n';
}

static void dump(WifiManager &wifi)
{
    for (const QVariant &row : wifi.details())
        say(QStringLiteral("  %1: %2").arg(row.toMap().value("label").toString(), row.toMap().value("value").toString()));
    say(QStringLiteral("saved=%1 found=%2").arg(wifi.savedNetworks()->count()).arg(wifi.foundNetworks()->count()));
    for (const NetworkItem &item : wifi.foundNetworks()->items())
        say(QStringLiteral("  [%1] %2 %3").arg(item.bars).arg(QString::fromUtf8(item.ssid), WifiParser::securityName(item.security)));
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QString mode = app.arguments().value(1, QStringLiteral("status"));

    if (mode == QLatin1String("brightness")) {
        BrightnessControl brightness(QStringLiteral("/"), nullptr);
        const int before = brightness.percent();
        say(QStringLiteral("available=%1 percent=%2 %3").arg(brightness.isAvailable()).arg(before).arg(brightness.reason()));
        brightness.setPercent(40);
        say(QStringLiteral("set 40 -> %1").arg(BrightnessControl(QStringLiteral("/"), nullptr).percent()));
        QTimer::singleShot(1500, &app, [&] {
            brightness.setPercent(before);
            say(QStringLiteral("restored -> %1").arg(BrightnessControl(QStringLiteral("/"), nullptr).percent()));
            app.quit();
        });
        return app.exec();
    }
    if (mode == QLatin1String("audio")) {
        AudioControl audio(nullptr);
        QTimer::singleShot(1000, &app, [&] {
            const int before = audio.percent();
            say(QStringLiteral("available=%1 percent=%2 %3").arg(audio.isAvailable()).arg(before).arg(audio.reason()));
            audio.setPercent(35);
            say(QStringLiteral("path=%1").arg(AudioControl::ensureSpeakerPath()));
            QTimer::singleShot(1000, &app, [&, before] {
                say(QStringLiteral("after set 35 -> %1").arg(audio.percent()));
                audio.setPercent(before);
                QTimer::singleShot(1000, &app, &QCoreApplication::quit);
            });
        });
        return app.exec();
    }

    WifiManager wifi(QStringLiteral("/var/run/wpa_supplicant"), QStringLiteral("/var/run/phone-wifi-off"));
    QObject::connect(&wifi, &WifiManager::connected, [&](const QString &ssid) { say(QStringLiteral("connected: ") + ssid); });
    QObject::connect(&wifi, &WifiManager::message, [&](const QString &text) { say(QStringLiteral("message: ") + text); });
    QObject::connect(&wifi, &WifiManager::connectFailed, [&](const QString &ssid, const QString &text, const QString &) {
        say(QStringLiteral("connectFailed: %1: %2").arg(ssid, text));
    });
    QString last;
    QObject::connect(&wifi, &WifiManager::changed, [&] {
        const QString now = QStringLiteral("enabled=%1 busy=%2 scanning=%3 current=%4 ip=%5").arg(wifi.isEnabled()).arg(wifi.isBusy())
                                .arg(wifi.isScanning()).arg(wifi.current().value("ssid").toString(), wifi.current().value("address").toString());
        if (now != last)
            say(now);
        last = now;
    });
    wifi.setPageActive(true);

    QTimer::singleShot(6000, &app, [&] {
        dump(wifi);
        if (mode == QLatin1String("wrong-password")) {
            const QString key = QString::fromLatin1(app.arguments().value(2).toUtf8().toHex());
            say(QStringLiteral("connectNew: ") + wifi.checkPassword(key, QStringLiteral("wrong-password-000")));
            wifi.connectNew(key, QStringLiteral("wrong-password-000"));
            QTimer::singleShot(45000, &app, &QCoreApplication::quit);
        } else if (mode == QLatin1String("reconnect")) {
            wifi.setEnabled(false);
            QTimer::singleShot(8000, &app, [&] { wifi.setEnabled(true); });
            QTimer::singleShot(30000, &app, &QCoreApplication::quit);
        } else {
            app.quit();
        }
    });
    const int code = app.exec();
    dump(wifi);
    return code;
}
