#pragma once

#include "city.h"

#include <QAbstractListModel>

// 城市面板的列表：历史城市、热门城市、搜索结果。内容由 WeatherController 算好后整个换掉，
// 这里只找出差别，让界面保持滚动位置。
class CityListModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Section { History, Popular, SearchResult };  // 只有历史城市可以删除

    struct Row
    {
        City city;
        Section section = Popular;
        bool current = false;
        QString temperature;  // 没有数据时是“--”
        QString icon;         // 没有数据时为空

        bool operator==(const Row &o) const
        {
            return city.id == o.city.id && city.name == o.city.name && city.region() == o.city.region() && section == o.section
                && current == o.current && temperature == o.temperature && icon == o.icon;
        }
    };

    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    const QVector<Row> &rows() const { return m_rows; }
    void setRows(const QVector<Row> &rows);

private:
    int find(const QString &cityId, int from) const;

    QVector<Row> m_rows;
};
