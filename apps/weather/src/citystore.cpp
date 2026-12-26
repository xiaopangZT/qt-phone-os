#include "citystore.h"

#include <QDebug>
#include <QDir>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include <algorithm>
#include <limits>

static const QString kCurrent = QStringLiteral("current");
static const QString kDaily = QStringLiteral("daily");

// SQLite 的错误码
static constexpr int kSqliteCorrupt = 11;
static constexpr int kSqliteCantOpen = 14;
static constexpr int kSqliteNotADb = 26;

CityStore::CityStore(const QString &dataDir)
    : m_connection(QUuid::createUuid().toString())
{
    QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    if (dataDir.isEmpty())
        return;
    QDir().mkpath(dataDir);
    const QString path = QDir(dataDir).filePath(QStringLiteral("weather.db"));
    if (open(path) != Broken)
        return;
    qWarning("weather: database is broken, rebuilding");
    const QString backup = path + QStringLiteral(".bak");
    QFile::remove(backup);  // 只留最近一份
    QFile::remove(path + QStringLiteral("-journal"));  // 不能让旧库的日志用到新库上
    if (QFile::rename(path, backup))
        open(path);
}

CityStore::~CityStore()
{
    database().close();
    QSqlDatabase::removeDatabase(m_connection);
}

QSqlDatabase CityStore::database() const { return QSqlDatabase::database(m_connection, false); }

CityStore::OpenResult CityStore::open(const QString &path)
{
    QSqlDatabase db = database();
    db.setDatabaseName(path);
    QSqlError error;
    bool intact = true;
    if (db.open()) {
        QSqlQuery query(db);
        // 数据很少，每次都检查一遍。损坏的页不检查的话，要到读写时才会出错
        if (query.exec(QStringLiteral("PRAGMA quick_check")) && query.next()) {
            intact = query.value(0).toString() == QLatin1String("ok");
            query.finish();
            if (intact
                && query.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS weather_cache ("
                                             "city_id TEXT NOT NULL, kind TEXT NOT NULL, body TEXT NOT NULL, "
                                             "fetched_at INTEGER NOT NULL, PRIMARY KEY (city_id, kind))")))
                return Opened;
        }
        error = query.lastError();
    } else {
        error = db.lastError();
    }
    db.close();
    // 磁盘满、被占用等情况不算损坏，不能把好的数据库换掉
    const int code = error.nativeErrorCode().toInt() & 0xff;
    if (!intact || code == kSqliteCorrupt || code == kSqliteCantOpen || code == kSqliteNotADb)
        return Broken;
    qWarning("weather: cannot open database: %s", qUtf8Printable(error.text()));
    return Unavailable;
}

CityStore::Weather CityStore::weather(const QString &cityId) const
{
    if (!database().isOpen())
        return {};
    QSqlQuery query(database());
    query.prepare(QStringLiteral("SELECT kind, body, fetched_at FROM weather_cache WHERE city_id = ?"));
    query.addBindValue(cityId);
    query.exec();
    Weather w;
    qint64 fetchedAt = std::numeric_limits<qint64>::max();
    while (query.next()) {
        const QJsonObject body = QJsonDocument::fromJson(query.value(1).toByteArray()).object();
        (query.value(0).toString() == kCurrent ? w.current : w.daily) = body;
        fetchedAt = std::min(fetchedAt, query.value(2).toLongLong());
    }
    if (w.current.isEmpty() || w.daily.isEmpty())
        return {};
    w.fetchedAt = QDateTime::fromMSecsSinceEpoch(fetchedAt);
    return w;
}

void CityStore::saveWeather(const QString &cityId, const Weather &weather)
{
    QSqlDatabase db = database();
    if (!db.isOpen())
        return;
    // 两份一起保存，不会一份新一份旧
    bool ok = db.transaction();
    QSqlQuery query(db);
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO weather_cache (city_id, kind, body, fetched_at) VALUES (?, ?, ?, ?)"));
    for (const QString &kind : { kCurrent, kDaily }) {
        const QJsonObject &body = kind == kCurrent ? weather.current : weather.daily;
        query.addBindValue(cityId);
        query.addBindValue(kind);
        query.addBindValue(QString::fromUtf8(QJsonDocument(body).toJson(QJsonDocument::Compact)));
        query.addBindValue(weather.fetchedAt.toMSecsSinceEpoch());
        ok = ok && query.exec();
    }
    ok = ok && db.commit();
    if (!ok) {
        const QSqlError error = query.lastError().isValid() ? query.lastError() : db.lastError();
        qWarning("weather: cannot save cache: %s", qUtf8Printable(error.text()));
        db.rollback();
    }
}
