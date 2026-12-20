#include "rotatinglog.h"

#include <QDir>
#include <QFileInfo>

RotatingLog::RotatingLog(const QString &path, qint64 maxBytes)
    : m_path(path)
    , m_maxBytes(maxBytes)
    , m_file(path)
{
}

bool RotatingLog::ensureOpen()
{
    if (m_file.isOpen())
        return true;
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    return m_file.open(QIODevice::WriteOnly | QIODevice::Append);
}

void RotatingLog::rotate()
{
    m_file.close();
    const QString old = m_path + QStringLiteral(".1");
    QFile::remove(old);
    if (!QFile::rename(m_path, old)) {
        // 挪不走就清空当前文件，否则 write() 会一直在满的文件上打转
        if (m_file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            m_file.close();
    }
}

void RotatingLog::write(const QByteArray &data)
{
    qint64 offset = 0;
    while (offset < data.size()) {
        if (!ensureOpen())
            return;
        qint64 room = m_maxBytes - m_file.size();
        if (room <= 0) {
            rotate();
            if (!ensureOpen())
                return;
            room = m_maxBytes - m_file.size();
            if (room <= 0)
                return;  // 连清空都做不到：丢弃，保证不卡住
        }
        const qint64 n = qMin(room, qint64(data.size()) - offset);
        m_file.write(data.constData() + offset, n);
        offset += n;
    }
    m_file.flush();
}
