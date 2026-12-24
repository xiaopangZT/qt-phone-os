#include "audiocontrol.h"
#include "bootrestore.h"
#include "brightnesscontrol.h"
#include "wifimanager.h"

#include <phone/application.h>

#include <QDir>
#include <QFile>
#include <QQmlContext>

#ifndef SETTINGS_REAL_BOARD
#include "fakesupplicant.h"

// 宿主机仿真：在数据目录里造一个背光设备
static QString makeFakeBacklight(const QString &dataDir)
{
    const QString root = QDir(dataDir).filePath(QStringLiteral("fake-root"));
    const QString device = root + QStringLiteral("/sys/class/backlight/fake");
    QDir().mkpath(device);
    for (const char *name : { "max_brightness", "brightness" }) {
        QFile f(device + '/' + QLatin1String(name));
        if (!f.exists() && f.open(QIODevice::WriteOnly))
            f.write("255\n");
    }
    return root;
}
#endif

int main(int argc, char *argv[])
{
    Phone::Application app(argc, argv);
    const QString dataDir = app.dataDir().isEmpty() ? QDir::tempPath() : app.dataDir();

#ifdef SETTINGS_REAL_BOARD
    const QString ctrlDir = QStringLiteral("/var/run/wpa_supplicant");
    const QString offFlag = QStringLiteral("/var/run/phone-wifi-off");
    const QString infoInterface;
    const QString sysRoot = QStringLiteral("/");
#else
    // unix socket 路径最长 107 字节，不能放在很深的数据目录里
    const QString ctrlDir = QDir::temp().filePath(QStringLiteral("phone-fake-wpa-%1").arg(QCoreApplication::applicationPid()));
    FakeSupplicantThread supplicant(ctrlDir);
    supplicant.run([](FakeSupplicant &fake) {
        fake.delayMs = 1200;
        fake.addDemoNetworks();
    });
    const QString offFlag = ctrlDir + QStringLiteral("/off");
    const QString infoInterface = QStringLiteral("eth0");  // 用本机真实网卡的 IP 信息演示
    const QString sysRoot = makeFakeBacklight(dataDir);
#endif

    BootRestore restore(dataDir);
    BrightnessControl brightness(sysRoot, &restore);
    AudioControl audio(&restore);
    WifiManager wifi(ctrlDir, offFlag, infoInterface);

    QQmlContext *context = app.engine().rootContext();
    context->setContextProperty(QStringLiteral("wifi"), &wifi);
    context->setContextProperty(QStringLiteral("audio"), &audio);
    context->setContextProperty(QStringLiteral("brightness"), &brightness);
    context->setContextProperty(QStringLiteral("settingsVersion"), QStringLiteral(SETTINGS_VERSION));
    // 调试用：启动后直接打开某一页（wifi / info / author / password），配合 launcher --screenshot 远程截图
    context->setContextProperty(QStringLiteral("startPage"), qEnvironmentVariable("PHONE_SETTINGS_PAGE"));

    const int code = app.run(QUrl(QStringLiteral("qrc:/main.qml")));
#ifndef SETTINGS_REAL_BOARD
    QDir(ctrlDir).removeRecursively();
#endif
    return code;
}
