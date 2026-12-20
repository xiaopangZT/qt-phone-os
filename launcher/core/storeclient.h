#pragma once

#include "packagemanager.h"

#include <QAbstractListModel>
#include <QNetworkReply>
#include <QPointer>
#include <QUrl>
#include <QVector>

class AppRegistry;
class QNetworkAccessManager;

// 商店客户端：从服务器拉取本机架构的应用列表（GET /api/v1/apps?arch=），作为商店页面的模型；
// 安装、更新交给 PackageManager，并把进度、结果、状态反映到模型里。是否有更新只比较 versionCode。
class StoreClient : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(QString serverUrl READ serverUrlText CONSTANT)

public:
    enum State { NotInstalled, Installed, UpdateAvailable, Busy };  // Busy：安装、更新或卸载进行中
    Q_ENUM(State)

    enum Role {
        AppIdRole = Qt::UserRole + 1, NameRole, VersionRole, VersionCodeRole, DescriptionRole,
        IconUrlRole, SizeRole, StateRole, ProgressRole, InstallErrorRole,
    };

    StoreClient(const QUrl &serverUrl, const QString &arch, AppRegistry *registry,
                PackageManager *packages, QNetworkAccessManager *nam, QObject *parent = nullptr);

    bool loading() const { return m_reply != nullptr; }
    QString error() const { return m_error; }
    QString serverUrlText() const { return m_serverUrl.toString(); }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool install(const QString &appId);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void loadingChanged();
    void errorChanged();
    void countChanged();
    void installFinished(const QString &appId, const QString &name, bool ok, const QString &error);

private:
    struct Item
    {
        PackageRef ref;
        QString name;
        QString version;
        QString description;
        QUrl iconUrl;
        double progress = 0;
        QString installError;
    };

    void onListReply();
    void setError(const QString &error);
    int indexOf(const QString &appId) const;
    void itemChanged(int row);
    State stateOf(const Item &item) const;

    QUrl m_serverUrl;
    QString m_arch;
    AppRegistry *m_registry;
    PackageManager *m_packages;
    QNetworkAccessManager *m_nam;
    QPointer<QNetworkReply> m_reply;
    QVector<Item> m_items;
    QString m_error;
};
