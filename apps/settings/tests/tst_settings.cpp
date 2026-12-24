#include "bootrestore.h"
#include "brightnesscontrol.h"
#include "fakesupplicant.h"
#include "netinfo.h"
#include "wifimanager.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace WifiParser;

class TestSettings : public QObject
{
    Q_OBJECT

    // 一套假服务 + 管理器；管理器先析构
    struct Fixture
    {
        QTemporaryDir dir;
        FakeSupplicantThread server { dir.path() + "/ctrl" };
        std::unique_ptr<WifiManager> wifi;

        Fixture()
        {
            server.run([](FakeSupplicant &f) { f.addDemoNetworks(); });
            start();
        }
        void start()
        {
            wifi.reset(new WifiManager(dir.path() + "/ctrl", dir.path() + "/off", "lo"));
            QTRY_VERIFY(wifi->isAvailable());
            QTRY_VERIFY(wifi->foundNetworks()->count() + wifi->savedNetworks()->count() > 0);
        }
        QList<FakeSupplicant::Network> networks()
        {
            QList<FakeSupplicant::Network> list;
            server.run([&](FakeSupplicant &f) { list = f.networks; });
            return list;
        }
        QList<FakeSupplicant::Network> saved()
        {
            QList<FakeSupplicant::Network> list;
            server.run([&](FakeSupplicant &f) { list = f.savedNetworks; });
            return list;
        }
        QString current() { return wifi->current().value("ssid").toString(); }
        static QString key(const QByteArray &ssid) { return QString::fromLatin1(ssid.toHex()); }
        static bool contains(NetworkListModel *model, const QByteArray &ssid)
        {
            for (const NetworkItem &item : model->items())
                if (item.ssid == ssid)
                    return true;
            return false;
        }
    };

private slots:
    void parsesSsidEscapes()
    {
        QCOMPARE(decodeSsid("\\xe5\\xae\\xb6 \\\"a\\\\b\\\""), QByteArray("家 \"a\\b\""));
        QCOMPARE(decodeSsid("abc\\"), QByteArray("abc\\"));
        QCOMPARE(decodeSsid("\\x00"), QByteArray(1, '\0'));
    }

    void detectsSecurity()
    {
        QCOMPARE(securityFromFlags("[ESS]"), Security::Open);
        QCOMPARE(securityFromFlags("[WPA2-PSK-CCMP][WPS][ESS]"), Security::Psk);
        QCOMPARE(securityFromFlags("[WPA2-PSK+SAE-CCMP][ESS]"), Security::Psk);
        QCOMPARE(securityFromFlags("[WPA2-SAE-CCMP][ESS]"), Security::Sae);
        QCOMPARE(securityFromFlags("[WPA2-EAP-CCMP][ESS]"), Security::Unsupported);
        QCOMPARE(securityFromFlags("[WEP][ESS]"), Security::Unsupported);
        QCOMPARE(securityFromFlags("[OWE-TRANS-OPEN][ESS]"), Security::Open);
    }

    void readsEventFields()
    {
        // SSID 由对方控制，不能冒充后面的字段
        const QByteArray event = "CTRL-EVENT-SSID-TEMP-DISABLED id=3 ssid=\"x reason=OK\" auth_failures=1 duration=10 reason=WRONG_KEY";
        QCOMPARE(eventField(event, "id"), QByteArray("3"));
        QCOMPARE(eventField(event, "reason"), QByteArray("WRONG_KEY"));
        QCOMPARE(eventField("CTRL-EVENT-CONNECTED - Connection to aa completed [id=12 id_str=]", "id"), QByteArray("12"));
        QVERIFY(eventField("CTRL-EVENT-CONNECTED ", "id").isEmpty());
    }

    void checksPasswords()
    {
        QVERIFY(!checkPassword(Security::Psk, "1234567").isEmpty());
        QVERIFY(checkPassword(Security::Psk, "12345678").isEmpty());
        QVERIFY(checkPassword(Security::Psk, QString(64, 'a')).isEmpty());
        QVERIFY(!checkPassword(Security::Psk, QString(64, 'z')).isEmpty());
        QVERIFY(!checkPassword(Security::Psk, QStringLiteral("密码密码密码密码")).isEmpty());
        QVERIFY(!checkPassword(Security::Psk, "1234567\n8").isEmpty());
        QCOMPARE(credentials(Security::Psk, "ab\"cd efgh").at(1).second, QByteArray("\"ab\"cd efgh\""));
    }

    void parsesNetInfo()
    {
        const QByteArray routes = "Iface\tDestination\tGateway\tFlags\n"
                                  "wlan0\t00000000\t011FA8C0\t0003\t0\t0\t3003\t00000000\n"
                                  "wlan0\t001FA8C0\t00000000\t0001\t0\t0\t3003\t00FFFFFF\n";
        QCOMPARE(NetInfo::parseGateway(routes, "wlan0"), QStringLiteral("192.168.31.1"));
        QVERIFY(NetInfo::parseGateway(routes, "eth0").isEmpty());
        QCOMPARE(NetInfo::parseNameservers("# x\nnameserver 1.1.1.1\nsearch a\nnameserver\t8.8.8.8\n"),
                 QStringList({ "1.1.1.1", "8.8.8.8" }));
    }

    void modelKeepsRowsWhenUpdating()
    {
        NetworkListModel model;
        const auto item = [](const char *ssid, int bars) { NetworkItem i; i.ssid = ssid; i.bars = bars; return i; };
        model.setItems({ item("a", 1), item("b", 1), item("c", 1) });
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        model.setItems({ item("c", 3), item("a", 1), item("d", 1) });
        QCOMPARE(reset.count(), 0);
        QCOMPARE(model.count(), 3);
        QCOMPARE(model.items().at(0).ssid, QByteArray("c"));
        QCOMPARE(model.items().at(0).bars, 3);
        QCOMPARE(model.items().at(2).ssid, QByteArray("d"));
    }

    void listsNetworks()
    {
        Fixture f;
        QCOMPARE(f.current(), QStringLiteral("Home-5G"));
        QVERIFY(!Fixture::contains(f.wifi->savedNetworks(), "Home-5G"));
        QVERIFY(Fixture::contains(f.wifi->savedNetworks(), "Office"));
        QVERIFY(!Fixture::contains(f.wifi->foundNetworks(), "Office"));
        QVERIFY(Fixture::contains(f.wifi->foundNetworks(), "客厅的路由器"));  // 分页读全
        QVERIFY(Fixture::contains(f.wifi->foundNetworks(), "TP-LINK_8A20"));
        QVERIFY(!f.wifi->savedNetworks()->items().last().inRange);
    }

    void scanFinishes()
    {
        Fixture f;
        f.wifi->scan();
        QVERIFY(f.wifi->isScanning());
        QTRY_VERIFY(!f.wifi->isScanning());
    }

    void connectsToNewNetworkAndSaves()
    {
        Fixture f;
        QSignalSpy ok(f.wifi.get(), &WifiManager::connected);
        f.wifi->connectNew(Fixture::key("客厅的路由器"), "12345678");
        QVERIFY(f.wifi->isBusy());
        QTRY_COMPARE(ok.count(), 1);
        QTRY_COMPARE(f.current(), QStringLiteral("客厅的路由器"));
        const auto saved = f.saved();
        QCOMPARE(saved.size(), 4);
        for (const auto &network : saved)
            QVERIFY(network.enabled);  // 否则重启后连不回其他网络
        QVERIFY(saved.last().priority > saved.first().priority);
        QVERIFY(Fixture::contains(f.wifi->savedNetworks(), "Home-5G"));
    }

    void wrongPasswordRestoresPreviousNetwork()
    {
        Fixture f;
        QSignalSpy failed(f.wifi.get(), &WifiManager::connectFailed);
        f.wifi->connectNew(Fixture::key("客厅的路由器"), "00000000");
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(failed.at(0).at(1).toString(), QStringLiteral("密码错误"));
        QCOMPARE(failed.at(0).at(2).toString(), Fixture::key("客厅的路由器"));
        QTRY_COMPARE(f.current(), QStringLiteral("Home-5G"));
        QCOMPARE(f.networks().size(), 3);
        for (const auto &network : f.networks())
            QVERIFY(network.enabled);
        QCOMPARE(f.saved().size(), 3);
        QTRY_VERIFY(!f.wifi->isBusy());
    }

    void timeoutRestoresPreviousNetwork()
    {
        Fixture f;
        f.wifi->setConnectTimeout(300);
        QSignalSpy failed(f.wifi.get(), &WifiManager::connectFailed);
        f.wifi->connectNew(Fixture::key("Timeout-AP"), "12345678");
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(failed.at(0).at(1).toString().contains(QStringLiteral("超时")));
        QTRY_COMPARE(f.current(), QStringLiteral("Home-5G"));
        QCOMPARE(f.networks().size(), 3);
    }

    void quittingMidConnectRestoresPreviousNetwork()
    {
        Fixture f;
        f.wifi->connectNew(Fixture::key("Timeout-AP"), "12345678");
        QTRY_COMPARE(f.networks().size(), 4);
        bool selected = false;
        QTRY_VERIFY((f.server.run([&](FakeSupplicant &s) { selected = s.log.last().startsWith("SELECT") || selected; }), selected));
        f.wifi.reset();
        QTRY_COMPARE(f.networks().size(), 3);
        int current = -1;
        QTRY_VERIFY((f.server.run([&](FakeSupplicant &s) { current = s.currentId; }), current == 0));
    }

    void switchesToSavedNetwork()
    {
        Fixture f;
        QSignalSpy ok(f.wifi.get(), &WifiManager::connected);
        f.wifi->connectSaved(1);
        QTRY_COMPARE(ok.count(), 1);
        QTRY_COMPARE(f.current(), QStringLiteral("Office"));
        for (const auto &network : f.saved())
            QVERIFY(network.enabled);
    }

    void switchOffDoesNotTouchConfigAndIsRemembered()
    {
        Fixture f;
        f.wifi->setEnabled(false);
        QVERIFY(!f.wifi->isEnabled());
        QTest::qWait(300);
        QVERIFY(!f.wifi->isEnabled());
        QVERIFY(f.current().isEmpty());
        f.wifi.reset();
        f.wifi.reset(new WifiManager(f.dir.path() + "/ctrl", f.dir.path() + "/off", "lo"));
        QVERIFY(!f.wifi->isEnabled());  // 重新打开应用仍显示关闭
        QTRY_VERIFY(f.wifi->isAvailable());
        f.wifi->setEnabled(true);
        QTRY_COMPARE(f.current(), QStringLiteral("Home-5G"));
        bool savedConfig = false;
        f.server.run([&](FakeSupplicant &s) { savedConfig = s.log.contains("SAVE_CONFIG"); });
        QVERIFY(!savedConfig);
    }

    void forgetsNetwork()
    {
        Fixture f;
        f.wifi->forget(1);
        QTRY_COMPARE(f.saved().size(), 2);
        QTRY_VERIFY(Fixture::contains(f.wifi->foundNetworks(), "Office"));
        QVERIFY(!Fixture::contains(f.wifi->savedNetworks(), "Office"));
    }

    void survivesSupplicantRestart()
    {
        QTemporaryDir dir;
        std::unique_ptr<FakeSupplicantThread> server(new FakeSupplicantThread(dir.path() + "/ctrl"));
        WifiManager wifi(dir.path() + "/ctrl", dir.path() + "/off", "lo");
        QTRY_VERIFY(wifi.isAvailable());
        server.reset();
        QTRY_VERIFY(!wifi.isAvailable());
        server.reset(new FakeSupplicantThread(dir.path() + "/ctrl"));
        QTRY_VERIFY_WITH_TIMEOUT(wifi.isAvailable(), 8000);
    }

    void brightnessClampsAndSaves()
    {
        QTemporaryDir dir;
        const QString device = dir.path() + "/sys/class/backlight/bl";
        QVERIFY(QDir().mkpath(device));
        const auto write = [&](const char *name, const char *text) {
            QFile file(device + '/' + name);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        };
        write("max_brightness", "255\n");
        write("brightness", "128\n");
        BootRestore restore(dir.path());
        BrightnessControl brightness(dir.path(), &restore);
        QVERIFY(brightness.isAvailable());
        QCOMPARE(brightness.percent(), 50);
        brightness.setPercent(0);
        QCOMPARE(brightness.percent(), 5);
        QFile file(device + "/brightness");
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll().trimmed(), QByteArray("13"));
        brightness.save();
        QCOMPARE(BootRestore(dir.path()).value("brightness_percent"), QStringLiteral("5"));
    }

    void brightnessExplainsWhenUnsupported()
    {
        QTemporaryDir dir;
        BrightnessControl brightness(dir.path(), nullptr);
        QVERIFY(!brightness.isAvailable());
        QVERIFY(!brightness.reason().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestSettings)
#include "tst_settings.moc"
