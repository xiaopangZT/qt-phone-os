#include "citylistmodel.h"

#include <algorithm>

enum Role { IdRole = Qt::UserRole, NameRole, RegionRole, SectionRole, CurrentRole, RemovableRole, TemperatureRole, IconRole };

QHash<int, QByteArray> CityListModel::roleNames() const
{
    return {
        { IdRole, "cityId" }, { NameRole, "name" }, { RegionRole, "region" }, { SectionRole, "section" },
        { CurrentRole, "current" }, { RemovableRole, "removable" }, { TemperatureRole, "temperature" }, { IconRole, "icon" },
    };
}

QVariant CityListModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const Row &row = m_rows.at(index.row());
    switch (role) {
    case IdRole: return row.city.id;
    case NameRole: return row.city.name;
    case RegionRole: return row.city.region();
    case SectionRole:
        switch (row.section) {
        case History: return QStringLiteral("历史城市");
        case Popular: return QStringLiteral("热门城市");
        case SearchResult: return QStringLiteral("搜索结果");
        }
        return {};
    case CurrentRole: return row.current;
    case RemovableRole: return row.section == History;
    case TemperatureRole: return row.temperature;
    case IconRole: return row.icon;
    default: return {};
    }
}

int CityListModel::find(const QString &cityId, int from) const
{
    for (int i = from; i < m_rows.size(); ++i) {
        if (m_rows.at(i).city.id == cityId)
            return i;
    }
    return -1;
}

void CityListModel::setRows(const QVector<Row> &rows)
{
    // 先删掉没有了的，再从前往后逐行对齐：已有的移过来，新的插入
    for (int i = m_rows.size() - 1; i >= 0; --i) {
        const QString &id = m_rows.at(i).city.id;
        if (std::none_of(rows.begin(), rows.end(), [&](const Row &r) { return r.city.id == id; })) {
            beginRemoveRows({}, i, i);
            m_rows.remove(i);
            endRemoveRows();
        }
    }
    for (int i = 0; i < rows.size(); ++i) {
        const int at = find(rows.at(i).city.id, i);
        if (at < 0) {
            beginInsertRows({}, i, i);
            m_rows.insert(i, rows.at(i));
            endInsertRows();
            continue;
        }
        if (at > i) {
            beginMoveRows({}, at, at, {}, i);
            m_rows.move(at, i);
            endMoveRows();
        }
        if (!(m_rows.at(i) == rows.at(i))) {
            m_rows[i] = rows.at(i);
            emit dataChanged(index(i), index(i));
        }
    }
}
