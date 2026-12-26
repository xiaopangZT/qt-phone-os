#include "credentials.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QRegularExpression>

Credentials::State Credentials::load(const QString &dir, Credentials *out)
{
    QFile pem(QDir(dir).filePath(QStringLiteral("ed25519-private.pem")));
    QFile info(QDir(dir).filePath(QStringLiteral("qweather.txt")));
    if (!pem.open(QIODevice::ReadOnly) || !info.open(QIODevice::ReadOnly))
        return Missing;

    static const QRegularExpression idPattern(QStringLiteral("^[A-Za-z0-9_-]+$"));
    static const QRegularExpression hostPattern(QStringLiteral("^[A-Za-z0-9_-]+(\\.[A-Za-z0-9_-]+)+$"));
    QHash<QString, QString> fields;
    QString text = QString::fromUtf8(info.readAll());
    if (text.startsWith(QChar::ByteOrderMark))
        text.remove(0, 1);
    for (const QString &raw : text.split(QLatin1Char('\n'))) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const int eq = line.indexOf(QLatin1Char('='));
        const QString key = line.left(eq).trimmed();
        const QString value = line.mid(eq + 1).trimmed();
        const bool isHost = key == QLatin1String("host");
        const bool known = isHost || key == QLatin1String("kid") || key == QLatin1String("sub") || key == QLatin1String("iss");
        if (eq < 0 || !known || fields.contains(key) || !(isHost ? hostPattern : idPattern).match(value).hasMatch())
            return Invalid;
        fields.insert(key, value);
    }

    Credentials c;
    c.privateKeyPem = pem.readAll();
    c.kid = fields.value(QStringLiteral("kid")).toLatin1();
    c.sub = fields.value(QStringLiteral("sub")).toLatin1();
    c.iss = fields.value(QStringLiteral("iss")).toLatin1();
    c.host = fields.value(QStringLiteral("host"));
    if (c.kid.isEmpty() || c.sub.isEmpty() || c.host.isEmpty())
        return Invalid;
    *out = c;
    return Ok;
}
