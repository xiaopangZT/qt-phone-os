#include "weathercontroller.h"

#include <phone/application.h>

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

    // 调试用：PHONE_WEATHER_HOST 是假服务器的地址，如 http://127.0.0.1:9123；PHONE_WEATHER_MOCK 是模拟数据的场景名；
    // PHONE_WEATHER_PAGE=city 直接打开城市面板
    //
    // 由引擎释放：界面先销毁，否则正常关闭时每个绑定都会报 TypeError
    auto *weather = new WeatherController(WeatherConfig::forApp(app.appDir(), app.dataDir(), qEnvironmentVariable("PHONE_WEATHER_HOST"),
                                                                qEnvironmentVariable("PHONE_WEATHER_MOCK")),
                                          &app.engine());

    qmlRegisterUncreatableType<WeatherController>("Weather", 1, 0, "WeatherController", QStringLiteral("由 C++ 创建"));
    app.engine().rootContext()->setContextProperty(QStringLiteral("weather"), weather);
    app.engine().rootContext()->setContextProperty(QStringLiteral("startPage"), qEnvironmentVariable("PHONE_WEATHER_PAGE"));
    return app.run(QUrl(QStringLiteral("qrc:/main.qml")));
}
