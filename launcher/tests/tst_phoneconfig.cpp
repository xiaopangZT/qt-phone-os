#include "phoneconfig.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

class TestPhoneConfig : public QObject
{
    Q_OBJECT

private:
    static void writeFile(const QString &path, const QByteArray &content)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(content);
    }

private slots:
    void missingFileUsesDefaults()
    {
        QTemporaryDir tmp;
        const PhoneConfig cfg = PhoneConfig::load(tmp.filePath("nope.conf"));
        QVERIFY(!cfg.configFileFound());
        QCOMPARE(cfg.root(), QStringLiteral("/opt/phone"));
        QCOMPARE(cfg.backgroundLimit(), PhoneConfig::DefaultBackgroundLimit);
        QCOMPARE(cfg.startupTimeoutMs(), PhoneConfig::DefaultStartupTimeoutMs);
        QCOMPARE(cfg.logLevel(), PhoneConfig::LogLevel::Info);
        QVERIFY(cfg.serverUrl().isEmpty());
    }

    void dockDefaultsToStore()
    {
        QTemporaryDir tmp;
        const PhoneConfig cfg = PhoneConfig::load(tmp.filePath("nope.conf"));
        QCOMPARE(cfg.dockApps(), QStringList({ "system.store" }));
    }

    void dockReadsListTrimsDedupsAndCapsAtFour()
    {
        QTemporaryDir tmp;
        const QString conf = tmp.filePath("phone.conf");
        writeFile(conf, "[desktop]\ndock=com.a, system.store ,com.a,com.b,com.c,com.d\n");
        QCOMPARE(PhoneConfig::load(conf).dockApps(), QStringList({ "com.a", "system.store", "com.b", "com.c" }));
    }

    void dockCanBeSingleOrEmpty()
    {
        QTemporaryDir tmp;
        const QString conf = tmp.filePath("phone.conf");
        writeFile(conf, "[desktop]\ndock=com.a\n");
        QCOMPARE(PhoneConfig::load(conf).dockApps(), QStringList({ "com.a" }));
        writeFile(conf, "[desktop]\ndock=\n");
        QCOMPARE(PhoneConfig::load(conf).dockApps(), QStringList());
    }

    void readsAllKeys()
    {
        QTemporaryDir tmp;
        const QString conf = tmp.filePath("phone.conf");
        writeFile(conf,
                  "[system]\nroot=" + tmp.filePath("r").toUtf8() + "\nlogLevel=debug\n"
                  "[store]\nserverUrl=http://192.168.1.10:8000\n"
                  "[lifecycle]\nbackgroundLimit=6\nstartupTimeoutMs=5000\n");
        const PhoneConfig cfg = PhoneConfig::load(conf);
        QVERIFY(cfg.configFileFound());
        QCOMPARE(cfg.root(), tmp.filePath("r"));
        QCOMPARE(cfg.logLevel(), PhoneConfig::LogLevel::Debug);
        QCOMPARE(cfg.serverUrl(), QUrl("http://192.168.1.10:8000"));
        QCOMPARE(cfg.backgroundLimit(), 6);
        QCOMPARE(cfg.startupTimeoutMs(), 5000);
    }

    void invalidValuesFallBack()
    {
        QTemporaryDir tmp;
        const QString conf = tmp.filePath("phone.conf");
        writeFile(conf, "[store]\nserverUrl=ftp://x\n[lifecycle]\nbackgroundLimit=0\nstartupTimeoutMs=abc\n[system]\nlogLevel=loud\n");
        const PhoneConfig cfg = PhoneConfig::load(conf);
        QVERIFY(cfg.serverUrl().isEmpty());
        QCOMPARE(cfg.backgroundLimit(), PhoneConfig::DefaultBackgroundLimit);
        QCOMPARE(cfg.startupTimeoutMs(), PhoneConfig::DefaultStartupTimeoutMs);
        QCOMPARE(cfg.logLevel(), PhoneConfig::LogLevel::Info);
    }

    void rootOverrideWinsAndLocatesConfig()
    {
        QTemporaryDir tmp;
        const QString root = tmp.filePath("sim");
        writeFile(root + "/config/phone.conf", "[system]\nroot=/somewhere/else\n[lifecycle]\nbackgroundLimit=2\n");
        const PhoneConfig cfg = PhoneConfig::load(QString(), root);
        QCOMPARE(cfg.configPath(), root + "/config/phone.conf");
        QCOMPARE(cfg.root(), root);
        QCOMPARE(cfg.backgroundLimit(), 2);
    }

    void derivedPathsAndEnsureDirectories()
    {
        QTemporaryDir tmp;
        const PhoneConfig cfg = PhoneConfig::load(QString(), tmp.path());
        QCOMPARE(cfg.appsDir(), tmp.filePath("apps"));
        QCOMPARE(cfg.stagingDir(), tmp.filePath("apps/.staging"));
        QCOMPARE(cfg.dataDir(), tmp.filePath("data"));
        QCOMPARE(cfg.logsDir(), tmp.filePath("logs"));
        QCOMPARE(cfg.cacheDir(), tmp.filePath("cache"));
        QString err;
        QVERIFY2(cfg.ensureDirectories(&err), qPrintable(err));
        for (const QString &d : { cfg.appsDir(), cfg.stagingDir(), cfg.dataDir(), cfg.logsDir(), cfg.cacheDir() })
            QVERIFY(QFileInfo(d).isDir());
    }
};

QTEST_GUILESS_MAIN(TestPhoneConfig)
#include "tst_phoneconfig.moc"
