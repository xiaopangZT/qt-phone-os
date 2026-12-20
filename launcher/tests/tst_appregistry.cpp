#include "appregistry.h"
#include "testutil.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

using namespace TestUtil;

class TestAppRegistry : public QObject
{
    Q_OBJECT

private slots:
    void manifestParsing_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::addColumn<bool>("valid");

        const QJsonObject good = manifestJson("com.example.ok");
        auto with = [&](const char *key, const QJsonValue &v) {
            QJsonObject o = good;
            if (v.isUndefined())
                o.remove(key);
            else
                o.insert(key, v);
            return QJsonDocument(o).toJson();
        };

        QTest::newRow("valid") << QJsonDocument(good).toJson() << true;
        QTest::newRow("no icon/desc/minSys ok") << [&] { QJsonObject o = good; o.remove("icon"); o.remove("description"); o.remove("minSystemVersion"); return QJsonDocument(o).toJson(); }() << true;
        QTest::newRow("not json") << QByteArray("{nope") << false;
        QTest::newRow("array") << QByteArray("[]") << false;
        QTest::newRow("missing id") << with("id", QJsonValue::Undefined) << false;
        QTest::newRow("missing exec") << with("exec", QJsonValue::Undefined) << false;
        QTest::newRow("empty name") << with("name", "  ") << false;
        QTest::newRow("id uppercase") << with("id", "com.Example.app") << false;
        QTest::newRow("id single segment") << with("id", "hello") << false;
        QTest::newRow("id traversal") << with("id", "com.x/../y") << false;
        QTest::newRow("versionCode zero") << with("versionCode", 0) << false;
        QTest::newRow("versionCode float") << with("versionCode", 1.5) << false;
        QTest::newRow("versionCode string") << with("versionCode", "3") << false;
        QTest::newRow("exec absolute") << with("exec", "/bin/sh") << false;
        QTest::newRow("exec dotdot") << with("exec", "bin/../../evil") << false;
        QTest::newRow("icon dotdot") << with("icon", "../x.png") << false;
        QTest::newRow("unknown arch") << with("arch", "riscv64") << false;
        QTest::newRow("negative minSys") << with("minSystemVersion", -1) << false;
    }

    void manifestParsing()
    {
        QFETCH(QByteArray, json);
        QFETCH(bool, valid);
        QString err;
        const auto m = AppManifest::fromJson(json, &err);
        QCOMPARE(m.has_value(), valid);
        if (!valid)
            QVERIFY(!err.isEmpty());
    }

    void scanAcceptsValidAndRejectsInvalid()
    {
        QTemporaryDir tmp;
        const QString apps = tmp.filePath("apps");
        const QString other = phoneCurrentArch() == "x86_64" ? "aarch64" : "x86_64";

        installApp(apps, "com.example.beta", manifestJson("com.example.beta"));
        installApp(apps, "com.example.alpha", manifestJson("com.example.alpha"));
        installApp(apps, "com.example.mismatch", manifestJson("com.example.other"));
        installApp(apps, "com.example.arch", manifestJson("com.example.arch", other));
        installApp(apps, "com.example.noexec", manifestJson("com.example.noexec"), false);
        QJsonObject future = manifestJson("com.example.future");
        future["minSystemVersion"] = 999;
        installApp(apps, "com.example.future", future);
        writeFile(apps + "/com.example.broken/manifest.json", "{ broken");
        QDir().mkpath(apps + "/com.example.empty");
        installApp(apps, ".staging", manifestJson("com.example.staged"));

        AppRegistry reg(apps, phoneCurrentArch(), 1);
        QSignalSpy countSpy(&reg, &AppRegistry::countChanged);
        reg.rescan();

        QCOMPARE(reg.rowCount(), 2);
        QCOMPARE(countSpy.count(), 1);
        // 按名称排序
        QCOMPARE(reg.data(reg.index(0), AppRegistry::AppIdRole).toString(), QString("com.example.alpha"));
        QCOMPARE(reg.data(reg.index(1), AppRegistry::AppIdRole).toString(), QString("com.example.beta"));
        QCOMPARE(reg.lastScanErrors().size(), 6);

        QVERIFY(reg.find("com.example.alpha"));
        QVERIFY(!reg.find("com.example.other"));
        QVERIFY(!reg.find("com.example.staged"));
        QCOMPARE(reg.find("com.example.alpha")->dir, QDir(apps).absoluteFilePath("com.example.alpha"));
    }

    void modelRolesAndIconUrl()
    {
        QTemporaryDir tmp;
        const QString apps = tmp.filePath("apps");
        installApp(apps, "com.example.alpha", manifestJson("com.example.alpha"));
        QJsonObject noIcon = manifestJson("com.example.bare");
        noIcon.remove("icon");
        installApp(apps, "com.example.bare", noIcon);

        AppRegistry reg(apps, phoneCurrentArch(), 1);
        reg.rescan();
        QCOMPARE(reg.rowCount(), 2);
        const QHash<int, QByteArray> roles = reg.roleNames();
        QCOMPARE(roles.value(AppRegistry::AppIdRole), QByteArray("appId"));
        QCOMPARE(roles.value(AppRegistry::IconUrlRole), QByteArray("iconUrl"));

        const QModelIndex alpha = reg.index(0);
        QCOMPARE(reg.data(alpha, AppRegistry::NameRole).toString(), QString("alpha"));
        QCOMPARE(reg.data(alpha, AppRegistry::IconUrlRole).toUrl(),
                 QUrl::fromLocalFile(QDir(apps).absoluteFilePath("com.example.alpha/icon.png")));
        QCOMPARE(reg.data(reg.index(1), AppRegistry::IconUrlRole).toUrl(), QUrl());
    }

    void missingAppsDirIsEmpty()
    {
        QTemporaryDir tmp;
        AppRegistry reg(tmp.filePath("does-not-exist"), phoneCurrentArch(), 1);
        reg.rescan();
        QCOMPARE(reg.rowCount(), 0);
    }

    void rescanPicksUpNewApp()
    {
        QTemporaryDir tmp;
        const QString apps = tmp.filePath("apps");
        QDir().mkpath(apps);
        AppRegistry reg(apps, phoneCurrentArch(), 1);
        reg.rescan();
        QCOMPARE(reg.rowCount(), 0);
        installApp(apps, "com.example.alpha", manifestJson("com.example.alpha"));
        reg.rescan();
        QCOMPARE(reg.rowCount(), 1);
    }

    void watcherRescansAutomatically()
    {
        QTemporaryDir tmp;
        const QString apps = tmp.filePath("apps");
        QDir().mkpath(apps);
        AppRegistry reg(apps, phoneCurrentArch(), 1);
        reg.rescan();
        reg.setWatchEnabled(true);
        installApp(apps, "com.example.alpha", manifestJson("com.example.alpha"));
        QTRY_COMPARE_WITH_TIMEOUT(reg.rowCount(), 1, 3000);
    }
};

QTEST_GUILESS_MAIN(TestAppRegistry)
#include "tst_appregistry.moc"
