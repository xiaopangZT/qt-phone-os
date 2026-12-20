#include "applifecycle.h"
#include "appregistry.h"
#include "fakelauncher.h"
#include "testutil.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace TestUtil;

class TestAppLifecycle : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;
    PhoneConfig m_config;
    AppRegistry *m_registry = nullptr;
    FakeLauncher *m_launcher = nullptr;
    AppLifecycle *m_lifecycle = nullptr;

    // 启动应用并模拟它创建窗口。
    void open(const QString &id, QObject *window)
    {
        QVERIFY(m_lifecycle->launch(id));
        m_lifecycle->windowCreated(m_lifecycle->pidOf(id), window);
    }

    // 用指定的后台上限重建 AppLifecycle。
    void useBackgroundLimit(int limit, int stepTimeoutMs = 3000, int startupTimeoutMs = 10000)
    {
        const QString conf = QDir(m_tmp.path()).filePath("limit.conf");
        writeFile(conf, QString("[lifecycle]\nbackgroundLimit=%1\ncloseTimeoutMs=%2\ntermTimeoutMs=%2\nstartupTimeoutMs=%3\n")
                            .arg(limit).arg(stepTimeoutMs).arg(startupTimeoutMs).toUtf8());
        m_config = PhoneConfig::load(conf, m_tmp.path());
        QCOMPARE(m_config.backgroundLimit(), limit);
        delete m_lifecycle;
        m_lifecycle = new AppLifecycle(m_config, m_registry, m_launcher, "phone-test-0");
    }

    QString appDir(const QString &id) const { return QDir(m_config.appsDir()).absoluteFilePath(id); }

private slots:
    void init()
    {
        m_config = PhoneConfig::load(QString(), m_tmp.path());
        installApp(m_config.appsDir(), "com.example.alpha", manifestJson("com.example.alpha"));
        installApp(m_config.appsDir(), "com.example.beta", manifestJson("com.example.beta"));
        m_registry = new AppRegistry(m_config.appsDir(), phoneCurrentArch(), 1);
        m_registry->rescan();
        m_launcher = new FakeLauncher;
        m_lifecycle = new AppLifecycle(m_config, m_registry, m_launcher, "phone-test-0");

        QProcessEnvironment base;
        base.insert("PATH", "/usr/bin");
        base.insert("XDG_RUNTIME_DIR", "/run/test");
        base.insert("LD_LIBRARY_PATH", "/usr/local/lib");
        base.insert("QT_QPA_PLATFORM", "eglfs");
        base.insert("QT_QPA_EGLFS_INTEGRATION", "eglfs_kms");
        base.insert("DISPLAY", ":0");
        base.insert("QT_IM_MODULE", "compose");
        base.insert("PHONE_APPENV_QT_QUICK_BACKEND", "software");
        m_lifecycle->setBaseEnvironment(base);
    }

    void cleanup()
    {
        delete m_lifecycle;
        delete m_launcher;
        delete m_registry;
    }

    void launchBuildsSpec()
    {
        QVERIFY(m_lifecycle->launch("com.example.alpha"));
        QCOMPARE(m_launcher->started.size(), 1);
        const LaunchSpec &s = m_launcher->started.first();
        const QString dir = appDir("com.example.alpha");
        const QString data = QDir(m_config.dataDir()).filePath("com.example.alpha");

        QCOMPARE(s.program, dir + "/bin/app");
        QCOMPARE(s.workingDirectory, dir);
        QVERIFY(s.arguments.isEmpty());

        const QProcessEnvironment &e = s.environment;
        QCOMPARE(e.value("WAYLAND_DISPLAY"), QString("phone-test-0"));
        QCOMPARE(e.value("QT_QPA_PLATFORM"), QString("wayland"));
        QCOMPARE(e.value("QT_IM_MODULE"), QString("qtvirtualkeyboard"));
        QCOMPARE(e.value("PHONE_APP_ID"), QString("com.example.alpha"));
        QCOMPARE(e.value("PHONE_APP_DIR"), dir);
        QCOMPARE(e.value("PHONE_APP_DATA"), data);
        QCOMPARE(e.value("LD_LIBRARY_PATH"), dir + "/lib:" + m_config.root() + "/lib:/usr/local/lib");
        QCOMPARE(e.value("QML2_IMPORT_PATH"), m_config.root() + "/qml");
        // 继承普通变量
        QCOMPARE(e.value("PATH"), QString("/usr/bin"));
        QCOMPARE(e.value("XDG_RUNTIME_DIR"), QString("/run/test"));
        // 启动器自身的显示配置不传给应用
        QVERIFY(!e.contains("QT_QPA_EGLFS_INTEGRATION"));
        QVERIFY(!e.contains("DISPLAY"));
        // PHONE_APPENV_ 前缀被去掉后传入
        QCOMPARE(e.value("QT_QUICK_BACKEND"), QString("software"));
        QVERIFY(!e.contains("PHONE_APPENV_QT_QUICK_BACKEND"));
        // 数据目录已创建
        QVERIFY(QFileInfo(data).isDir());
    }

    void appEnvPrefixCanOverrideDefaults()
    {
        QProcessEnvironment base;
        base.insert("PHONE_APPENV_QT_QPA_PLATFORM", "wayland-egl");
        m_lifecycle->setBaseEnvironment(base);
        QCOMPARE(m_lifecycle->launchSpecFor("com.example.alpha").environment.value("QT_QPA_PLATFORM"), QString("wayland-egl"));
    }

    void unknownAppFails()
    {
        QSignalSpy failed(m_lifecycle, &AppLifecycle::launchFailed);
        QVERIFY(!m_lifecycle->launch("com.example.nope"));
        QCOMPARE(failed.count(), 1);
        QVERIFY(m_launcher->started.isEmpty());
    }

    void startFailureReported()
    {
        QSignalSpy failed(m_lifecycle, &AppLifecycle::launchFailed);
        m_launcher->failNext = true;
        QVERIFY(!m_lifecycle->launch("com.example.alpha"));
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.first().at(1).toString(), QString("boom"));
        QVERIFY(!m_lifecycle->isRunning("com.example.alpha"));
    }

    void windowBringsAppToForeground()
    {
        QSignalSpy fg(m_lifecycle, &AppLifecycle::foregroundChanged);
        m_lifecycle->launch("com.example.alpha");
        QCOMPARE(m_lifecycle->foregroundAppId(), QString());  // 窗口出现前仍在桌面

        QObject window;
        m_lifecycle->windowCreated(m_lifecycle->pidOf("com.example.alpha"), &window);
        QCOMPARE(m_lifecycle->foregroundAppId(), QString("com.example.alpha"));
        QCOMPARE(m_lifecycle->foregroundWindow(), &window);
        QVERIFY(fg.count() >= 1);
    }

    void windowFromUnknownPidIgnored()
    {
        QObject window;
        m_lifecycle->windowCreated(4242, &window);
        QCOMPARE(m_lifecycle->foregroundAppId(), QString());
    }

    void goHomeKeepsAppRunning()
    {
        m_lifecycle->launch("com.example.alpha");
        QObject window;
        m_lifecycle->windowCreated(m_lifecycle->pidOf("com.example.alpha"), &window);
        m_lifecycle->goHome();
        QCOMPARE(m_lifecycle->foregroundAppId(), QString());
        QVERIFY(m_lifecycle->foregroundWindow() == nullptr);
        QVERIFY(m_lifecycle->isRunning("com.example.alpha"));
    }

    void relaunchRunningAppDoesNotStartTwice()
    {
        m_lifecycle->launch("com.example.alpha");
        m_lifecycle->launch("com.example.alpha");  // 窗口未出现前重复点击
        QCOMPARE(m_launcher->started.size(), 1);

        QObject window;
        m_lifecycle->windowCreated(m_lifecycle->pidOf("com.example.alpha"), &window);
        m_lifecycle->goHome();
        QVERIFY(m_lifecycle->launch("com.example.alpha"));
        QCOMPARE(m_launcher->started.size(), 1);
        QCOMPARE(m_lifecycle->foregroundAppId(), QString("com.example.alpha"));
    }

    void switchingBetweenApps()
    {
        m_lifecycle->launch("com.example.alpha");
        m_lifecycle->launch("com.example.beta");
        QObject wa, wb;
        m_lifecycle->windowCreated(m_lifecycle->pidOf("com.example.alpha"), &wa);
        m_lifecycle->windowCreated(m_lifecycle->pidOf("com.example.beta"), &wb);
        QCOMPARE(m_lifecycle->foregroundAppId(), QString("com.example.beta"));
        m_lifecycle->launch("com.example.alpha");
        QCOMPARE(m_lifecycle->foregroundWindow(), &wa);
    }

    void windowDestroyedReturnsHome()
    {
        m_lifecycle->launch("com.example.alpha");
        auto *window = new QObject;
        m_lifecycle->windowCreated(m_lifecycle->pidOf("com.example.alpha"), window);
        delete window;
        QCOMPARE(m_lifecycle->foregroundAppId(), QString());
        QVERIFY(m_lifecycle->foregroundWindow() == nullptr);
    }

    void processExitClearsState()
    {
        QSignalSpy exited(m_lifecycle, &AppLifecycle::appExited);
        m_lifecycle->launch("com.example.alpha");
        const qint64 pid = m_lifecycle->pidOf("com.example.alpha");
        QObject window;
        m_lifecycle->windowCreated(pid, &window);

        m_launcher->finish(pid, 3, true);
        QCOMPARE(exited.count(), 1);
        QCOMPARE(exited.first().at(0).toString(), QString("com.example.alpha"));
        QCOMPARE(exited.first().at(2).toBool(), true);
        QVERIFY(!m_lifecycle->isRunning("com.example.alpha"));
        QCOMPARE(m_lifecycle->foregroundAppId(), QString());

        // 退出后可以再次启动
        QVERIFY(m_lifecycle->launch("com.example.alpha"));
        QCOMPARE(m_launcher->started.size(), 2);
    }

    void runningAppsOrderedByRecentUse()
    {
        QObject wa, wb;
        open("com.example.alpha", &wa);
        open("com.example.beta", &wb);
        QCOMPARE(m_lifecycle->runningApps(), QStringList({ "com.example.beta", "com.example.alpha" }));

        m_lifecycle->goHome();
        m_lifecycle->launch("com.example.alpha");  // 切回已运行的应用
        QCOMPARE(m_lifecycle->runningApps(), QStringList({ "com.example.alpha", "com.example.beta" }));
    }

    void closedAppLeavesRunningList()
    {
        QObject wa, wb;
        open("com.example.alpha", &wa);
        open("com.example.beta", &wb);
        QSignalSpy changed(m_lifecycle, &AppLifecycle::runningAppsChanged);

        const qint64 pid = m_lifecycle->pidOf("com.example.alpha");
        m_lifecycle->stop("com.example.alpha");
        // 停止过程中就不再列出（卡片立即消失），不必等进程退出
        QCOMPARE(m_lifecycle->runningApps(), QStringList({ "com.example.beta" }));
        QVERIFY(changed.count() >= 1);

        m_launcher->finish(pid);  // 应用响应 close 后退出
        QCOMPARE(m_lifecycle->runningApps(), QStringList({ "com.example.beta" }));
    }

    void exceedingBackgroundLimitStopsLeastRecentlyUsed()
    {
        useBackgroundLimit(1);
        installApp(m_config.appsDir(), "com.example.gamma", manifestJson("com.example.gamma"));
        m_registry->rescan();
        QSignalSpy closeReq(m_lifecycle, &AppLifecycle::closeRequested);

        QObject wa, wb, wg;
        open("com.example.alpha", &wa);
        open("com.example.beta", &wb);  // 后台：alpha，未超限
        QCOMPARE(closeReq.count(), 0);

        open("com.example.gamma", &wg);  // 后台：beta、alpha，超限 1 个
        QCOMPARE(closeReq.count(), 1);
        QCOMPARE(closeReq.first().at(0).value<QObject *>(), &wa);

        m_launcher->finish(m_lifecycle->pidOf("com.example.alpha"));
        QCOMPARE(m_lifecycle->runningApps(), QStringList({ "com.example.gamma", "com.example.beta" }));
    }

    void goingHomeCountsFormerForegroundAsBackground()
    {
        useBackgroundLimit(1);
        QSignalSpy closeReq(m_lifecycle, &AppLifecycle::closeRequested);
        QObject wa, wb;
        open("com.example.alpha", &wa);
        open("com.example.beta", &wb);
        QCOMPARE(closeReq.count(), 0);

        m_lifecycle->goHome();  // 后台：beta、alpha
        QCOMPARE(closeReq.count(), 1);
        QCOMPARE(closeReq.first().at(0).value<QObject *>(), &wa);
    }

    void unkillableAppIsNotEvictedAgain()
    {
        useBackgroundLimit(1, 10);
        installApp(m_config.appsDir(), "com.example.gamma", manifestJson("com.example.gamma"));
        m_registry->rescan();
        QSignalSpy stopped(m_lifecycle, &AppLifecycle::appStopped);
        QObject wa, wb, wg;
        open("com.example.alpha", &wa);
        open("com.example.beta", &wb);
        open("com.example.gamma", &wg);  // 淘汰 alpha，但它连 SIGKILL 都不理
        QTRY_COMPARE(stopped.count(), 1);
        QCOMPARE(m_launcher->killed.size(), 1);

        m_lifecycle->launch("com.example.beta");  // 在 beta、gamma 之间切换，后台始终只有一个正常应用
        m_lifecycle->launch("com.example.gamma");
        QTest::qWait(50);
        QCOMPARE(m_launcher->killed.size(), 1);  // 没有再对 alpha 走一遍停止流程
        QCOMPARE(m_launcher->terminated.size(), 1);
    }

    void windowArrivingAfterStartupTimeoutIsIgnored()
    {
        useBackgroundLimit(4, 3000, 20);
        QSignalSpy failed(m_lifecycle, &AppLifecycle::launchFailed);
        QSignalSpy crashed(m_lifecycle, &AppLifecycle::appCrashed);
        m_lifecycle->launch("com.example.alpha");
        const qint64 pid = m_lifecycle->pidOf("com.example.alpha");
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(m_launcher->terminated, QVector<qint64>({ pid }));

        QObject window;  // 被杀之前窗口才出现
        m_lifecycle->windowCreated(pid, &window);
        QCOMPARE(m_lifecycle->foregroundAppId(), QString());

        m_launcher->finish(pid, 0, true);  // 被 SIGTERM 终止
        QCOMPARE(crashed.count(), 0);
        QVERIFY(!m_lifecycle->isRunning("com.example.alpha"));
    }

    void appStillStartingIsNotCountedAsBackground()
    {
        useBackgroundLimit(1);
        QSignalSpy closeReq(m_lifecycle, &AppLifecycle::closeRequested);
        QObject wa;
        open("com.example.alpha", &wa);
        m_lifecycle->goHome();  // 后台：alpha
        m_lifecycle->launch("com.example.beta");  // 窗口还没出现
        QCOMPARE(closeReq.count(), 0);
        QVERIFY(m_launcher->terminated.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestAppLifecycle)
#include "tst_applifecycle.moc"
