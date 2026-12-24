#include "chatmodel.h"

QVariant ChatModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size())
        return {};
    const Item &item = m_items.at(index.row());
    return role == KindRole ? item.kind : role == TextRole ? item.text : QVariant();
}

void ChatModel::append(const QString &kind, const QString &text)
{
    if (text.trimmed().isEmpty())
        return;
    if (m_items.size() >= MaxItems) {
        beginRemoveRows({}, 0, 0);
        m_items.removeFirst();
        endRemoveRows();
    }
    beginInsertRows({}, m_items.size(), m_items.size());
    m_items.append({ kind, text });
    endInsertRows();
    m_replyOpen = kind == QLatin1String("assistant");
    emit countChanged();
}

void ChatModel::appendSentence(const QString &text)
{
    if (text.isEmpty())
        return;
    if (!m_replyOpen) {
        append(QStringLiteral("assistant"), text);
        return;
    }
    m_items.last().text += text;
    const QModelIndex row = index(m_items.size() - 1);
    emit dataChanged(row, row, { TextRole });
}

void ChatModel::clear()
{
    beginResetModel();
    m_items.clear();
    endResetModel();
    m_replyOpen = false;
    emit countChanged();
}
