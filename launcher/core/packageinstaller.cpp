#include "packageinstaller.h"

#include "appmanifest.h"
#include "appregistry.h"
#include "tarindex.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QThread>
#include <QTimer>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <functional>
#include <unistd.h>

Q_LOGGING_CATEGORY(lcInstaller, "phone.installer")

namespace {

constexpr int TransferTimeoutMs = 30000;  // 连续这么久没有数据就放弃
constexpr int TarTimeoutMs = 120000;

// 包里每个条目都必须落在包内：路径是安全的相对路径；链接（符号链接、硬链接）的目标也是。
// 符号链接目标按其所在目录解析，硬链接目标按包根目录解析，两者都不允许出现 ".."。
QString checkEntries(const QVector<TarEntry> &entries)
{
    auto stripDot = [](QString p) {
        while (p.startsWith(QLatin1String("./")))
            p.remove(0, 2);
        while (p.size() > 1 && p.endsWith(QLatin1Char('/')))
            p.chop(1);
        return p;
    };
    for (const TarEntry &e : entries) {
        const QString name = stripDot(e.name);
        if (name == QLatin1String("."))
            continue;
        if (!AppManifest::isSafeRelativePath(name))
            return QStringLiteral("包内含非法路径：%1").arg(e.name);
        switch (e.type) {
        case TarEntry::File:
        case TarEntry::Directory:
            break;
        case TarEntry::Symlink:
        case TarEntry::Hardlink:
            if (!AppManifest::isSafeRelativePath(stripDot(e.linkTarget)))
                return QStringLiteral("包内含指向包外的链接：%1 -> %2").arg(e.name, e.linkTarget);
            break;
        case TarEntry::Other:
            return QStringLiteral("包内含不支持的条目：%1").arg(e.name);
        }
    }
    return QString();
}

// 把一个文件或目录写进存储。成功返回空字符串。
QString syncPath(const QString &path)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    const bool ok = fd >= 0 && ::fsync(fd) == 0;
    const int error = errno;
    if (fd >= 0)
        ::close(fd);
    return ok ? QString() : QStringLiteral("写入存储失败：%1").arg(QString::fromLocal8Bit(strerror(error)));
}

// 同步整个目录树。符号链接本身没有内容，随所在目录一起落盘。
QString syncTree(const QString &root)
{
    QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (it.fileInfo().isSymLink())
            continue;
        if (const QString e = syncPath(path); !e.isEmpty())
            return e;
    }
    return syncPath(root);
}

} // namespace

// 一次安装。各步骤异步串联，任何一步失败都走 fail()。
class InstallJob : public QObject
{
public:
    InstallJob(PackageInstaller *owner, const PackageRef &ref)
        : QObject(owner)
        , m_owner(owner)
        , m_ref(ref)
        , m_hash(QCryptographicHash::Sha256)
    {
        const PhoneConfig &cfg = owner->m_config;
        m_downloadPath = QDir(PackageInstaller::downloadDir(cfg))
                             .filePath(QStringLiteral("%1-%2.tpk").arg(ref.appId).arg(ref.versionCode));
        m_stagingDir = QDir(cfg.stagingDir()).filePath(ref.appId);
        m_targetDir = QDir(cfg.appsDir()).filePath(ref.appId);
    }

    ~InstallJob() override
    {
        if (m_syncThread)
            m_syncThread->wait();
    }

    QString appId() const { return m_ref.appId; }

    void start()
    {
        if (!QDir().mkpath(QFileInfo(m_downloadPath).absolutePath()) || !QDir().mkpath(m_owner->m_config.stagingDir()))
            return fail(QStringLiteral("无法创建缓存目录"));
        m_file.setFileName(m_downloadPath);
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return fail(QStringLiteral("无法写入下载文件：%1").arg(m_file.errorString()));

        QNetworkRequest req(m_ref.downloadUrl);
        req.setTransferTimeout(TransferTimeoutMs);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        m_reply = m_owner->m_nam->get(req);
        m_reply->setParent(this);
        connect(m_reply, &QNetworkReply::readyRead, this, &InstallJob::onReadyRead);
        connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
            emit m_owner->progress(m_ref.appId, received, total > 0 ? total : m_ref.size);
        });
        connect(m_reply, &QNetworkReply::finished, this, &InstallJob::onDownloaded);
        qCInfo(lcInstaller) << "installing" << m_ref.appId << m_ref.versionCode << "from" << m_ref.downloadUrl.toString();
    }

private:
    void onReadyRead()
    {
        const QByteArray chunk = m_reply->readAll();
        m_hash.addData(chunk);
        if (m_file.write(chunk) != chunk.size()) {
            m_writeError = m_file.errorString();
            m_reply->abort();
        }
    }

    void onDownloaded()
    {
        onReadyRead();
        m_file.close();
        const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!m_writeError.isEmpty())
            return fail(QStringLiteral("写入下载文件失败：%1").arg(m_writeError));
        if (status != 0 && status != 200)
            return fail(QStringLiteral("下载失败：HTTP %1").arg(status));
        if (m_reply->error() != QNetworkReply::NoError)
            return fail(QStringLiteral("下载失败：%1").arg(m_reply->errorString()));
        if (m_ref.size >= 0 && m_file.size() != m_ref.size)
            return fail(QStringLiteral("下载不完整：%1/%2 字节").arg(m_file.size()).arg(m_ref.size));
        const QByteArray actual = m_hash.result().toHex();
        if (actual != m_ref.sha256.toLower())
            return fail(QStringLiteral("SHA256 不匹配，包可能已损坏"));

        QString err;
        const auto entries = readTarGzIndex(m_downloadPath, &err);
        if (!entries)
            return fail(QStringLiteral("包已损坏：%1").arg(err));
        if (const QString bad = checkEntries(*entries); !bad.isEmpty())
            return fail(bad);
        extract();
    }

    void extract()
    {
        QDir(m_stagingDir).removeRecursively();
        if (!QDir().mkpath(m_stagingDir))
            return fail(QStringLiteral("无法创建 staging 目录"));
        runTar({ QStringLiteral("-xzf"), m_downloadPath, QStringLiteral("-C"), m_stagingDir },
               [this](const QByteArray &) { verify(); });
    }

    void verify()
    {
        QFile mf(QDir(m_stagingDir).filePath(QStringLiteral("manifest.json")));
        if (!mf.open(QIODevice::ReadOnly))
            return fail(QStringLiteral("包内缺少 manifest.json"));
        QString err;
        const auto m = AppManifest::fromJson(mf.readAll(), &err);
        if (!m)
            return fail(QStringLiteral("manifest 不合法：%1").arg(err));
        if (m->id != m_ref.appId)
            return fail(QStringLiteral("包的 id 是 %1，应为 %2").arg(m->id, m_ref.appId));
        if (m->arch != m_owner->m_arch)
            return fail(QStringLiteral("架构不符：包是 %1，本机是 %2").arg(m->arch, m_owner->m_arch));
        if (m->minSystemVersion > m_owner->m_systemVersion)
            return fail(QStringLiteral("需要系统版本 %1，当前是 %2").arg(m->minSystemVersion).arg(m_owner->m_systemVersion));
        if (m_ref.versionCode > 0 && m->versionCode != m_ref.versionCode)
            return fail(QStringLiteral("包的 versionCode 是 %1，应为 %2").arg(m->versionCode).arg(m_ref.versionCode));
        const QFileInfo exec(QDir(m_stagingDir).filePath(m->exec));
        if (!exec.isFile() || !exec.isExecutable())
            return fail(QStringLiteral("可执行文件 %1 缺失或不可执行").arg(m->exec));
        if (!exec.canonicalFilePath().startsWith(QFileInfo(m_stagingDir).canonicalFilePath() + QLatin1Char('/')))
            return fail(QStringLiteral("可执行文件 %1 指向包外").arg(m->exec));
        syncAndCommit(*m);
    }

    // 必须先让文件内容落盘，再改名。ext4 几秒内就会提交改名，内容却可能晚几十秒才写，
    // 这期间断电，重启后应用目录还在，里面的文件却是空的。
    // fsync 可能很慢，放到工作线程里，不卡住合成器。
    void syncAndCommit(const AppManifest &manifest)
    {
        m_syncThread = QThread::create([this, dir = m_stagingDir] { m_syncError = syncTree(dir); });
        m_syncThread->setParent(this);
        connect(m_syncThread, &QThread::finished, this, [this, manifest] {
            if (!m_syncError.isEmpty())
                return fail(m_syncError);
            if (const QString e = commit(); !e.isEmpty())
                return fail(e);
            QFile::remove(m_downloadPath);
            qCInfo(lcInstaller) << "installed" << m_ref.appId << manifest.version << "(" << manifest.versionCode << ")";
            m_owner->jobDone(this, true, QString());
        });
        m_syncThread->start();
    }

    // 改名也要落盘，否则刚报告成功就断电，应用会消失。内容已经完整，所以这里失败只记日志。
    void syncAppsDir()
    {
        if (const QString e = syncPath(m_owner->m_config.appsDir()); !e.isEmpty())
            qCWarning(lcInstaller).noquote() << "syncing apps directory:" << e;
    }

    // staging 与 apps 在同一文件系统，rename 是原子的。已有旧版本时先挪开，失败则挪回。
    QString commit()
    {
        QDir dir;
        if (!QFileInfo::exists(m_targetDir)) {
            if (!dir.rename(m_stagingDir, m_targetDir))
                return QStringLiteral("无法移动到安装目录");
            syncAppsDir();
            return QString();
        }
        const QString old = m_stagingDir + QStringLiteral(".old");
        QDir(old).removeRecursively();
        if (!dir.rename(m_targetDir, old))
            return QStringLiteral("无法移走旧版本");
        if (!dir.rename(m_stagingDir, m_targetDir)) {
            dir.rename(old, m_targetDir);
            return QStringLiteral("无法移动到安装目录");
        }
        syncAppsDir();
        QDir(old).removeRecursively();
        return QString();
    }

    void runTar(const QStringList &args, std::function<void(const QByteArray &)> onSuccess)
    {
        auto *p = new QProcess(this);
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
        p->setProcessEnvironment(env);
        p->setProcessChannelMode(QProcess::SeparateChannels);
        auto *timer = new QTimer(p);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, p, &QProcess::kill);
        connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                p->deleteLater();
                fail(QStringLiteral("无法运行 tar：%1").arg(p->errorString()));
            }
        });
        connect(p, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this, p, args, onSuccess](int code, QProcess::ExitStatus status) {
                    p->deleteLater();
                    if (status != QProcess::NormalExit || code != 0) {
                        const QString err = QString::fromLocal8Bit(p->readAllStandardError()).trimmed();
                        qCWarning(lcInstaller) << "tar" << args << "failed:" << code << err;
                        return fail(QStringLiteral("解包失败：%1").arg(err.isEmpty() ? QStringLiteral("tar 退出码 %1").arg(code) : err));
                    }
                    onSuccess(p->readAllStandardOutput());
                });
        timer->start(TarTimeoutMs);
        p->start(QStringLiteral("tar"), args);
    }

    void fail(const QString &error)
    {
        if (m_reply)
            m_reply->disconnect(this);
        m_file.close();
        QFile::remove(m_downloadPath);
        QDir(m_stagingDir).removeRecursively();
        qCWarning(lcInstaller).noquote() << "install of" << m_ref.appId << "failed:" << error;
        m_owner->jobDone(this, false, error);
    }

    PackageInstaller *m_owner;
    PackageRef m_ref;
    QCryptographicHash m_hash;
    QString m_downloadPath;
    QString m_stagingDir;
    QString m_targetDir;
    QFile m_file;
    QNetworkReply *m_reply = nullptr;
    QString m_writeError;
    QThread *m_syncThread = nullptr;
    QString m_syncError;  // 工作线程写，线程结束后主线程才读
};

PackageInstaller::PackageInstaller(const PhoneConfig &config, AppRegistry *registry, QNetworkAccessManager *nam,
                                   const QString &arch, int systemVersion, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_registry(registry)
    , m_nam(nam)
    , m_arch(arch)
    , m_systemVersion(systemVersion)
{
}

PackageInstaller::~PackageInstaller() = default;

QString PackageInstaller::downloadDir(const PhoneConfig &config)
{
    return QDir(config.cacheDir()).filePath(QStringLiteral("downloads"));
}

bool PackageInstaller::isValidRef(const PackageRef &ref)
{
    return AppManifest::isValidId(ref.appId) && ref.appId != QLatin1String(AppRegistry::StoreAppId)
        && ref.downloadUrl.isValid() && ref.sha256.size() == 64;
}

bool PackageInstaller::install(const PackageRef &ref)
{
    if (!isValidRef(ref) || m_jobs.contains(ref.appId))
        return false;
    auto *job = new InstallJob(this, ref);
    m_jobs.insert(ref.appId, job);
    // 推迟到事件循环再开始，保证 finished 一定在 install() 返回之后发出
    QTimer::singleShot(0, job, &InstallJob::start);
    return true;
}

void PackageInstaller::jobDone(InstallJob *job, bool ok, const QString &error)
{
    const QString appId = job->appId();
    m_jobs.remove(appId);
    job->deleteLater();
    if (ok && m_registry)
        m_registry->rescan();
    emit finished(appId, ok, error);
}
