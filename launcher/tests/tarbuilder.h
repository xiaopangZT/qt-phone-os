#pragma once

#include <QByteArray>
#include <QProcess>
#include <QString>

// 在内存里拼 ustar 归档再用 gzip 压缩，用来构造系统 tar 做不出的恶意包（`..`、绝对路径、外链）。
class TarBuilder
{
public:
    TarBuilder &file(const QString &name, const QByteArray &data, int mode = 0644)
    {
        header(name, '0', mode, data.size());
        pad(data);
        return *this;
    }
    TarBuilder &dir(const QString &name) { header(name, '5', 0755, 0); return *this; }
    TarBuilder &symlink(const QString &name, const QString &target)
    {
        header(name, '2', 0777, 0, target);
        return *this;
    }

    // GNU 长文件名：先发一个 'L' 条目放真名，正式条目的 name 字段只放占位
    TarBuilder &gnuLongFile(const QString &name, const QByteArray &data)
    {
        const QByteArray n = name.toUtf8() + '\0';
        header(QStringLiteral("././@LongLink"), 'L', 0644, n.size());
        pad(n);
        return file(QStringLiteral("placeholder"), data);
    }
    // pax 扩展头里的 path 覆盖正式条目的 name
    TarBuilder &paxFile(const QString &path, const QByteArray &data)
    {
        QByteArray rec = " path=" + path.toUtf8() + "\n";
        // 记录长度包含长度数字本身，迭代到不动点
        int len = rec.size();
        while (rec.size() + QByteArray::number(len).size() != len)
            len = rec.size() + QByteArray::number(len).size();
        rec = QByteArray::number(len) + rec;
        header(QStringLiteral("PaxHeader"), 'x', 0644, rec.size());
        pad(rec);
        return file(QStringLiteral("placeholder"), data);
    }

    TarBuilder &hardlink(const QString &name, const QString &target)
    {
        header(name, '1', 0644, 0, target);
        return *this;
    }

    QByteArray gzipped() const
    {
        QProcess gz;
        gz.start(QStringLiteral("gzip"), { QStringLiteral("-c"), QStringLiteral("-n") });
        gz.write(m_data + QByteArray(1024, '\0'));
        gz.closeWriteChannel();
        if (!gz.waitForFinished() || gz.exitCode() != 0)
            qFatal("gzip failed");
        return gz.readAllStandardOutput();
    }

private:
    void pad(const QByteArray &data)
    {
        m_data += data;
        m_data += QByteArray((512 - data.size() % 512) % 512, '\0');
    }
    static void put(QByteArray &h, int off, int len, const QByteArray &v)
    {
        h.replace(off, qMin(len, v.size()), v.left(len));
    }
    static QByteArray octal(qint64 v, int len)
    {
        return QByteArray::number(v, 8).rightJustified(len - 1, '0') + '\0';
    }

    void header(const QString &name, char type, int mode, qint64 size, const QString &link = QString())
    {
        QByteArray h(512, '\0');
        put(h, 0, 100, name.toUtf8());
        put(h, 100, 8, octal(mode, 8));
        put(h, 108, 8, octal(0, 8));
        put(h, 116, 8, octal(0, 8));
        put(h, 124, 12, octal(size, 12));
        put(h, 136, 12, octal(0, 12));
        put(h, 148, 8, QByteArray(8, ' '));
        h[156] = type;
        put(h, 157, 100, link.toUtf8());
        put(h, 257, 8, QByteArray("ustar\0" "00", 8));
        put(h, 265, 32, "root");
        put(h, 297, 32, "root");
        int sum = 0;
        for (char c : h)
            sum += static_cast<unsigned char>(c);
        put(h, 148, 8, QByteArray::number(sum, 8).rightJustified(6, '0') + QByteArray("\0 ", 2));
        m_data += h;
    }

    QByteArray m_data;
};
