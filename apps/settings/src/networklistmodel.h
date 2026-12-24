#pragma once

#include "wifiparser.h"

#include <QAbstractListModel>

struct NetworkItem
{
    QByteArray ssid;
    int netId = -1;   // wpa_supplicant 的网络 id；没保存过为 -1
    int bars = 0;
    bool inRange = true;
    WifiParser::Security security = WifiParser::Security::Open;
    bool secured = false;

    bool operator==(const NetworkItem &o) const
    {
        return ssid == o.ssid && netId == o.netId && bars == o.bars && inRange == o.inRange
            && security == o.security && secured == o.secured;
    }
};

// 网络列表，以 SSID 为键增量更新：整表重置会让正在滚动的列表跳回顶部。
class NetworkListModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role { SsidRole = Qt::UserRole + 1, KeyRole, NetIdRole, BarsRole, InRangeRole, SecuredRole, SupportedRole };

    using QAbstractListModel::QAbstractListModel;

    int count() const { return m_items.size(); }
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    const QList<NetworkItem> &items() const { return m_items; }
    void setItems(const QList<NetworkItem> &items);

signals:
    void countChanged();

private:
    QList<NetworkItem> m_items;
};
