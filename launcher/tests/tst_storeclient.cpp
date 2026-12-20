#include "applifecycle.h"
#include "appregistry.h"
#include "fakelauncher.h"
#include "packageinstaller.h"
#include "packagemanager.h"
#include "storeclient.h"
#include "testhttpserver.h"
#include "testutil.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace TestUtil;

class TestStoreClient : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;
    QString m_conf;
    PhoneConfig m_config;
    QNetworkAccessManager m_nam;
    TestHttpServer *m_serverA = nullptr;
    TestHttpServer *m_serverB = nullptr;
    AppRegistry *m_registry = nullptr;
    FakeLauncher *m_launcher = nullptr;
    AppLifecycle *m_lifecycle = nullptr;
    PackageInstaller *m_installer = nullptr;
    PackageManager *m_manager = nullptr;
    StoreClient *m_store = nullptr;

    // 服务器上的应用列表：ids 里每个应用一项
    static QByteArray listJson(const QStringList &ids)
    {
        QJsonArray a;
        for (const QString &id : ids)
            a.append(QJsonObject { { "id", id }, { "name", id }, { "version", "1.0.0" }, { "versionCode", 1 },
                                   { "arch", phoneCurrentArch() }, { "size", 10 }, { "sha256", QString(64, QLatin1Char('0')) },
                                   { "downloadUrl", "/dl/" + id } });
        return QJsonDocument(a).toJson();
    }

    static QByteArray readFile(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

    static QString baseOf(const TestHttpServer *s) { return s->url(QString()).toString(); }

    bool refreshAndWait()
    {
        QSignalSpy loading(m_store, &StoreClient::loadingChanged);
        m_store->refresh();
        return m_store->loading() && loading.wait(5000) && !m_store->loading();
    }

private slots:
    void init()
    {
        const QString root = m_tmp.filePath(QString::number(QDateTime::currentMSecsSinceEpoch()));
        m_serverA = new TestHttpServer;
        m_serverB = new TestHttpServer;
        m_serverA->setRoute("/api/v1/apps", { 200, listJson({ "com.a.one" }), -1 });
        m_serverB->setRoute("/api/v1/apps", { 200, listJson({ "com.b.one", "com.b.two" }), -1 });
        m_conf = root + "/config/phone.conf";
        writeFile(m_conf, ("; 注释\n[store]\nserverUrl=" + baseOf(m_serverA) + "\n").toUtf8());
        m_config = PhoneConfig::load(QString(), root);
        QVERIFY(m_config.ensureDirectories());
        m_registry = new AppRegistry(m_config.appsDir(), phoneCurrentArch(), 1);
        m_registry->rescan();
        m_launcher = new FakeLauncher;
        m_lifecycle = new AppLifecycle(m_config, m_registry, m_launcher, "phone-test-0");
        m_installer = new PackageInstaller(m_config, m_registry, &m_nam, phoneCurrentArch(), 1);
        m_manager = new PackageManager(m_config, m_registry, m_lifecycle, m_installer);
        m_store = new StoreClient(&m_config, phoneCurrentArch(), m_registry, m_manager, &m_nam);
    }

    void cleanup()
    {
        delete m_store;
        delete m_manager;
        delete m_installer;
        delete m_lifecycle;
        delete m_launcher;
        delete m_registry;
        delete m_serverA;
        delete m_serverB;
    }

    void savedServerUrlIsUsedAndPersisted()
    {
        QVERIFY(refreshAndWait());
        QCOMPARE(m_store->rowCount(), 1);

        QSignalSpy changed(m_store, &StoreClient::serverUrlChanged);
        const QString hostPort = baseOf(m_serverB).mid(int(strlen("http://")));
        QCOMPARE(m_store->saveServerUrl(hostPort), QString());  // 省略 http:// 也可以
        QCOMPARE(changed.count(), 1);
        QCOMPARE(m_store->serverUrlText(), baseOf(m_serverB));
        QCOMPARE(m_store->rowCount(), 0);  // 旧服务器的列表立即清掉
        // 保存后自动从新服务器刷新
        QVERIFY(m_store->loading());
        QTRY_VERIFY_WITH_TIMEOUT(!m_store->loading(), 5000);
        QCOMPARE(m_store->rowCount(), 2);
        QCOMPARE(m_store->error(), QString());

        QCOMPARE(PhoneConfig::load(m_conf).serverUrl(), QUrl(baseOf(m_serverB)));
    }

    void invalidServerUrlIsRejectedAndNothingChanges()
    {
        QVERIFY(refreshAndWait());
        const QByteArray before = readFile(m_conf);
        QSignalSpy changed(m_store, &StoreClient::serverUrlChanged);

        QVERIFY(!m_store->saveServerUrl("ftp://h").isEmpty());
        QVERIFY(!m_store->saveServerUrl("  ").isEmpty());

        QCOMPARE(changed.count(), 0);
        QCOMPARE(m_store->serverUrlText(), baseOf(m_serverA));
        QCOMPARE(m_store->rowCount(), 1);
        QCOMPARE(readFile(m_conf), before);
    }

    void cannotChangeServerWhileInstalling()  // 否则清空列表后收不到安装结果
    {
        QVERIFY(refreshAndWait());
        m_serverA->setRoute("/dl/com.a.one", { 200, QByteArray(1 << 20, 'x'), 1 << 10 });  // 下载到一半断开
        QSignalSpy finished(m_store, &StoreClient::installFinished);
        QVERIFY(m_store->install("com.a.one"));

        QVERIFY(!m_store->saveServerUrl(baseOf(m_serverB)).isEmpty());
        QCOMPARE(m_store->serverUrlText(), baseOf(m_serverA));
        QVERIFY(finished.wait(5000));  // 安装结果照常报告
        QCOMPARE(m_store->saveServerUrl(baseOf(m_serverB)), QString());
    }

    void testConnectionChecksTheGivenAddressWithoutSwitching()
    {
        QSignalSpy tested(m_store, &StoreClient::connectionTested);
        const auto result = [&tested]() -> QPair<bool, QString> {
            if (tested.isEmpty() && !tested.wait(5000))
                return { false, QStringLiteral("timeout") };
            const QList<QVariant> args = tested.takeFirst();
            return { args.at(0).toBool(), args.at(1).toString() };
        };

        m_store->testConnection(baseOf(m_serverB));
        QVERIFY(m_store->testing());
        auto r = result();
        QVERIFY2(r.first, qPrintable(r.second));
        QVERIFY2(r.second.contains("2 个应用"), qPrintable(r.second));
        QVERIFY(!m_store->testing());
        QCOMPARE(m_store->serverUrlText(), baseOf(m_serverA));  // 只是测试，不切换

        m_serverB->setRoute("/api/v1/apps", { 200, "{\"detail\": \"x\"}", -1 });
        m_store->testConnection(baseOf(m_serverB));
        QVERIFY(!result().first);

        m_serverB->setRoute("/api/v1/apps", { 500, "boom", -1 });
        m_store->testConnection(baseOf(m_serverB));
        QVERIFY(!result().first);

        m_store->testConnection("ftp://h");
        r = result();
        QVERIFY(!r.first);
        QVERIFY(!r.second.isEmpty());
        QVERIFY(!m_store->testing());
    }
};

QTEST_GUILESS_MAIN(TestStoreClient)
#include "tst_storeclient.moc"
