// 真实的 QtRemoteObjects 服务端（SystemService）对 SDK 客户端（Phone::System）：
// 每个接口都要触发对应的核心层行为；服务不可用时调用以失败结束。
#include "applifecycle.h"
#include "appregistry.h"
#include "fakelauncher.h"
#include "systemservice.h"
#include "testutil.h"

#include <phone/system.h>

#include <QRemoteObjectHost>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace TestUtil;

class TestSystemService : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;
    PhoneConfig m_config;
    AppRegistry *m_registry = nullptr;
    FakeLauncher *m_launcher = nullptr;
    AppLifecycle *m_lifecycle = nullptr;
    SystemService *m_service = nullptr;
    QRemoteObjectHost *m_host = nullptr;
    QUrl m_url;
    int m_serial = 0;

    // 以 callerId 身份连上服务的客户端
    Phone::System *client(const QString &callerId)
    {
        auto *c = new Phone::System(m_url, callerId, this);
        c->setTimeout(1000);
        return c;
    }

    // 启动应用并模拟它出窗口，使它成为前台应用
    void open(const QString &id, QObject *window)
    {
        QVERIFY(m_lifecycle->launch(id));
        m_lifecycle->windowCreated(m_lifecycle->pidOf(id), window);
    }

    // 等调用结束，返回 error（空表示成功）
    static QString result(Phone::Reply *reply)
    {
        QSignalSpy done(reply, &Phone::Reply::finished);
        if (!done.wait(5000))
            return QStringLiteral("<no finished signal>");
        return done.first().at(1).toString();
    }

private slots:
    void init()
    {
        const QString conf = QDir(m_tmp.path()).filePath("phone.conf");
        writeFile(conf, "[store]\nserverUrl=http://store.example:8000\n");
        m_config = PhoneConfig::load(conf, m_tmp.path());
        installApp(m_config.appsDir(), "com.example.alpha", manifestJson("com.example.alpha"));
        installApp(m_config.appsDir(), "com.example.beta", manifestJson("com.example.beta"));
        m_registry = new AppRegistry(m_config.appsDir(), phoneCurrentArch(), 1);
        m_registry->addBuiltin("system.store", "Store", QUrl());
        m_registry->rescan();
        m_launcher = new FakeLauncher;
        m_lifecycle = new AppLifecycle(m_config, m_registry, m_launcher, "phone-test-0");
        m_service = new SystemService(m_config, m_registry, m_lifecycle, 7);

        m_url = QUrl(QStringLiteral("local:phone-test-system-%1-%2").arg(QCoreApplication::applicationPid()).arg(++m_serial));
        m_host = new QRemoteObjectHost(m_url);
        QVERIFY(m_host->enableRemoting(m_service));
    }

    void cleanup()
    {
        qDeleteAll(findChildren<Phone::System *>());
        delete m_host;
        delete m_service;
        delete m_lifecycle;
        delete m_launcher;
        delete m_registry;
    }

    void clientSeesSystemInfo()
    {
        Phone::System *sys = client("com.example.alpha");
        QTRY_VERIFY(sys->isAvailable());
        QCOMPARE(sys->systemVersion(), 7);
        QCOMPARE(sys->serverUrl(), QString("http://store.example:8000"));
    }

    void clientSeesChangedServerUrl()  // 商店设置改了地址
    {
        Phone::System *sys = client("com.example.alpha");
        QTRY_VERIFY(sys->isAvailable());
        QSignalSpy changed(sys, &Phone::System::infoChanged);
        m_service->setStoreServerUrl(QUrl("http://new.example:9000"));
        QTRY_COMPARE(sys->serverUrl(), QString("http://new.example:9000"));
        QVERIFY(changed.count() >= 1);
    }

    void foregroundAppCanRequestHome()
    {
        QObject window;
        open("com.example.alpha", &window);
        QSignalSpy home(m_service, &SystemService::homeRequested);  // 界面据此收起商店、多任务
        QCOMPARE(result(client("com.example.alpha")->requestHome()), QString());
        QCOMPARE(m_lifecycle->foregroundAppId(), QString());
        QCOMPARE(home.count(), 1);
        QVERIFY(m_lifecycle->isRunning("com.example.alpha"));
    }

    void backgroundAppCannotRequestHome()
    {
        QObject wa, wb;
        open("com.example.alpha", &wa);
        open("com.example.beta", &wb);  // beta 在前台
        QVERIFY(!result(client("com.example.alpha")->requestHome()).isEmpty());
        QCOMPARE(m_lifecycle->foregroundAppId(), QString("com.example.beta"));
    }

    void foregroundAppCanLaunchAnotherApp()
    {
        QObject window;
        open("com.example.alpha", &window);
        QCOMPARE(result(client("com.example.alpha")->launchApp("com.example.beta")), QString());
        QVERIFY(m_lifecycle->isRunning("com.example.beta"));
        QCOMPARE(m_launcher->started.size(), 2);
    }

    void launchingUnknownAppFails()
    {
        QObject window;
        open("com.example.alpha", &window);
        QVERIFY(!result(client("com.example.alpha")->launchApp("com.example.nope")).isEmpty());
        QCOMPARE(m_launcher->started.size(), 1);
    }

    void backgroundAppCannotLaunchApps()
    {
        QObject window;
        open("com.example.alpha", &window);
        m_lifecycle->goHome();
        QVERIFY(!result(client("com.example.alpha")->launchApp("com.example.beta")).isEmpty());
        QVERIFY(!m_lifecycle->isRunning("com.example.beta"));
    }

    void launchingBuiltinAppIsHandedToShell()
    {
        QObject window;
        open("com.example.alpha", &window);
        QSignalSpy builtin(m_service, &SystemService::builtinOpenRequested);
        QCOMPARE(result(client("com.example.alpha")->launchApp("system.store")), QString());
        QCOMPARE(builtin.count(), 1);
        QCOMPARE(builtin.first().at(0).toString(), QString("system.store"));
    }

    void anyAppCanShowToast()
    {
        QSignalSpy toast(m_service, &SystemService::toastRequested);
        QCOMPARE(result(client("com.example.beta")->showToast("你好")), QString());  // 不要求在前台
        QCOMPARE(toast.count(), 1);
        QCOMPARE(toast.first().at(0).toString(), QString("com.example.beta"));
        QCOMPARE(toast.first().at(1).toString(), QString("你好"));
    }

    void callsFailWhenServiceIsUnavailable()
    {
        delete m_host;  // 没有服务端在监听
        m_host = nullptr;
        auto *sys = new Phone::System(QUrl("local:phone-test-nobody-listens"), "com.example.alpha", this);
        sys->setTimeout(300);
        QElapsedTimer t;
        t.start();
        QVERIFY(!result(sys->showToast("x")).isEmpty());
        QVERIFY(t.elapsed() < 2000);
        QVERIFY(!sys->isAvailable());
    }
};

QTEST_GUILESS_MAIN(TestSystemService)
#include "tst_systemservice.moc"
