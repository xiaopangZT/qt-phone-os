#include "citystore.h"

#include <QDebug>
#include <QDir>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

#include <algorithm>

static const QString kCurrent = QStringLiteral("current");
static const QString kDaily = QStringLiteral("daily");
static constexpr int kMaxHistory = 20;
static const QString kInMemory = QStringLiteral(":memory:");

static const char *const kSchema[] = {
    "CREATE TABLE IF NOT EXISTS history_city ("
    "id TEXT PRIMARY KEY, name TEXT NOT NULL, name_en TEXT, adm2 TEXT, adm1 TEXT, country TEXT, "
    "lat REAL NOT NULL, lon REAL NOT NULL, utc_offset INTEGER NOT NULL, selected_at INTEGER NOT NULL)",
    "CREATE TABLE IF NOT EXISTS weather_cache ("
    "city_id TEXT NOT NULL, kind TEXT NOT NULL, body TEXT NOT NULL, fetched_at INTEGER NOT NULL, "
    "PRIMARY KEY (city_id, kind))",
};

// SQLite 的错误码
static constexpr int kSqliteCorrupt = 11;
static constexpr int kSqliteCantOpen = 14;
static constexpr int kSqliteNotADb = 26;

CityStore::CityStore(const QString &dataDir)
    : m_settingsFile(dataDir.isEmpty() ? QString() : QDir(dataDir).filePath(QStringLiteral("settings.ini")))
    , m_connection(QUuid::createUuid().toString())
{
    QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    if (dataDir.isEmpty() || !openFile(dataDir))
        open(kInMemory);
}

bool CityStore::openFile(const QString &dataDir)
{
    QDir().mkpath(dataDir);
    const QString path = QDir(dataDir).filePath(QStringLiteral("weather.db"));
    const OpenResult result = open(path);
    if (result != Broken)
        return result == Opened;
    qWarning("weather: database is broken, rebuilding");
    const QString backup = path + QStringLiteral(".bak");
    QFile::remove(backup);  // 只留最近一份
    QFile::remove(path + QStringLiteral("-journal"));  // 不能让旧库的日志用到新库上
    return QFile::rename(path, backup) && open(path) == Opened;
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
            const auto create = [&query](const char *sql) { return query.exec(QLatin1String(sql)); };
            if (intact && std::all_of(std::begin(kSchema), std::end(kSchema), create))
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

City CityStore::currentCity() const
{
    if (m_settingsFile.isEmpty())
        return City::initial();
    QSettings settings(m_settingsFile, QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("city"));
    const auto text = [&settings](const char *key) { return settings.value(QLatin1String(key)).toString(); };
    bool ok[3];
    const City city { text("id"), text("name"), text("nameEn"), text("adm2"), text("adm1"), text("country"),
                      text("latitude").toDouble(&ok[0]), text("longitude").toDouble(&ok[1]), text("utcOffset").toInt(&ok[2]) };
    return city.isValid() && ok[0] && ok[1] && ok[2] ? city : City::initial();
}

void CityStore::setCurrentCity(const City &city)
{
    if (m_settingsFile.isEmpty())
        return;
    QSettings settings(m_settingsFile, QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("city"));
    const QPair<const char *, QVariant> values[] = {
        { "id", city.id }, { "name", city.name }, { "nameEn", city.nameEn }, { "adm2", city.adm2 }, { "adm1", city.adm1 },
        { "country", city.country }, { "latitude", city.latitude }, { "longitude", city.longitude }, { "utcOffset", city.utcOffsetSecs },
    };
    for (const auto &value : values)
        settings.setValue(QLatin1String(value.first), value.second);
}

QVector<City> CityStore::history() const
{
    QVector<City> cities;
    QSqlQuery query(database());
    query.exec(QStringLiteral("SELECT id, name, name_en, adm2, adm1, country, lat, lon, utc_offset FROM history_city "
                              "ORDER BY selected_at DESC"));
    while (query.next()) {
        const auto text = [&query](int column) { return query.value(column).toString(); };
        cities.append({ text(0), text(1), text(2), text(3), text(4), text(5), query.value(6).toDouble(), query.value(7).toDouble(),
                        query.value(8).toInt() });
    }
    return cities;
}

void CityStore::addToHistory(const City &city, const QDateTime &selectedAt)
{
    QSqlDatabase db = database();
    db.transaction();
    QSqlQuery query(db);
    // 同一毫秒里连选，或者时钟往回拨了，也要比已有的都新
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO history_city "
                                 "(id, name, name_en, adm2, adm1, country, lat, lon, utc_offset, selected_at) "
                                 "SELECT ?, ?, ?, ?, ?, ?, ?, ?, ?, MAX(?, COALESCE(MAX(selected_at) + 1, 0)) FROM history_city"));
    for (const QVariant &value : { QVariant(city.id), QVariant(city.name), QVariant(city.nameEn), QVariant(city.adm2),
                                   QVariant(city.adm1), QVariant(city.country), QVariant(city.latitude), QVariant(city.longitude),
                                   QVariant(city.utcOffsetSecs), QVariant(selectedAt.toMSecsSinceEpoch()) })
        query.addBindValue(value);
    bool ok = query.exec();
    query.prepare(QStringLiteral("DELETE FROM history_city WHERE id NOT IN "
                                 "(SELECT id FROM history_city ORDER BY selected_at DESC LIMIT ?)"));
    query.addBindValue(kMaxHistory);
    ok = ok && query.exec();
    commit(ok, query);
}

void CityStore::setEnglishName(const QString &cityId, const QString &name)
{
    QSqlQuery query(database());
    query.prepare(QStringLiteral("UPDATE history_city SET name_en = ? WHERE id = ?"));
    query.addBindValue(name);
    query.addBindValue(cityId);
    if (!query.exec())
        qWarning("weather: cannot save English name: %s", qUtf8Printable(query.lastError().text()));
}

void CityStore::removeFromHistory(const QString &cityId)
{
    QSqlQuery query(database());
    query.prepare(QStringLiteral("DELETE FROM history_city WHERE id = ?"));
    query.addBindValue(cityId);
    if (!query.exec())
        qWarning("weather: cannot remove city: %s", qUtf8Printable(query.lastError().text()));
}

void CityStore::pruneWeather(const QStringList &cityIdsToKeep)
{
    QSqlQuery query(database());
    const QStringList marks = QVector<QString>(cityIdsToKeep.size(), QStringLiteral("?")).toList();
    query.prepare(QStringLiteral("DELETE FROM weather_cache WHERE city_id NOT IN (%1)").arg(marks.join(QLatin1Char(','))));
    for (const QString &id : cityIdsToKeep)
        query.addBindValue(id);
    if (!query.exec())
        qWarning("weather: cannot prune cache: %s", qUtf8Printable(query.lastError().text()));
}

// 前面的语句都成功时提交，否则撤销
void CityStore::commit(bool ok, const QSqlQuery &query)
{
    QSqlDatabase db = database();
    if (ok && db.commit())
        return;
    const QSqlError error = query.lastError().isValid() ? query.lastError() : db.lastError();
    qWarning("weather: cannot save: %s", qUtf8Printable(error.text()));
    db.rollback();
}

CityStore::Weather CityStore::weather(const QString &cityId) const
{
    QSqlQuery query(database());
    query.prepare(QStringLiteral("SELECT kind, body, fetched_at FROM weather_cache WHERE city_id = ?"));
    query.addBindValue(cityId);
    query.exec();
    Weather w;
    while (query.next()) {
        const QJsonObject body = QJsonDocument::fromJson(query.value(1).toByteArray()).object();
        const QDateTime fetchedAt = QDateTime::fromMSecsSinceEpoch(query.value(2).toLongLong());
        if (query.value(0).toString() == kCurrent) {
            w.current = body;
            w.currentAt = fetchedAt;
        } else {
            w.daily = body;
            w.dailyAt = fetchedAt;
        }
    }
    return w;
}

void CityStore::saveWeather(const QString &cityId, const Weather &weather)
{
    QSqlDatabase db = database();
    // 两份一起保存，不会一份新一份旧
    bool ok = db.transaction();
    QSqlQuery query(db);
    query.prepare(QStringLiteral("INSERT OR REPLACE INTO weather_cache (city_id, kind, body, fetched_at) VALUES (?, ?, ?, ?)"));
    const auto save = [&](const QString &kind, const QJsonObject &body, const QDateTime &fetchedAt) {
        if (body.isEmpty())
            return;
        query.addBindValue(cityId);
        query.addBindValue(kind);
        query.addBindValue(QString::fromUtf8(QJsonDocument(body).toJson(QJsonDocument::Compact)));
        query.addBindValue(fetchedAt.toMSecsSinceEpoch());
        ok = ok && query.exec();
    };
    save(kCurrent, weather.current, weather.currentAt);
    save(kDaily, weather.daily, weather.dailyAt);
    commit(ok, query);
}
