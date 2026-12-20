#pragma once

#include "packagemanager.h"

#include <QAbstractListModel>
#include <QJsonArray>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QPointer>
#include <QUrl>
#include <QVector>

class AppRegistry;
class PhoneConfig;
class QNetworkAccessManager;

// 商店客户端：从服务器拉取本机架构的应用列表（GET /api/v1/apps?arch=），作为商店页面的模型；
// 安装、更新交给 PackageManager，并把进度、结果、状态反映到模型里。是否有更新只比较 versionCode。
// 服务器地址来自 PhoneConfig；设置页经 saveServerUrl 修改，写回 phone.conf 并立即生效。
class StoreClient : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(QString serverUrl READ serverUrlText NOTIFY serverUrlChanged)
    Q_PROPERTY(bool testing READ testing NOTIFY testingChanged)

public:
    enum State { NotInstalled, Installed, UpdateAvailable, Busy };  // Busy：安装、更新或卸载进行中
    Q_ENUM(State)

    enum Role {
        AppIdRole = Qt::UserRole + 1, NameRole, VersionRole, VersionCodeRole, DescriptionRole,
        IconUrlRole, SizeRole, StateRole, ProgressRole, InstallErrorRole,
    };

    StoreClient(PhoneConfig *config, const QString &arch, AppRegistry *registry,
                PackageManager *packages, QNetworkAccessManager *nam, QObject *parent = nullptr);

    bool loading() const { return m_reply != nullptr; }
    QString error() const { return m_error; }
    QString serverUrlText() const;
    bool testing() const { return m_testReply != nullptr; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool install(const QString &appId);
    // 校验并保存服务器地址（可省略 http://）：写回 phone.conf，清空列表，从新地址刷新。
    // 成功返回空字符串，否则返回原因，地址不变。列表里有应用正在安装、更新或卸载时拒绝。
    Q_INVOKABLE QString saveServerUrl(const QString &text);
    // 用给定地址（不保存、不切换）请求应用列表，结果经 connectionTested 报告。
    // 新的测试会取消还没结束的上一次。
    Q_INVOKABLE void testConnection(const QString &text);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void loadingChanged();
    void errorChanged();
    void countChanged();
    void serverUrlChanged();
    void testingChanged();
    void connectionTested(bool ok, const QString &message);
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
    void onTestReply();
    QNetworkRequest listRequest(const QUrl &server) const;
    // 解析列表响应；不合法时返回 false 并写入 error
    static bool parseList(QNetworkReply *reply, QJsonArray *list, QString *error);
    void setError(const QString &error);
    int indexOf(const QString &appId) const;
    void itemChanged(int row);
    State stateOf(const Item &item) const;

    PhoneConfig *m_config;
    QString m_arch;
    AppRegistry *m_registry;
    PackageManager *m_packages;
    QNetworkAccessManager *m_nam;
    QPointer<QNetworkReply> m_reply;
    QPointer<QNetworkReply> m_testReply;
    QVector<Item> m_items;
    QString m_error;
};
