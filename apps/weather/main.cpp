#include "weathercontroller.h"

#include <phone/application.h>

#include <QDir>
#include <QFont>
#include <QFontDatabase>
#include <QQmlContext>

int main(int argc, char *argv[])
{
    Phone::Application app(argc, argv);

    // 板子上是思源黑体，宿主机上是同一套字形的 Noto（没有 Light 字重）
    const QString sourceHan = QStringLiteral("Source Han Sans CN");
    const bool hasSourceHan = QFontDatabase().families().contains(sourceHan);
    app.setFont(QFont(hasSourceHan ? sourceHan : QStringLiteral("Noto Sans CJK SC")));

    WeatherConfig config;
    const QString fakeServer = qEnvironmentVariable("PHONE_WEATHER_HOST");  // 调试用：假服务器的地址，如 http://127.0.0.1:9000
    if (fakeServer.isEmpty()) {
        // <系统根目录>/config/weather，由 tools/weather-key.sh 放好
        config.credentialsDir = QDir(app.appDir()).absoluteFilePath(QStringLiteral("../../config/weather"));
    } else {
        // 真实私钥不能用在假服务器上，所以换一个目录，里面放测试用的凭据
        config.apiUrl = QUrl(fakeServer);
        config.credentialsDir = QDir(app.dataDir()).absoluteFilePath(QStringLiteral("test-credentials"));
    }
    WeatherController weather(config);

    qmlRegisterUncreatableType<WeatherController>("Weather", 1, 0, "WeatherController", QStringLiteral("由 C++ 创建"));
    app.engine().rootContext()->setContextProperty(QStringLiteral("weather"), &weather);
    return app.run(QUrl(QStringLiteral("qrc:/main.qml")));
}
