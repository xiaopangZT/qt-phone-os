#include "appmanifest.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace {

bool fail(QString *error, const QString &msg)
{
    if (error)
        *error = msg;
    return false;
}

bool readString(const QJsonObject &o, const char *key, bool required, QString *out, QString *error)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull()) {
        if (required)
            return fail(error, QStringLiteral("missing field '%1'").arg(QLatin1String(key)));
        return true;
    }
    if (!v.isString())
        return fail(error, QStringLiteral("field '%1' must be a string").arg(QLatin1String(key)));
    *out = v.toString();
    if (required && out->trimmed().isEmpty())
        return fail(error, QStringLiteral("field '%1' must not be empty").arg(QLatin1String(key)));
    return true;
}

bool readInt(const QJsonObject &o, const char *key, bool required, int min, int *out, QString *error)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isUndefined() || v.isNull()) {
        if (required)
            return fail(error, QStringLiteral("missing field '%1'").arg(QLatin1String(key)));
        return true;
    }
    const double d = v.toDouble(-1);
    if (!v.isDouble() || d != static_cast<int>(d) || d < min)
        return fail(error, QStringLiteral("field '%1' must be an integer >= %2").arg(QLatin1String(key)).arg(min));
    *out = static_cast<int>(d);
    return true;
}

} // namespace

bool AppManifest::isValidId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[a-z0-9_]+(\\.[a-z0-9_]+)+$"));
    return id.size() <= 128 && re.match(id).hasMatch();
}

bool AppManifest::isSafeRelativePath(const QString &path)
{
    if (path.isEmpty() || QDir::isAbsolutePath(path) || path.contains(QLatin1Char('\\')))
        return false;
    const QStringList parts = path.split(QLatin1Char('/'));
    return !parts.contains(QStringLiteral(".."));
}

std::optional<AppManifest> AppManifest::fromJson(const QByteArray &json, QString *error)
{
    QJsonParseError perr;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &perr);
    if (perr.error != QJsonParseError::NoError) {
        fail(error, QStringLiteral("invalid JSON: %1").arg(perr.errorString()));
        return std::nullopt;
    }
    if (!doc.isObject()) {
        fail(error, QStringLiteral("manifest must be a JSON object"));
        return std::nullopt;
    }
    const QJsonObject o = doc.object();

    AppManifest m;
    if (!readString(o, "id", true, &m.id, error)
        || !readString(o, "name", true, &m.name, error)
        || !readString(o, "version", true, &m.version, error)
        || !readInt(o, "versionCode", true, 1, &m.versionCode, error)
        || !readString(o, "exec", true, &m.exec, error)
        || !readString(o, "icon", false, &m.icon, error)
        || !readString(o, "arch", true, &m.arch, error)
        || !readInt(o, "minSystemVersion", false, 0, &m.minSystemVersion, error)
        || !readString(o, "description", false, &m.description, error))
        return std::nullopt;

    if (!isValidId(m.id)) {
        fail(error, QStringLiteral("invalid id '%1'").arg(m.id));
        return std::nullopt;
    }
    if (!isSafeRelativePath(m.exec)) {
        fail(error, QStringLiteral("unsafe exec path '%1'").arg(m.exec));
        return std::nullopt;
    }
    if (!m.icon.isEmpty() && !isSafeRelativePath(m.icon)) {
        fail(error, QStringLiteral("unsafe icon path '%1'").arg(m.icon));
        return std::nullopt;
    }
    if (m.arch != QLatin1String("aarch64") && m.arch != QLatin1String("x86_64")) {
        fail(error, QStringLiteral("unknown arch '%1'").arg(m.arch));
        return std::nullopt;
    }
    return m;
}

QString phoneCurrentArch()
{
#if defined(__aarch64__)
    return QStringLiteral("aarch64");
#elif defined(__x86_64__)
    return QStringLiteral("x86_64");
#else
#error "unsupported architecture"
#endif
}
