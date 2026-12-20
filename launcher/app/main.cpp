#include "applifecycle.h"
#include "appregistry.h"
#include "boardstatus.h"
#include "packageinstaller.h"
#include "packagemanager.h"
#include "phoneconfig.h"
#include "processlauncher.h"
#include "storeclient.h"
#ifdef PHONE_HAVE_IPC
#include "systemservice.h"

#include <QRemoteObjectHost>
#endif

#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLockFile>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QTimer>
#include <QScreen>

Q_LOGGING_CATEGORY(lcLauncher, "phone.launcher")

namespace {

constexpr int LogicalWidth = 1080;
constexpr int LogicalHeight = 1240;
const char *const WaylandSocketName = "phone-0";

// 合成器要求 XDG_RUNTIME_DIR；板子上由 S50phone 设置，这里只兜底。
void ensureRuntimeDir()
{
    if (!qEnvironmentVariableIsEmpty("XDG_RUNTIME_DIR"))
        return;
    const QString dir = QStringLiteral("/tmp/phone-runtime");
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    qputenv("XDG_RUNTIME_DIR", dir.toLocal8Bit());
    qCWarning(lcLauncher) << "XDG_RUNTIME_DIR not set, using" << dir;
}

bool platformIsFullScreen()
{
    const QString p = QGuiApplication::platformName();
    return p.startsWith(QLatin1String("eglfs")) || p == QLatin1String("linuxfb");
}

} // namespace

int main(int argc, char *argv[])
{
    ensureRuntimeDir();
    // Launcher 自己的输入框用 qtvirtualkeyboard（ADR 0008）；板子上 S50phone 已设置，这里给宿主机兜底
    if (qEnvironmentVariableIsEmpty("QT_IM_MODULE"))
        qputenv("QT_IM_MODULE", "qtvirtualkeyboard");

    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral("phone-launcher"));
    QGuiApplication::setApplicationVersion(QStringLiteral(PHONE_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Phone launcher / Wayland compositor"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption rootOpt(QStringLiteral("root"), QStringLiteral("System root directory."), QStringLiteral("dir"));
    const QCommandLineOption configOpt(QStringLiteral("config"), QStringLiteral("Path to phone.conf."), QStringLiteral("file"));
    const QCommandLineOption scaleOpt(QStringLiteral("scale"), QStringLiteral("Window scale in windowed mode (default 1.0)."), QStringLiteral("factor"), QStringLiteral("1.0"));
    const QCommandLineOption shotOpt(QStringLiteral("screenshot"), QStringLiteral("Debug: save the output window to <file> after 4 s."), QStringLiteral("file"));
    const QCommandLineOption launchOpt(QStringLiteral("launch"), QStringLiteral("Debug: launch <appId> right after startup."), QStringLiteral("appId"));
    parser.addOptions({ rootOpt, configOpt, scaleOpt, shotOpt, launchOpt });
    parser.process(app);

    bool scaleOk = false;
    double scale = parser.value(scaleOpt).toDouble(&scaleOk);
    if (!scaleOk || scale <= 0.05 || scale > 4.0) {
        qCWarning(lcLauncher) << "invalid --scale, using 1.0";
        scale = 1.0;
    }

    PhoneConfig config = PhoneConfig::load(parser.value(configOpt), parser.value(rootOpt));
    config.applyLogging();
    if (!config.configFileFound())
        qCInfo(lcLauncher) << "config file not found, using defaults:" << config.configPath();
    QString dirError;
    if (!config.ensureDirectories(&dirError)) {
        qCCritical(lcLauncher) << dirError;
        return 1;
    }
    qCInfo(lcLauncher) << "root:" << config.root() << "platform:" << QGuiApplication::platformName();
    for (const QScreen *s : QGuiApplication::screens())
        qCInfo(lcLauncher) << "screen:" << s->name() << s->geometry() << "dpr" << s->devicePixelRatio();

    QLockFile lock(QDir(qEnvironmentVariable("XDG_RUNTIME_DIR")).filePath(QStringLiteral("phone-launcher.lock")));
    if (!lock.tryLock(100)) {
        qCCritical(lcLauncher) << "another launcher instance is running";
        return 1;
    }

    AppRegistry registry(config.appsDir(), phoneCurrentArch(), PHONE_SYSTEM_VERSION);
    registry.addBuiltin(QString::fromLatin1(AppRegistry::StoreAppId), QStringLiteral("商店"),
                        QUrl(QStringLiteral("qrc:/icons/store.svg")));
    registry.rescan();
    registry.setWatchEnabled(true);
    QProcessLauncher processLauncher;
    AppLifecycle lifecycle(config, &registry, &processLauncher, QString::fromLatin1(WaylandSocketName));

    QNetworkAccessManager network;
    PackageInstaller installer(config, &registry, &network, phoneCurrentArch(), PHONE_SYSTEM_VERSION);
    PackageManager packages(config, &registry, &lifecycle, &installer);
    StoreClient store(&config, phoneCurrentArch(), &registry, &packages, &network);
#ifdef PHONE_HAVE_IPC
    // 应用 → 系统的 IPC（ADR 0004）
    SystemService systemService(config, &registry, &lifecycle, PHONE_SYSTEM_VERSION);
    QRemoteObjectHost systemHost;
    if (!systemHost.setHostUrl(QUrl(QString::fromLatin1(SystemService::DefaultUrl))) || !systemHost.enableRemoting(&systemService))
        qCCritical(lcLauncher) << "system service unavailable:" << systemHost.lastError();
    QObject *systemServiceObject = &systemService;
    // 商店设置改了服务器地址：应用经 Phone::System 读到的也随之更新
    QObject::connect(&store, &StoreClient::serverUrlChanged, &systemService, [&] {
        systemService.setStoreServerUrl(config.serverUrl());
    });
#else
    QObject *systemServiceObject = nullptr;
    qCInfo(lcLauncher) << "built without QtRemoteObjects: system service disabled";
#endif

    qmlRegisterUncreatableType<StoreClient>("Phone.Launcher", 1, 0, "StoreClient", QStringLiteral("enum only"));

#ifdef PHONE_BOARD_SYSFS
    SysfsBoardStatus board;
    board.startPolling(5000);
#else
    FakeBoardStatus board;
    board.startPolling(2000);
#endif
    qmlRegisterUncreatableType<BoardStatus>("Phone.Launcher", 1, 0, "BoardStatus", QStringLiteral("enum only"));

    QQmlApplicationEngine engine;
    QQmlContext *ctx = engine.rootContext();
    ctx->setContextProperty(QStringLiteral("appRegistry"), &registry);
    ctx->setContextProperty(QStringLiteral("appLifecycle"), &lifecycle);
    ctx->setContextProperty(QStringLiteral("storeClient"), &store);
    ctx->setContextProperty(QStringLiteral("packageManager"), &packages);
    ctx->setContextProperty(QStringLiteral("systemService"), systemServiceObject);
    ctx->setContextProperty(QStringLiteral("boardStatus"), &board);
    ctx->setContextProperty(QStringLiteral("dockApps"), config.dockApps());
    ctx->setContextProperty(QStringLiteral("phoneLogicalWidth"), LogicalWidth);
    ctx->setContextProperty(QStringLiteral("phoneLogicalHeight"), LogicalHeight);
    ctx->setContextProperty(QStringLiteral("phoneWindowScale"), scale);
    ctx->setContextProperty(QStringLiteral("phoneFullScreen"), platformIsFullScreen());
    ctx->setContextProperty(QStringLiteral("phoneSocketName"), QString::fromLatin1(WaylandSocketName));

    engine.load(QUrl(QStringLiteral("qrc:/main.qml")));
    if (engine.rootObjects().isEmpty()) {
        qCCritical(lcLauncher) << "failed to load main.qml";
        return 1;
    }

    if (parser.isSet(launchOpt)) {
        const QString appId = parser.value(launchOpt);
        QObject *root = engine.rootObjects().first();
        QTimer::singleShot(500, root, [root, appId] {
            QMetaObject::invokeMethod(root, "openApp", Q_ARG(QVariant, appId));
        });
    }

    if (parser.isSet(shotOpt)) {
        const QString shotFile = parser.value(shotOpt);
        QTimer::singleShot(4000, &app, [shotFile] {
            for (QWindow *w : QGuiApplication::topLevelWindows()) {
                if (auto *qw = qobject_cast<QQuickWindow *>(w)) {
                    const bool ok = qw->grabWindow().save(shotFile);
                    qCInfo(lcLauncher) << "screenshot" << shotFile << (ok ? "saved" : "FAILED") << qw->size();
                    return;
                }
            }
            qCWarning(lcLauncher) << "screenshot: no QQuickWindow";
        });
    }
    return app.exec();
}
