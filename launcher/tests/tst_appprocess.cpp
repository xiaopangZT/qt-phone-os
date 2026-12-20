// AppLifecycle 和真实 QProcessLauncher 一起跑小脚本：崩溃判定、启动超时、日志写入与滚动。
// 窗口事件仍由测试调用 windowCreated() 模拟。
#include "applifecycle.h"
#include "appregistry.h"
#include "testutil.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace TestUtil;

class TestAppProcess : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;
    PhoneConfig m_config;
    AppRegistry *m_registry = nullptr;
    QProcessLauncher *m_launcher = nullptr;
    AppLifecycle *m_lifecycle = nullptr;

    // 安装一个可执行文件为 sh 脚本的应用。
    void installScript(const QString &id, const QByteArray &body)
    {
        installApp(m_config.appsDir(), id, manifestJson(id));
        writeFile(QDir(m_config.appsDir()).filePath(id + "/bin/app"), "#!/bin/sh\n" + body + "\n", true);
        m_registry->rescan();
    }

    QString logPath(const QString &id) const { return QDir(m_config.logsDir()).filePath(id + ".log"); }

    static QByteArray readAll(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

private slots:
    void init()
    {
        QVERIFY(m_tmp.isValid());
        const QString conf = QDir(m_tmp.path()).filePath("phone.conf");
        writeFile(conf, "[lifecycle]\nstartupTimeoutMs=300\ncloseTimeoutMs=200\ntermTimeoutMs=200\n");
        m_config = PhoneConfig::load(conf, m_tmp.path());
        m_registry = new AppRegistry(m_config.appsDir(), phoneCurrentArch(), 1);
        m_launcher = new QProcessLauncher;
        m_lifecycle = new AppLifecycle(m_config, m_registry, m_launcher, "phone-test-0");
    }

    void cleanup()
    {
        delete m_lifecycle;
        delete m_launcher;  // 会杀掉还在跑的子进程
        delete m_registry;
    }

    void crashingAppIsReported_data()
    {
        QTest::addColumn<QByteArray>("script");
        QTest::newRow("signal") << QByteArray("kill -SEGV $$");
        QTest::newRow("nonzero exit") << QByteArray("exit 3");
    }

    void crashingAppIsReported()
    {
        QFETCH(QByteArray, script);
        installScript("com.example.crash", script);
        QSignalSpy crashed(m_lifecycle, &AppLifecycle::appCrashed);
        QVERIFY(m_lifecycle->launch("com.example.crash"));
        QTRY_COMPARE(crashed.count(), 1);
        QCOMPARE(crashed.first().at(0).toString(), QString("com.example.crash"));
        QVERIFY(!m_lifecycle->isRunning("com.example.crash"));
    }

    void normalExitIsNotACrash()
    {
        installScript("com.example.quit", "exit 0");
        QSignalSpy crashed(m_lifecycle, &AppLifecycle::appCrashed);
        QSignalSpy exited(m_lifecycle, &AppLifecycle::appExited);
        m_lifecycle->launch("com.example.quit");
        QTRY_COMPARE(exited.count(), 1);
        QCOMPARE(crashed.count(), 0);
    }

    void stoppedAppIsNotACrash()
    {
        installScript("com.example.idle", "exec sleep 30");
        QSignalSpy crashed(m_lifecycle, &AppLifecycle::appCrashed);
        QSignalSpy stopped(m_lifecycle, &AppLifecycle::appStopped);
        m_lifecycle->launch("com.example.idle");
        m_lifecycle->stop("com.example.idle");  // 没有窗口：直接 SIGTERM
        QTRY_COMPARE(stopped.count(), 1);
        QCOMPARE(crashed.count(), 0);
    }

    void appWithoutWindowTimesOut()
    {
        installScript("com.example.nowindow", "exec sleep 30");
        QSignalSpy failed(m_lifecycle, &AppLifecycle::launchFailed);
        QSignalSpy crashed(m_lifecycle, &AppLifecycle::appCrashed);
        QSignalSpy exited(m_lifecycle, &AppLifecycle::appExited);
        m_lifecycle->launch("com.example.nowindow");

        QTRY_COMPARE(failed.count(), 1);  // startupTimeoutMs=300
        QCOMPARE(failed.first().at(0).toString(), QString("com.example.nowindow"));
        QTRY_COMPARE(exited.count(), 1);  // 进程被杀掉
        QVERIFY(!m_lifecycle->isRunning("com.example.nowindow"));
        QCOMPARE(crashed.count(), 0);     // 已经报过启动失败，不再报崩溃
    }

    void windowInTimeCancelsStartupTimeout()
    {
        installScript("com.example.ok", "exec sleep 30");
        QSignalSpy failed(m_lifecycle, &AppLifecycle::launchFailed);
        m_lifecycle->launch("com.example.ok");
        QObject window;
        m_lifecycle->windowCreated(m_lifecycle->pidOf("com.example.ok"), &window);
        QTest::qWait(600);
        QCOMPARE(failed.count(), 0);
        QVERIFY(m_lifecycle->isRunning("com.example.ok"));
    }

    void outputGoesToAppLog()
    {
        installScript("com.example.talk", "echo to-stdout; echo to-stderr >&2");
        QSignalSpy exited(m_lifecycle, &AppLifecycle::appExited);
        m_lifecycle->launch("com.example.talk");
        QTRY_COMPARE(exited.count(), 1);

        const QByteArray log = readAll(logPath("com.example.talk"));
        QVERIFY2(log.contains("to-stdout\n"), log.constData());
        QVERIFY2(log.contains("to-stderr\n"), log.constData());
    }

    void floodingAppLogIsRotated()
    {
        // 约 3 MiB 输出，最后一行做标记
        installScript("com.example.flood", "yes 0123456789abcdef | head -c 3000000; echo LAST-LINE");
        QSignalSpy exited(m_lifecycle, &AppLifecycle::appExited);
        m_lifecycle->launch("com.example.flood");
        QTRY_COMPARE_WITH_TIMEOUT(exited.count(), 1, 15000);

        const QString log = logPath("com.example.flood");
        const qint64 limit = 1024 * 1024;
        QVERIFY(QFileInfo(log).size() <= limit);
        QVERIFY(QFileInfo(log + ".1").size() > 0);
        QVERIFY(QFileInfo(log + ".1").size() <= limit);
        QVERIFY(!QFileInfo::exists(log + ".2"));
        QVERIFY(readAll(log).contains("LAST-LINE\n"));  // 最新的输出在当前文件里
    }
};

QTEST_GUILESS_MAIN(TestAppProcess)
#include "tst_appprocess.moc"
