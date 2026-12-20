#pragma once

#include <QObject>
#include <QString>

// C++ 后端示例：一段文字，持久化到 <dataDir>/note.txt，重启应用后还在。
// 写自己的应用时把它换成真正的业务类；保留“构造时传 dataDir、通过属性和信号给 QML 用”的模式。
class NoteStore : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit NoteStore(const QString &dataDir, QObject *parent = nullptr);

    QString text() const { return m_text; }
    void setText(const QString &text);  // 修改后立即保存
    QString error() const { return m_error; }

signals:
    void textChanged();
    void errorChanged();

private:
    void setError(const QString &error);

    QString m_path;
    QString m_text;
    QString m_error;
};
