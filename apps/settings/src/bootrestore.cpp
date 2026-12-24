#include "bootrestore.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QSaveFile>

BootRestore::BootRestore(const QString &dataDir)
    : m_path(QDir(dataDir).filePath(QStringLiteral("boot-restore.conf")))
{
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly))
        return;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const int eq = line.indexOf('=');
        if (eq > 0)
            m_values.insert(QString::fromUtf8(line.left(eq)), QString::fromUtf8(line.mid(eq + 1)));
    }
}

void BootRestore::set(const QString &key, const QString &value)
{
    if (m_values.value(key) == value)
        return;
    m_values.insert(key, value);
    QByteArray text;
    for (auto it = m_values.cbegin(); it != m_values.cend(); ++it)
        text += it.key().toUtf8() + '=' + it.value().toUtf8() + '\n';
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size() || !f.commit())
        qWarning() << "cannot save" << m_path << f.errorString();
}
