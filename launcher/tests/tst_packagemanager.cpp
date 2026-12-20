#include "applifecycle.h"
#include "appregistry.h"
#include "fakelauncher.h"
#include "packageinstaller.h"
#include "packagemanager.h"
#include "packagetestutil.h"
#include "testhttpserver.h"

#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace TestUtil;

namespace {
constexpr int CloseTimeoutMs = 150;
constexpr int TermTimeoutMs = 150;
}

class TestPackageManager : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;
    PhoneConfig m_config;
    QNetworkAccessManager m_nam;
    TestHttpServer *m_http = nullptr;
    AppRegistry *m_registry = nullptr;
    FakeLauncher *m_launcher = nullptr;
    AppLifecycle *m_lifecycle = nullptr;
    PackageInstaller *m_installer = nullptr;
    PackageManager *m_manager = nullptr;

    PackageRef serveVersion(int versionCode)
    {
        QJsonObject m = manifestJson(AppId);
        m["versionCode"] = versionCode;
        m["version"] = QString("%1.0.0").arg(versionCode);
        const QByteArray data = validPackage(m).gzipped();
        const QString path = QStringLiteral("/pkg/%1.tpk").arg(versionCode);
        m_http->setRoute(path, { 200, data, -1 });
        return PackageRef { AppId, versionCode, m_http->url(path), sha256Hex(data), data.size() };
    }

    QPair<bool, QString> waitFor(QSignalSpy &spy)
    {
        if (spy.isEmpty() && !spy.wait(10000))
            return { false, QStringLiteral("timeout") };
        const QList<QVariant> args = spy.takeFirst();
        return { args.at(1).toBool(), args.at(2).toString() };
    }

    bool installVersion(int versionCode)
    {
        QSignalSpy done(m_manager, &PackageManager::installFinished);
        return m_manager->install(serveVersion(versionCode)) && waitFor(done).first;
    }

    int installedVersionCode() const
    {
        const AppRegistry::Entry *e = m_registry->find(AppId);
        return e ? e->manifest.versionCode : 0;
    }

    QString dataFile() const { return QDir(m_config.dataDir()).filePath(AppId + "/notes.txt"); }

    // 启动应用并让它出窗口，返回 pid
    qint64 runApp(QObject *window)
    {
        if (!m_lifecycle->launch(AppId))
            return -1;
        const qint64 pid = m_lifecycle->pidOf(AppId);
        if (window)
            m_lifecycle->windowCreated(pid, window);
        return pid;
    }

private slots:
    void init()
    {
        const QString root = m_tmp.filePath(QString::number(QDateTime::currentMSecsSinceEpoch()));
        writeFile(root + "/config/phone.conf",
                  QString("[lifecycle]\ncloseTimeoutMs=%1\ntermTimeoutMs=%2\n").arg(CloseTimeoutMs).arg(TermTimeoutMs).toUtf8());
        m_config = PhoneConfig::load(QString(), root);
        QVERIFY(m_config.ensureDirectories());
        m_http = new TestHttpServer;
        m_registry = new AppRegistry(m_config.appsDir(), phoneCurrentArch(), 1);
        m_registry->rescan();
        m_launcher = new FakeLauncher;
        m_lifecycle = new AppLifecycle(m_config, m_registry, m_launcher, "phone-test-0");
        m_installer = new PackageInstaller(m_config, m_registry, &m_nam, phoneCurrentArch(), 1);
        m_manager = new PackageManager(m_config, m_registry, m_lifecycle, m_installer);
    }

    void cleanup()
    {
        delete m_manager;
        delete m_installer;
        delete m_lifecycle;
        delete m_launcher;
        delete m_registry;
        delete m_http;
    }

    void updateKeepsAppData()
    {
        QVERIFY(installVersion(1));
        writeFile(dataFile(), "user data");

        QVERIFY(installVersion(2));

        QCOMPARE(installedVersionCode(), 2);
        QFile f(dataFile());
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("user data"));
    }

    void uninstallRemovesAppAndData()
    {
        QVERIFY(installVersion(1));
        writeFile(dataFile(), "user data");
        QSignalSpy done(m_manager, &PackageManager::uninstallFinished);

        QVERIFY(m_manager->uninstall(AppId));
        const auto result = waitFor(done);
        QVERIFY2(result.first, qPrintable(result.second));

        QVERIFY(!QFileInfo::exists(QDir(m_config.appsDir()).filePath(AppId)));
        QVERIFY(!QFileInfo::exists(QDir(m_config.dataDir()).filePath(AppId)));
        QVERIFY(!m_registry->find(AppId));
        QVERIFY(entriesIn(m_config.stagingDir()).isEmpty());
    }

    void uninstallRefusesUnknownAndBuiltinApps()
    {
        QVERIFY(!m_manager->uninstall(AppId));
        m_registry->addBuiltin(AppRegistry::StoreAppId, "Store", QUrl());
        QVERIFY(!m_manager->uninstall(AppRegistry::StoreAppId));
    }

    void updateStopsRunningAppBeforeReplacingIt()
    {
        QVERIFY(installVersion(1));
        QObject window;
        const qint64 pid = runApp(&window);
        QVERIFY(pid > 0);
        QSignalSpy closeRequested(m_lifecycle, &AppLifecycle::closeRequested);
        QSignalSpy done(m_manager, &PackageManager::installFinished);

        QVERIFY(m_manager->install(serveVersion(2)));
        QTRY_COMPARE(closeRequested.count(), 1);
        QCOMPARE(closeRequested.first().first().value<QObject *>(), &window);
        // 应用还没退出：不能动安装目录，也不能再次启动它
        QTest::qWait(CloseTimeoutMs / 3);
        QCOMPARE(installedVersionCode(), 1);
        QVERIFY(done.isEmpty());
        QVERIFY(!m_lifecycle->launch(AppId));

        m_launcher->finish(pid);  // 应用响应 close 退出
        const auto result = waitFor(done);
        QVERIFY2(result.first, qPrintable(result.second));
        QCOMPARE(installedVersionCode(), 2);
        QVERIFY(m_launcher->terminated.isEmpty());
        QVERIFY(m_lifecycle->launch(AppId));
    }

    void unresponsiveAppIsTerminatedThenKilled()
    {
        QVERIFY(installVersion(1));
        QObject window;
        const qint64 pid = runApp(&window);
        QSignalSpy closeRequested(m_lifecycle, &AppLifecycle::closeRequested);
        QSignalSpy done(m_manager, &PackageManager::uninstallFinished);

        QVERIFY(m_manager->uninstall(AppId));
        QTRY_COMPARE(closeRequested.count(), 1);
        QVERIFY(m_launcher->terminated.isEmpty());

        QTRY_COMPARE_WITH_TIMEOUT(m_launcher->terminated, QVector<qint64> { pid }, CloseTimeoutMs * 4);
        QVERIFY(m_launcher->killed.isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(m_launcher->killed, QVector<qint64> { pid }, TermTimeoutMs * 4);
        QVERIFY(QFileInfo::exists(QDir(m_config.appsDir()).filePath(AppId)));

        m_launcher->finish(pid, 9, true);
        const auto result = waitFor(done);
        QVERIFY2(result.first, qPrintable(result.second));
        QVERIFY(!m_registry->find(AppId));
    }

    void appWithoutWindowIsTerminatedDirectly()
    {
        QVERIFY(installVersion(1));
        const qint64 pid = runApp(nullptr);
        QSignalSpy closeRequested(m_lifecycle, &AppLifecycle::closeRequested);
        QSignalSpy done(m_manager, &PackageManager::uninstallFinished);

        QVERIFY(m_manager->uninstall(AppId));
        QTRY_COMPARE_WITH_TIMEOUT(m_launcher->terminated, QVector<qint64> { pid }, CloseTimeoutMs / 2);
        QVERIFY(closeRequested.isEmpty());
        m_launcher->finish(pid);
        QVERIFY(waitFor(done).first);
    }

    void operationsOnSameAppAreExclusive()
    {
        QVERIFY(installVersion(1));
        QObject window;
        runApp(&window);
        QVERIFY(m_manager->uninstall(AppId));
        QVERIFY(m_manager->isBusy(AppId));
        QVERIFY(!m_manager->uninstall(AppId));
        QVERIFY(!m_manager->install(serveVersion(2)));
    }
};

QTEST_GUILESS_MAIN(TestPackageManager)
#include "tst_packagemanager.moc"
