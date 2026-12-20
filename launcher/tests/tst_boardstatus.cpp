// SysfsBoardStatus 读一个伪造的根目录（<root>/sys/class/...、<root>/proc/net/wireless）。
#include "boardstatus.h"
#include "testutil.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace TestUtil;

class TestBoardStatus : public QObject
{
    Q_OBJECT

    QTemporaryDir *m_root = nullptr;

    QString path(const QString &rel) const { return QDir(m_root->path()).filePath(rel); }
    void put(const QString &rel, const QByteArray &content) { writeFile(path(rel), content); }

    void addBattery(const QString &name, int capacity, const QByteArray &status)
    {
        put("sys/class/power_supply/" + name + "/type", "Battery\n");
        put("sys/class/power_supply/" + name + "/capacity", QByteArray::number(capacity) + "\n");
        put("sys/class/power_supply/" + name + "/status", status + "\n");
    }

    void addIface(const QString &name, const QByteArray &operstate, bool wireless)
    {
        put("sys/class/net/" + name + "/operstate", operstate + "\n");
        if (wireless)
            QDir().mkpath(path("sys/class/net/" + name + "/wireless"));
    }

    // /proc/net/wireless：两行表头 + 每个无线网卡一行（link 质量、level dBm、noise）
    void putWireless(const QList<QPair<QByteArray, int>> &levels)
    {
        QByteArray text = "Inter-| sta-|   Quality        |   Discarded packets               | Missed | WE\n"
                          " face | tus | link level noise |  nwid  crypt   frag  retry   misc | beacon | 22\n";
        for (const auto &l : levels)
            text += " " + l.first + ": 0000    5.  " + QByteArray::number(l.second) + ".  -91.       0      0      0      0      0        0\n";
        put("proc/net/wireless", text);
    }

private slots:
    void init() { m_root = new QTemporaryDir; }
    void cleanup() { delete m_root; }

    void noBatteryMeansExternalPower()
    {
        put("sys/class/power_supply/ac/type", "Mains\n");  // 只有外部电源
        SysfsBoardStatus board(m_root->path());
        board.refresh();
        QVERIFY(!board.batteryPresent());
    }

    void readsBatteryLevelAndCharging()
    {
        addBattery("battery", 57, "Charging");
        SysfsBoardStatus board(m_root->path());
        board.refresh();
        QVERIFY(board.batteryPresent());
        QCOMPARE(board.batteryLevel(), 57);
        QVERIFY(board.charging());

        QSignalSpy changed(&board, &BoardStatus::changed);
        addBattery("battery", 56, "Discharging");
        board.refresh();
        QCOMPARE(board.batteryLevel(), 56);
        QVERIFY(!board.charging());
        QCOMPARE(changed.count(), 1);

        board.refresh();  // 没变化不发信号
        QCOMPARE(changed.count(), 1);
    }

    void noInterfaceUpMeansNoNetwork()
    {
        addIface("lo", "unknown", false);
        addIface("eth0", "down", false);
        addIface("wlan1", "unknown", true);  // 板子上的第二个无线网卡就是这样
        SysfsBoardStatus board(m_root->path());
        board.refresh();
        QCOMPARE(board.networkType(), BoardStatus::NoNetwork);
    }

    void wifiStrengthFromSignalLevel_data()
    {
        QTest::addColumn<int>("dbm");
        QTest::addColumn<int>("bars");
        QTest::newRow("strong") << -32 << 3;
        QTest::newRow("good") << -60 << 2;
        QTest::newRow("weak") << -80 << 1;
        QTest::newRow("very weak") << -95 << 0;
    }

    void wifiStrengthFromSignalLevel()
    {
        QFETCH(int, dbm);
        QFETCH(int, bars);
        addIface("eth0", "down", false);
        addIface("wlan0", "up", true);
        addIface("wlan1", "unknown", true);
        putWireless({ { "wlan0", dbm }, { "wlan1", -2 } });
        SysfsBoardStatus board(m_root->path());
        board.refresh();
        QCOMPARE(board.networkType(), BoardStatus::Wifi);
        QCOMPARE(board.wifiStrength(), bars);
    }

    void wiredWhenOnlyEthernetIsUp()
    {
        addIface("eth0", "up", false);
        addIface("wlan0", "down", true);
        SysfsBoardStatus board(m_root->path());
        board.refresh();
        QCOMPARE(board.networkType(), BoardStatus::Ethernet);
    }

    void wifiPreferredOverEthernet()
    {
        addIface("eth0", "up", false);
        addIface("wlan0", "up", true);
        putWireless({ { "wlan0", -60 } });
        SysfsBoardStatus board(m_root->path());
        board.refresh();
        QCOMPARE(board.networkType(), BoardStatus::Wifi);
    }

    void noBacklight()
    {
        SysfsBoardStatus board(m_root->path());
        board.refresh();
        QCOMPARE(board.brightness(), -1);
        board.setBrightness(50);  // 没有背光时什么也不做
        QCOMPARE(board.brightness(), -1);
    }

    void readsAndWritesBacklightAsPercent()
    {
        put("sys/class/backlight/backlight/max_brightness", "255\n");
        put("sys/class/backlight/backlight/brightness", "255\n");
        SysfsBoardStatus board(m_root->path());
        board.refresh();
        QCOMPARE(board.brightness(), 100);

        board.setBrightness(40);
        QFile f(path("sys/class/backlight/backlight/brightness"));
        f.open(QIODevice::ReadOnly);
        QCOMPARE(f.readAll().trimmed(), QByteArray("102"));  // 40% × 255
        QCOMPARE(board.brightness(), 40);

        board.setBrightness(0);  // 不允许调黑
        QCOMPARE(board.brightness(), BoardStatus::MinBrightness);
    }
};

QTEST_GUILESS_MAIN(TestBoardStatus)
#include "tst_boardstatus.moc"
