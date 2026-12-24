#pragma once

#include <QAbstractListModel>
#include <QVector>

// 对话区的内容。只在内存里，最多保留 MaxItems 条。
class ChatModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    static constexpr int MaxItems = 100;
    // kind："user"、"assistant"、"tool"、"toolError"
    enum Role { KindRole = Qt::UserRole + 1, TextRole };

    using QAbstractListModel::QAbstractListModel;

    int count() const { return m_items.size(); }
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_items.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override { return { { KindRole, "kind" }, { TextRole, "text" } }; }

    void append(const QString &kind, const QString &text);
    // 助手的一句话：最后一条是同一轮的助手消息就接在后面，否则新起一条
    void appendSentence(const QString &text);
    void beginReply() { m_replyOpen = false; }  // 新一轮回复，下一句另起一条
    void clear();

signals:
    void countChanged();

private:
    struct Item { QString kind, text; };
    QVector<Item> m_items;
    bool m_replyOpen = false;
};
