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

    void normalizeServerUrl_data()
    {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("expected");  // 空表示非法
        QTest::newRow("full") << "http://192.168.31.10:8000" << "http://192.168.31.10:8000";
        QTest::newRow("no scheme") << "192.168.31.10:8000" << "http://192.168.31.10:8000";
        QTest::newRow("host only") << "store.lan" << "http://store.lan";
        QTest::newRow("https trailing slash") << " https://store.lan/ " << "https://store.lan";
        QTest::newRow("path kept") << "http://h:8000/phone//" << "http://h:8000/phone";
        QTest::newRow("empty") << "" << "";
        QTest::newRow("ftp") << "ftp://h" << "";
        QTest::newRow("no host") << "http://" << "";
        QTest::newRow("bad port") << "http://h:99999" << "";
        QTest::newRow("query") << "http://h/?a=1" << "";
        QTest::newRow("fragment") << "http://h/#x" << "";
        QTest::newRow("userinfo") << "http://u:p@h" << "";
        QTest::newRow("space in host") << "http://a b" << "";
        QTest::newRow("encoded space") << "http://h/my%20store" << "http://h/my%20store";
        QTest::newRow("comma") << "http://h/a,b" << "";  // INI 里会被 QSettings 读成列表
        QTest::newRow("semicolon") << "http://h/a;b" << "";  // INI 里是注释
    }

    void normalizeServerUrl()
    {
        QFETCH(QString, input);
        QFETCH(QString, expected);
        QString error;
        const QUrl url = PhoneConfig::normalizeServerUrl(input, &error);
        QCOMPARE(url.toString(QUrl::FullyEncoded), expected);
        QCOMPARE(error.isEmpty(), !expected.isEmpty());
    }

    static QByteArray readFile(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

    void saveServerUrlRoundTripsAndKeepsEverythingElse()
    {
        QTemporaryDir tmp;
        const QString conf = tmp.filePath("phone.conf");
        const QByteArray before =
            "; 注释\n[system]\nlogLevel=debug\n\n[store]\n; 商店服务器\nserverUrl = http://old:8000\n"
            "[other]\nserverUrl=http://untouched\n";
        writeFile(conf, before);
        PhoneConfig cfg = PhoneConfig::load(conf);

        QString err;
        QVERIFY2(cfg.saveServerUrl(QUrl("http://192.168.31.10:8000"), &err), qPrintable(err));
        QCOMPARE(cfg.serverUrl(), QUrl("http://192.168.31.10:8000"));
        QCOMPARE(PhoneConfig::load(conf).serverUrl(), QUrl("http://192.168.31.10:8000"));
        QCOMPARE(PhoneConfig::load(conf).logLevel(), PhoneConfig::LogLevel::Debug);
        QByteArray expected = before;
        expected.replace("serverUrl = http://old:8000", "serverUrl=http://192.168.31.10:8000");
        QCOMPARE(readFile(conf), expected);
    }

    void saveServerUrlRoundTripsEncodedCharacters()
    {
        QTemporaryDir tmp;
        const QString conf = tmp.filePath("phone.conf");
        PhoneConfig cfg = PhoneConfig::load(conf);
        for (const QString &text : { QStringLiteral("http://h:8000/my%20store"), QStringLiteral("http://h/商店") }) {
            const QUrl url = PhoneConfig::normalizeServerUrl(text);
            QVERIFY(!url.isEmpty());
            QString err;
            QVERIFY2(cfg.saveServerUrl(url, &err), qPrintable(err));
            QCOMPARE(PhoneConfig::load(conf).serverUrl(), url);
        }
    }

    void saveServerUrlAddsMissingKeySectionOrFile()
    {
        QTemporaryDir tmp;
        const QString conf = tmp.filePath("phone.conf");
        writeFile(conf, "[store]\n; 没有键\n[desktop]\ndock=com.a\n");
        PhoneConfig cfg = PhoneConfig::load(conf);
        QVERIFY(cfg.saveServerUrl(QUrl("http://a")));
        QCOMPARE(readFile(conf), QByteArray("[store]\n; 没有键\nserverUrl=http://a\n[desktop]\ndock=com.a\n"));

        writeFile(conf, "[desktop]\ndock=com.a");  // 没有 [store]，末尾也没有换行
        cfg = PhoneConfig::load(conf);
        QVERIFY(cfg.saveServerUrl(QUrl("http://b")));
        QCOMPARE(readFile(conf), QByteArray("[desktop]\ndock=com.a\n\n[store]\nserverUrl=http://b\n"));
        QCOMPARE(PhoneConfig::load(conf).dockApps(), QStringList({ "com.a" }));

        const QString fresh = tmp.filePath("sim/config/phone.conf");  // 文件和目录都不存在
        cfg = PhoneConfig::load(fresh);
        QVERIFY(cfg.saveServerUrl(QUrl("https://c")));
        QCOMPARE(PhoneConfig::load(fresh).serverUrl(), QUrl("https://c"));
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
