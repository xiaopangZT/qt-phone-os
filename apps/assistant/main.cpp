#include "appsettings.h"
#include "audioio.h"
#include "boardio.h"
#include "mockbackend.h"
#include "peripheralmanager.h"
#include "voicebackend.h"

#include <phone/application.h>

#include <QDir>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QQmlContext>

int main(int argc, char *argv[])
{
    Phone::Application app(argc, argv);
    const QString dataDir = app.dataDir().isEmpty() ? QDir::temp().filePath(QStringLiteral("phone-assistant")) : app.dataDir();

    // 西文用 Inter，它没有的字（中文）依次往后找
    for (const char *file : { ":/fonts/Inter-Regular.ttf", ":/fonts/Inter-SemiBold.ttf" })
        QFontDatabase::addApplicationFont(QLatin1String(file));
    QFont font;
    font.setFamilies({ QStringLiteral("Inter"), QStringLiteral("Source Han Sans CN"), QStringLiteral("Noto Sans CJK SC") });
    app.setFont(font);

    // PHONE_ASSISTANT_BACKEND=mock|real 可以覆盖默认值；模拟后端不碰真实外设
#ifdef ASSISTANT_REAL_BOARD
    const bool mock = qEnvironmentVariable("PHONE_ASSISTANT_BACKEND") == QLatin1String("mock");
    const bool realBoard = !mock;
#else
    const bool mock = qEnvironmentVariable("PHONE_ASSISTANT_BACKEND") != QLatin1String("real");
    const bool realBoard = false;
#endif

    std::unique_ptr<BoardIo> io;
    if (realBoard)
        io = std::make_unique<RealBoardIo>();
    else
        io = std::make_unique<FakeBoardIo>(dataDir + QStringLiteral("/fake-root"));
    QFile defaults(QStringLiteral(":/peripherals.default.json"));
    defaults.open(QIODevice::ReadOnly);

    AppSettings settings(dataDir + QStringLiteral("/config.json"));
    PeripheralManager peripherals(std::move(io), dataDir + QStringLiteral("/peripherals.json"), defaults.readAll());

    std::unique_ptr<Backend> backend;
    if (mock) {
        auto b = std::make_unique<MockBackend>(&peripherals);
        // 调试用：固定在某个状态，配合 launcher --screenshot 远程截图
        const QString preview = qEnvironmentVariable("PHONE_ASSISTANT_STATE");
        if (!preview.isEmpty())
            b->preview(preview);
        backend = std::move(b);
    } else {
        auto b = std::make_unique<VoiceBackend>(&settings, &peripherals, std::make_unique<SystemAudioIo>(), QStringLiteral(ASSISTANT_VERSION));
        QObject::connect(&peripherals, &PeripheralManager::reloaded, b.get(), &VoiceBackend::refreshTools);
        b->start();
        backend = std::move(b);
    }
    QObject::connect(&peripherals, &PeripheralManager::toolFinished, backend.get(), &Backend::addToolMessage);

    qmlRegisterUncreatableType<Backend>("Assistant", 1, 0, "Backend", QStringLiteral("由 C++ 创建"));
    qRegisterMetaType<ChatModel *>();
    QQmlContext *context = app.engine().rootContext();
    context->setContextProperty(QStringLiteral("backend"), backend.get());
    context->setContextProperty(QStringLiteral("settings"), &settings);
    context->setContextProperty(QStringLiteral("peripherals"), &peripherals);
    context->setContextProperty(QStringLiteral("appVersion"), QStringLiteral(ASSISTANT_VERSION));
    context->setContextProperty(QStringLiteral("startPage"), qEnvironmentVariable("PHONE_ASSISTANT_PAGE"));  // settings：直接打开设置页

    const int code = app.run(QUrl(QStringLiteral("qrc:/main.qml")));
    backend->cancelRecording();
    return code;
}
