#include "networklistmodel.h"

#include <QSet>

int NetworkListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_items.size();
}

QVariant NetworkListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size())
        return QVariant();
    const NetworkItem &item = m_items.at(index.row());
    switch (role) {
    case SsidRole: return QString::fromUtf8(item.ssid);
    case KeyRole: return QString::fromLatin1(item.ssid.toHex());
    case NetIdRole: return item.netId;
    case BarsRole: return item.bars;
    case InRangeRole: return item.inRange;
    case SecuredRole: return item.secured;
    case SupportedRole: return item.security != WifiParser::Security::Unsupported;
    }
    return QVariant();
}

QHash<int, QByteArray> NetworkListModel::roleNames() const
{
    return { { SsidRole, "ssid" }, { KeyRole, "key" }, { NetIdRole, "netId" }, { BarsRole, "bars" },
             { InRangeRole, "inRange" }, { SecuredRole, "secured" }, { SupportedRole, "supported" } };
}

void NetworkListModel::setItems(const QList<NetworkItem> &items)
{
    const int oldCount = m_items.size();
    QSet<QByteArray> wanted;
    for (const NetworkItem &item : items)
        wanted.insert(item.ssid);
    for (int i = m_items.size() - 1; i >= 0; --i) {
        if (!wanted.contains(m_items.at(i).ssid)) {
            beginRemoveRows(QModelIndex(), i, i);
            m_items.removeAt(i);
            endRemoveRows();
        }
    }
    for (int i = 0; i < items.size(); ++i) {
        int from = i;
        while (from < m_items.size() && m_items.at(from).ssid != items.at(i).ssid)
            ++from;
        if (from == m_items.size()) {
            beginInsertRows(QModelIndex(), i, i);
            m_items.insert(i, items.at(i));
            endInsertRows();
            continue;
        }
        if (from != i) {
            beginMoveRows(QModelIndex(), from, from, QModelIndex(), i);
            m_items.move(from, i);
            endMoveRows();
        }
        if (!(m_items.at(i) == items.at(i))) {
            m_items[i] = items.at(i);
            emit dataChanged(index(i), index(i));
        }
    }
    if (m_items.size() != oldCount)
        emit countChanged();
}
