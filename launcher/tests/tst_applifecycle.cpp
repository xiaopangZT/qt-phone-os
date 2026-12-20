#include "applifecycle.h"
#include "appregistry.h"
#include "testutil.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace TestUtil;

// 记录启动请求、按需分配 pid 的假启动器。
class FakeLauncher : public ProcessLauncher
{
    Q_OBJECT
public:
    QVector<LaunchSpec> started;
    qint64 nextPid = 1000;
    bool failNext = false;

    qint64 start(const LaunchSpec &spec, QString *error) override
    {
        if (failNext) {
            failNext = false;
            *error = "boom";
            return -1;
        }
        started.push_back(spec);
        return nextPid++;
    }
    void finish(qint64 pid, int code = 0, bool crashed = false) { emit processFinished(pid, code, crashed); }
};

class TestAppLifecycle : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;
    PhoneConfig m_config;
    AppRegistry *m_registry = nullptr;
    FakeLauncher *m_launcher = nullptr;
    AppLifecycle *m_lifecycle = nullptr;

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
};

QTEST_GUILESS_MAIN(TestAppLifecycle)
#include "tst_applifecycle.moc"
