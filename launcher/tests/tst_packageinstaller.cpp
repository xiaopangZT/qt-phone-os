#include "appregistry.h"
#include "packageinstaller.h"
#include "phoneconfig.h"
#include "packagetestutil.h"
#include "tarbuilder.h"
#include "testhttpserver.h"
#include "testutil.h"

#include <QCryptographicHash>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <sys/syscall.h>
#include <unistd.h>

using namespace TestUtil;

// 替换 libc 的 fsync：记下同步的路径，再执行真正的 fsync（安装器在工作线程里调用，所以要加锁）
static QMutex syncedMutex;
static QStringList syncedPaths;

extern "C" int fsync(int fd)
{
    {
        QMutexLocker lock(&syncedMutex);
        syncedPaths << QFile::symLinkTarget(QStringLiteral("/proc/self/fd/%1").arg(fd));
    }
    return int(syscall(SYS_fsync, fd));
}

class TestPackageInstaller : public QObject
{
    Q_OBJECT

    QTemporaryDir m_tmp;
    PhoneConfig m_config;
    QNetworkAccessManager m_nam;
    TestHttpServer *m_http = nullptr;
    AppRegistry *m_registry = nullptr;
    PackageInstaller *m_installer = nullptr;

    // 上传一个包到测试服务器，返回对应的 PackageRef
    PackageRef serve(const QByteArray &data, int versionCode = 1, int cutAfter = -1)
    {
        const QString path = QStringLiteral("/pkg/%1.tpk").arg(versionCode);
        m_http->setRoute(path, { 200, data, cutAfter });
        return PackageRef { AppId, versionCode, m_http->url(path), sha256Hex(data), data.size() };
    }

    // 安装并等待结束，返回 finished 信号的参数 (ok, error)
    QPair<bool, QString> installAndWait(const PackageRef &ref)
    {
        QSignalSpy finished(m_installer, &PackageInstaller::finished);
        if (!m_installer->install(ref))
            return { false, QStringLiteral("install() refused") };
        if (!finished.wait(15000))
            return { false, QStringLiteral("timeout") };
        const QList<QVariant> args = finished.takeFirst();
        if (args.at(0).toString() != ref.appId)
            return { false, QStringLiteral("wrong appId in signal") };
        return { args.at(1).toBool(), args.at(2).toString() };
    }

    void verifyNoLeftovers()
    {
        QVERIFY2(entriesIn(m_config.stagingDir()).isEmpty(), qPrintable(entriesIn(m_config.stagingDir()).join(',')));
        QVERIFY2(entriesIn(PackageInstaller::downloadDir(m_config)).isEmpty(),
                 qPrintable(entriesIn(PackageInstaller::downloadDir(m_config)).join(',')));
    }

    void verifyFailedWithoutInstalling(const QPair<bool, QString> &result)
    {
        QVERIFY2(!result.first, "install unexpectedly succeeded");
        QVERIFY(!result.second.isEmpty());
        QVERIFY(!QFileInfo::exists(QDir(m_config.appsDir()).filePath(AppId)));
        QVERIFY(!m_registry->find(AppId));
        verifyNoLeftovers();
    }

private slots:
    void init()
    {
        QVERIFY(m_tmp.isValid());
        const QString root = m_tmp.filePath(QString::number(QDateTime::currentMSecsSinceEpoch()));
        m_config = PhoneConfig::load(QString(), root);
        QVERIFY(m_config.ensureDirectories());
        m_http = new TestHttpServer;
        m_registry = new AppRegistry(m_config.appsDir(), phoneCurrentArch(), 1);
        m_registry->rescan();
        m_installer = new PackageInstaller(m_config, m_registry, &m_nam, phoneCurrentArch(), 1);
    }

    void cleanup()
    {
        delete m_installer;
        delete m_registry;
        delete m_http;
    }

    void installsPackageAndRefreshesRegistry()
    {
        const auto result = installAndWait(serve(validPackage().gzipped()));
        QVERIFY2(result.first, qPrintable(result.second));

        const QString dir = QDir(m_config.appsDir()).filePath(AppId);
        QVERIFY(QFileInfo(dir + "/manifest.json").isFile());
        QVERIFY(QFileInfo(dir + "/bin/app").isExecutable());
        QVERIFY(m_registry->find(AppId));
        verifyNoLeftovers();
    }

    // 断电后不能留下空文件：内容必须在改名之前落盘，改名本身在报告成功之前落盘
    void syncsPackageToStorageBeforeReportingSuccess()
    {
        const PackageRef ref = serve(validPackage().dir("lib/").file("lib/libx.so.1", "so").symlink("lib/libx.so", "libx.so.1").gzipped());
        for (int round = 0; round < 2; ++round) {  // 第一轮是新安装，第二轮替换已有版本
            {
                QMutexLocker lock(&syncedMutex);
                syncedPaths.clear();
            }
            const auto result = installAndWait(ref);
            QVERIFY2(result.first, qPrintable(result.second));

            QMutexLocker lock(&syncedMutex);
            const QString staged = QDir(m_config.stagingDir()).filePath(AppId);
            for (const char *entry : { "/manifest.json", "/bin/app", "/bin", "/lib/libx.so.1", "/lib", "" })
                QVERIFY2(syncedPaths.contains(staged + entry), qPrintable(staged + entry + " not synced"));
            QCOMPARE(syncedPaths.last(), QDir(m_config.appsDir()).absolutePath());
        }
    }

    void installsPackageBuiltBySystemTar()
    {
        QTemporaryDir src;
        writeFile(src.filePath("manifest.json"), manifestBytes(manifestJson(AppId)));
        writeFile(src.filePath("icon.png"), "png");
        writeFile(src.filePath("bin/app"), "#!/bin/sh\n", true);
        writeFile(src.filePath("res/" + QString(120, 'r') + "/deep.txt"), "long name");
        const QString out = m_tmp.filePath("system.tpk");
        QProcess tar;
        tar.start("tar", { "-czf", out, "-C", src.path(), "manifest.json", "icon.png", "bin", "res" });
        QVERIFY(tar.waitForFinished() && tar.exitCode() == 0);
        QFile f(out);
        QVERIFY(f.open(QIODevice::ReadOnly));

        const auto result = installAndWait(serve(f.readAll()));
        QVERIFY2(result.first, qPrintable(result.second));
        QVERIFY(QFileInfo::exists(QDir(m_config.appsDir()).filePath(AppId + "/res/" + QString(120, 'r') + "/deep.txt")));
    }

    void rejectsSha256Mismatch()
    {
        PackageRef ref = serve(validPackage().gzipped());
        ref.sha256 = sha256Hex("something else");
        verifyFailedWithoutInstalling(installAndWait(ref));
    }

    void rejectsWrongArch()
    {
        const QString other = phoneCurrentArch() == "x86_64" ? "aarch64" : "x86_64";
        verifyFailedWithoutInstalling(installAndWait(serve(validPackage(manifestJson(AppId, other)).gzipped())));
    }

    void rejectsTooNewMinSystemVersion()
    {
        QJsonObject m = manifestJson(AppId);
        m["minSystemVersion"] = 2;
        verifyFailedWithoutInstalling(installAndWait(serve(validPackage(m).gzipped())));
    }

    void rejectsManifestForAnotherApp()
    {
        verifyFailedWithoutInstalling(installAndWait(serve(validPackage(manifestJson("com.example.other")).gzipped())));
    }

    void rejectsDotDotPath()
    {
        TarBuilder t = validPackage();
        t.file("../escaped", "evil");
        verifyFailedWithoutInstalling(installAndWait(serve(t.gzipped())));
        QVERIFY(!QFileInfo::exists(QDir(m_config.appsDir()).filePath("escaped")));
        QVERIFY(!QFileInfo::exists(QDir(m_config.stagingDir()).filePath("escaped")));
    }

    void rejectsAbsolutePath()
    {
        TarBuilder t = validPackage();
        t.file(m_tmp.filePath("absolute-escape"), "evil");
        verifyFailedWithoutInstalling(installAndWait(serve(t.gzipped())));
        QVERIFY(!QFileInfo::exists(m_tmp.filePath("absolute-escape")));
    }

    void rejectsDotDotInGnuLongName()
    {
        TarBuilder t = validPackage();
        t.gnuLongFile("bin/" + QString(120, 'x') + "/../../../escaped", "evil");
        verifyFailedWithoutInstalling(installAndWait(serve(t.gzipped())));
    }

    void rejectsAbsolutePathInPaxHeader()
    {
        TarBuilder t = validPackage();
        t.paxFile(m_tmp.filePath("pax-escape"), "evil");
        verifyFailedWithoutInstalling(installAndWait(serve(t.gzipped())));
        QVERIFY(!QFileInfo::exists(m_tmp.filePath("pax-escape")));
    }

    void rejectsCorruptPackageWithMatchingSha256()
    {
        QByteArray data = validPackage().gzipped();
        data.truncate(data.size() / 2);
        verifyFailedWithoutInstalling(installAndWait(serve(data)));
    }

    void rejectsSymlinkLeavingPackage()
    {
        TarBuilder t = validPackage();
        t.symlink("lib", m_tmp.path()).file("lib/planted", "evil");
        verifyFailedWithoutInstalling(installAndWait(serve(t.gzipped())));
        QVERIFY(!QFileInfo::exists(m_tmp.filePath("planted")));
    }

    void rejectsHardlinkLeavingPackage()
    {
        const QString victim = m_tmp.filePath("victim");
        writeFile(victim, "original");
        TarBuilder t = validPackage();
        t.hardlink("victim-link", victim).file("victim-link", "overwritten");
        verifyFailedWithoutInstalling(installAndWait(serve(t.gzipped())));
        QFile f(victim);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("original"));
    }

    void acceptsSymlinkInsidePackage()
    {
        TarBuilder t = validPackage();
        t.dir("lib/").file("lib/libx.so.1", "so").symlink("lib/libx.so", "libx.so.1");
        const auto result = installAndWait(serve(t.gzipped()));
        QVERIFY2(result.first, qPrintable(result.second));
        QCOMPARE(QFileInfo(QDir(m_config.appsDir()).filePath(AppId + "/lib/libx.so")).symLinkTarget(),
                 QFileInfo(QDir(m_config.appsDir()).filePath(AppId + "/lib/libx.so.1")).absoluteFilePath());
    }

    void failsWhenDownloadIsInterrupted()
    {
        const QByteArray data = validPackage().gzipped();
        verifyFailedWithoutInstalling(installAndWait(serve(data, 1, data.size() / 2)));
    }

    void failsWhenServerReturns404()
    {
        PackageRef ref = serve(validPackage().gzipped());
        ref.downloadUrl = m_http->url("/missing.tpk");
        verifyFailedWithoutInstalling(installAndWait(ref));
    }

    void replacesInstalledVersion()
    {
        QVERIFY(installAndWait(serve(validPackage().file("old-only.txt", "v1").gzipped())).first);

        QJsonObject m2 = manifestJson(AppId);
        m2["versionCode"] = 2;
        m2["version"] = "2.0.0";
        const auto result = installAndWait(serve(validPackage(m2).gzipped(), 2));
        QVERIFY2(result.first, qPrintable(result.second));

        const QString dir = QDir(m_config.appsDir()).filePath(AppId);
        QVERIFY(!QFileInfo::exists(dir + "/old-only.txt"));
        QCOMPARE(m_registry->find(AppId)->manifest.versionCode, 2);
        verifyNoLeftovers();
    }

    void failedUpdateKeepsInstalledVersion()
    {
        QVERIFY(installAndWait(serve(validPackage().gzipped())).first);

        QJsonObject m2 = manifestJson(AppId);
        m2["versionCode"] = 2;
        PackageRef ref = serve(validPackage(m2).gzipped(), 2);
        ref.sha256 = sha256Hex("tampered");
        QVERIFY(!installAndWait(ref).first);

        QCOMPARE(m_registry->find(AppId)->manifest.versionCode, 1);
        QVERIFY(QFileInfo(QDir(m_config.appsDir()).filePath(AppId + "/bin/app")).isExecutable());
        verifyNoLeftovers();
    }

    void refusesBuiltinAndConcurrentInstall()
    {
        PackageRef ref = serve(validPackage().gzipped());
        PackageRef store = ref;
        store.appId = AppRegistry::StoreAppId;
        QVERIFY(!m_installer->install(store));

        QSignalSpy finished(m_installer, &PackageInstaller::finished);
        QVERIFY(m_installer->install(ref));
        QVERIFY(!m_installer->install(ref));
        QVERIFY(finished.wait(15000));
        QVERIFY(!m_installer->isInstalling(AppId));
    }
};

QTEST_GUILESS_MAIN(TestPackageInstaller)
#include "tst_packageinstaller.moc"
