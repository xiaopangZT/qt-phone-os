#pragma once

#include <QFile>
#include <QString>

// 按大小滚动的追加日志：写满 maxBytes 后把当前文件改名为 <path>.1（覆盖旧的），再开新文件。
// 单个文件严格不超过 maxBytes（数据会在边界处切开）。
class RotatingLog
{
public:
    static constexpr qint64 DefaultMaxBytes = 1024 * 1024;

    explicit RotatingLog(const QString &path, qint64 maxBytes = DefaultMaxBytes);

    void write(const QByteArray &data);

private:
    bool ensureOpen();
    void rotate();

    QString m_path;
    qint64 m_maxBytes;
    QFile m_file;
};
