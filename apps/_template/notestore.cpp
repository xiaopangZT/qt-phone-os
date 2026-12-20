#include "notestore.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>

NoteStore::NoteStore(const QString &dataDir, QObject *parent)
    : QObject(parent)
    , m_path(QDir(dataDir).filePath(QStringLiteral("note.txt")))
{
    QFile f(m_path);
    if (f.open(QIODevice::ReadOnly))
        m_text = QString::fromUtf8(f.readAll());
}

void NoteStore::setText(const QString &text)
{
    if (text == m_text)
        return;
    m_text = text;
    emit textChanged();

    // QSaveFile：先写临时文件再原子替换，断电也不会留下写了一半的文件
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly) || f.write(m_text.toUtf8()) < 0 || !f.commit())
        setError(tr("保存失败：%1").arg(f.errorString()));
    else
        setError(QString());
}

void NoteStore::setError(const QString &error)
{
    if (error == m_error)
        return;
    m_error = error;
    emit errorChanged();
}
