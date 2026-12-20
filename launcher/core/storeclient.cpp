#include "storeclient.h"

#include "appmanifest.h"
#include "appregistry.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrlQuery>

Q_LOGGING_CATEGORY(lcStore, "phone.store")

namespace {
constexpr int ListTimeoutMs = 10000;
}

StoreClient::StoreClient(const QUrl &serverUrl, const QString &arch, AppRegistry *registry,
                         PackageManager *packages, QNetworkAccessManager *nam, QObject *parent)
    : QAbstractListModel(parent)
    , m_serverUrl(serverUrl)
    , m_arch(arch)
    , m_registry(registry)
    , m_packages(packages)
    , m_nam(nam)
{
    // 安装目录变化后“安装/打开/更新”状态随之变化
    connect(registry, &AppRegistry::scanned, this, [this] {
        if (!m_items.isEmpty())
            emit dataChanged(index(0), index(m_items.size() - 1), { StateRole });
    });
    connect(packages, &PackageManager::progress, this, [this](const QString &appId, qint64 received, qint64 total) {
        const int row = indexOf(appId);
        if (row < 0 || total <= 0)
            return;
        m_items[row].progress = qBound(0.0, double(received) / double(total), 1.0);
        emit dataChanged(index(row), index(row), { ProgressRole });
    });
    connect(packages, &PackageManager::busyChanged, this, [this](const QString &appId) {
        if (const int row = indexOf(appId); row >= 0)
            itemChanged(row);
    });
    connect(packages, &PackageManager::uninstallFinished, this, [this](const QString &appId, bool ok, const QString &error) {
        if (const int row = indexOf(appId); row >= 0) {
            m_items[row].installError = ok ? QString() : error;
            itemChanged(row);
        }
    });
    connect(packages, &PackageManager::installFinished, this, [this](const QString &appId, bool ok, const QString &error) {
        const int row = indexOf(appId);
        if (row < 0)
            return;
        Item &item = m_items[row];
        item.installError = ok ? QString() : error;
        item.progress = 0;
        itemChanged(row);
        emit installFinished(appId, item.name, ok, error);
    });
}

void StoreClient::refresh()
{
    if (m_reply)
        return;
    if (!m_serverUrl.isValid() || m_serverUrl.isEmpty()) {
        setError(QStringLiteral("未配置服务器地址（phone.conf 的 [store] serverUrl）"));
        return;
    }
    QString base = m_serverUrl.toString();
    while (base.endsWith(QLatin1Char('/')))
        base.chop(1);
    QUrl url(base + QStringLiteral("/api/v1/apps"));
    url.setQuery(QUrlQuery { { QStringLiteral("arch"), m_arch } });

    QNetworkRequest req(url);
    req.setTransferTimeout(ListTimeoutMs);
    m_reply = m_nam->get(req);
    connect(m_reply, &QNetworkReply::finished, this, &StoreClient::onListReply);
    emit loadingChanged();
}

void StoreClient::onListReply()
{
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    reply->deleteLater();
    emit loadingChanged();

    if (reply->error() != QNetworkReply::NoError) {
        qCWarning(lcStore) << "list failed:" << reply->errorString();
        setError(QStringLiteral("无法连接服务器：%1").arg(reply->errorString()));
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
    if (!doc.isArray()) {
        setError(QStringLiteral("服务器返回的数据格式不对"));
        return;
    }

    QVector<Item> items;
    const QUrl base = reply->url();
    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        Item item;
        item.ref.appId = o.value(QLatin1String("id")).toString();
        item.ref.versionCode = o.value(QLatin1String("versionCode")).toInt();
        item.ref.downloadUrl = base.resolved(QUrl(o.value(QLatin1String("downloadUrl")).toString()));
        item.ref.sha256 = o.value(QLatin1String("sha256")).toString().toLatin1();
        item.ref.size = static_cast<qint64>(o.value(QLatin1String("size")).toDouble(-1));
        item.name = o.value(QLatin1String("name")).toString();
        item.version = o.value(QLatin1String("version")).toString();
        item.description = o.value(QLatin1String("description")).toString();
        const QString icon = o.value(QLatin1String("iconUrl")).toString();
        if (!icon.isEmpty())
            item.iconUrl = base.resolved(QUrl(icon));
        if (!AppManifest::isValidId(item.ref.appId) || m_registry->isBuiltin(item.ref.appId)
            || o.value(QLatin1String("arch")).toString() != m_arch || item.ref.versionCode < 1) {
            qCWarning(lcStore) << "skipping bad store entry" << o;
            continue;
        }
        // 保留正在进行的安装的进度
        const int old = indexOf(item.ref.appId);
        if (old >= 0) {
            item.progress = m_items.at(old).progress;
            item.installError = m_items.at(old).installError;
        }
        items.push_back(item);
    }

    const int oldCount = m_items.size();
    beginResetModel();
    m_items = items;
    endResetModel();
    if (oldCount != m_items.size())
        emit countChanged();
    setError(QString());
    qCInfo(lcStore) << "store list:" << m_items.size() << "apps from" << base.toString();
}

bool StoreClient::install(const QString &appId)
{
    const int row = indexOf(appId);
    if (row < 0)
        return false;
    Item &item = m_items[row];
    if (!m_packages->install(item.ref))
        return false;
    item.installError.clear();
    item.progress = 0;
    itemChanged(row);
    return true;
}

void StoreClient::setError(const QString &error)
{
    if (error == m_error)
        return;
    m_error = error;
    emit errorChanged();
}

int StoreClient::indexOf(const QString &appId) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i).ref.appId == appId)
            return i;
    }
    return -1;
}

void StoreClient::itemChanged(int row)
{
    emit dataChanged(index(row), index(row));
}

StoreClient::State StoreClient::stateOf(const Item &item) const
{
    if (m_packages->isBusy(item.ref.appId))
        return Busy;
    const AppRegistry::Entry *e = m_registry->find(item.ref.appId);
    if (!e)
        return NotInstalled;
    return e->manifest.versionCode < item.ref.versionCode ? UpdateAvailable : Installed;
}

int StoreClient::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_items.size();
}

QVariant StoreClient::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size())
        return {};
    const Item &item = m_items.at(index.row());
    switch (role) {
    case AppIdRole:
        return item.ref.appId;
    case Qt::DisplayRole:
    case NameRole:
        return item.name;
    case VersionRole:
        return item.version;
    case VersionCodeRole:
        return item.ref.versionCode;
    case DescriptionRole:
        return item.description;
    case IconUrlRole:
        return item.iconUrl;
    case SizeRole:
        return item.ref.size;
    case StateRole:
        return stateOf(item);
    case ProgressRole:
        return item.progress;
    case InstallErrorRole:
        return item.installError;
    }
    return {};
}

QHash<int, QByteArray> StoreClient::roleNames() const
{
    return {
        { AppIdRole, "appId" },
        { NameRole, "name" },
        { VersionRole, "version" },
        { VersionCodeRole, "versionCode" },
        { DescriptionRole, "description" },
        { IconUrlRole, "iconUrl" },
        { SizeRole, "size" },
        { StateRole, "state" },
        { ProgressRole, "progress" },
        { InstallErrorRole, "installError" },
    };
}
