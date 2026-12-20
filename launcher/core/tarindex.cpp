#include "tarindex.h"

#include <QFile>

#include <algorithm>
#include <cstring>
#include <limits>

#include <zlib.h>

namespace {

constexpr int Block = 512;
constexpr qint64 MaxMetaSize = 1 << 20;  // 长文件名 / pax 头的上限

// 以 gzip 流的方式顺序读出解压后的字节。
class GzReader
{
public:
    explicit GzReader(QFile *file)
        : m_file(file)
    {
        m_ok = inflateInit2(&m_z, 16 + MAX_WBITS) == Z_OK;
    }
    ~GzReader() { inflateEnd(&m_z); }

    // 读满 n 字节；不够（流结束或出错）返回 false。
    bool read(char *out, qint64 n)
    {
        while (n > 0) {
            if (m_bufPos == m_buf.size() && !fill())
                return false;
            const qint64 take = qMin<qint64>(n, m_buf.size() - m_bufPos);
            if (out) {
                memcpy(out, m_buf.constData() + m_bufPos, size_t(take));
                out += take;
            }
            m_bufPos += int(take);
            n -= take;
        }
        return true;
    }
    QString error() const { return m_error; }

private:
    bool fill()
    {
        if (!m_ok || m_ended)
            return false;
        m_buf.resize(64 * 1024);
        m_z.next_out = reinterpret_cast<Bytef *>(m_buf.data());
        m_z.avail_out = uInt(m_buf.size());
        while (m_z.avail_out == uInt(m_buf.size())) {
            if (m_z.avail_in == 0) {
                const qint64 got = m_file->read(m_in, sizeof m_in);
                if (got <= 0) {
                    m_error = QStringLiteral("gzip 数据不完整");
                    return false;
                }
                m_z.next_in = reinterpret_cast<Bytef *>(m_in);
                m_z.avail_in = uInt(got);
            }
            const int rc = inflate(&m_z, Z_NO_FLUSH);
            if (rc == Z_STREAM_END) {
                m_ended = true;
                break;
            }
            if (rc != Z_OK) {
                m_error = QStringLiteral("gzip 数据损坏");
                return false;
            }
        }
        m_buf.resize(m_buf.size() - int(m_z.avail_out));
        m_bufPos = 0;
        return !m_buf.isEmpty();
    }

    QFile *m_file;
    z_stream m_z {};
    bool m_ok = false;
    bool m_ended = false;
    char m_in[64 * 1024];
    QByteArray m_buf;
    int m_bufPos = 0;
    QString m_error;
};

QByteArray field(const char *h, int off, int len)
{
    const char *p = h + off;
    int n = 0;
    while (n < len && p[n] != '\0')
        ++n;
    return QByteArray(p, n);
}

// 八进制数字段；最高位置 1 时是 GNU 的 base-256 编码。
std::optional<qint64> number(const char *h, int off, int len)
{
    const auto *p = reinterpret_cast<const unsigned char *>(h + off);
    if (p[0] & 0x80) {
        qint64 v = p[0] & 0x7f;
        for (int i = 1; i < len; ++i) {
            if (v > (std::numeric_limits<qint64>::max() >> 8))
                return std::nullopt;
            v = (v << 8) | p[i];
        }
        return v;
    }
    const QByteArray text = field(h, off, len).trimmed();
    if (text.isEmpty())
        return 0;
    bool ok = false;
    const qint64 v = text.toLongLong(&ok, 8);
    return ok && v >= 0 ? std::optional<qint64>(v) : std::nullopt;
}

bool checksumOk(const char *h)
{
    const auto stored = number(h, 148, 8);
    if (!stored)
        return false;
    qint64 sum = 0;
    for (int i = 0; i < Block; ++i)
        sum += (i >= 148 && i < 156) ? ' ' : static_cast<unsigned char>(h[i]);
    return sum == *stored;
}

// pax 扩展头："<长度> <键>=<值>\n" 的序列。
void parsePax(const QByteArray &data, QString *path, QString *linkpath)
{
    int pos = 0;
    while (pos < data.size()) {
        const int space = data.indexOf(' ', pos);
        if (space < 0)
            return;
        bool ok = false;
        const int len = data.mid(pos, space - pos).toInt(&ok);
        if (!ok || len <= 0 || pos + len > data.size())
            return;
        const QByteArray record = data.mid(space + 1, pos + len - space - 2);  // 去掉结尾的 '\n'
        const int eq = record.indexOf('=');
        if (eq > 0) {
            const QByteArray key = record.left(eq);
            if (key == "path")
                *path = QString::fromUtf8(record.mid(eq + 1));
            else if (key == "linkpath")
                *linkpath = QString::fromUtf8(record.mid(eq + 1));
        }
        pos += len;
    }
}

} // namespace

std::optional<QVector<TarEntry>> readTarGzIndex(const QString &path, QString *error)
{
    auto fail = [error](const QString &msg) -> std::optional<QVector<TarEntry>> {
        if (error)
            *error = msg;
        return std::nullopt;
    };

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("无法打开包：%1").arg(file.errorString()));
    GzReader gz(&file);

    QVector<TarEntry> entries;
    QString longName, longLink, paxPath, paxLink;
    char h[Block];
    while (true) {
        if (!gz.read(h, Block))
            return fail(gz.error().isEmpty() ? QStringLiteral("tar 数据不完整") : gz.error());
        if (std::all_of(h, h + Block, [](char c) { return c == '\0'; }))
            break;  // 归档结束
        if (!checksumOk(h))
            return fail(QStringLiteral("tar 头校验和错误"));
        const auto size = number(h, 124, 12);
        if (!size)
            return fail(QStringLiteral("tar 头大小字段错误"));
        const qint64 padded = (*size + Block - 1) / Block * Block;
        const char type = h[156];

        // 元数据条目：内容作用于下一个条目
        if (type == 'L' || type == 'K' || type == 'x' || type == 'g') {
            if (*size > MaxMetaSize)
                return fail(QStringLiteral("tar 扩展头过大"));
            QByteArray data(int(padded), '\0');
            if (!gz.read(data.data(), padded))
                return fail(QStringLiteral("tar 数据不完整"));
            data.truncate(int(*size));
            if (type == 'L')
                longName = QString::fromUtf8(field(data.constData(), 0, data.size()));
            else if (type == 'K')
                longLink = QString::fromUtf8(field(data.constData(), 0, data.size()));
            else if (type == 'x')
                parsePax(data, &paxPath, &paxLink);
            continue;
        }

        TarEntry e;
        QByteArray name = field(h, 0, 100);
        // 只有 POSIX ustar（magic "ustar\0"）才有 prefix 字段；GNU 格式（"ustar "）在那里放的是别的东西
        if (memcmp(h + 257, "ustar\0", 6) == 0) {
            const QByteArray prefix = field(h, 345, 155);
            if (!prefix.isEmpty())
                name = prefix + '/' + name;
        }
        e.name = !paxPath.isEmpty() ? paxPath : !longName.isEmpty() ? longName : QString::fromUtf8(name);
        e.linkTarget = !paxLink.isEmpty() ? paxLink : !longLink.isEmpty() ? longLink : QString::fromUtf8(field(h, 157, 100));
        switch (type) {
        case '0': case '\0': case '7':
            e.type = TarEntry::File;
            break;
        case '5':
            e.type = TarEntry::Directory;
            break;
        case '2':
            e.type = TarEntry::Symlink;
            break;
        case '1':
            e.type = TarEntry::Hardlink;
            break;
        default:
            e.type = TarEntry::Other;
        }
        if (e.type != TarEntry::Symlink && e.type != TarEntry::Hardlink)
            e.linkTarget.clear();
        entries.push_back(e);
        longName.clear();
        longLink.clear();
        paxPath.clear();
        paxLink.clear();

        // 硬链接、目录等的 size 一般为 0；普通文件跳过内容
        if (!gz.read(nullptr, padded))
            return fail(QStringLiteral("tar 数据不完整"));
    }
    return entries;
}
