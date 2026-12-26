#include "testhttpserver.h"
#include "weathercontroller.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <openssl/evp.h>
#include <openssl/pem.h>

#include <memory>

static const char *const kCurrentPath = "/weather/v1/current/22.94/113.36";
static const char *const kDailyPath = "/weather/v1/daily/22.94/113.36";
static const char *const kKid = "TESTKID001";
static const char *const kSub = "TESTSUB002";
static const char *const kIss = "TESTISS003";
static const char *const kHost = "api.weather.example.com";

// 2026-12-26 从和风取的真实响应（去掉了没用到的字段）
static QJsonObject readData(const QString &name)
{
    QFile f(QStringLiteral(WEATHER_SOURCE_DIR "/tests/data/") + name);
    if (!f.open(QIODevice::ReadOnly))
        qFatal("cannot open %s", qPrintable(name));
    return QJsonDocument::fromJson(f.readAll()).object();
}
static QJsonObject currentWeather() { return readData("current.json"); }
static QJsonObject dailyForecast() { return readData("daily.json"); }

// 把 path（用点分隔，数组用下标）指向的值换掉
static QJsonValue replaced(const QJsonValue &root, QStringList path, const QJsonValue &value)
{
    if (path.isEmpty())
        return value;
    const QString key = path.takeFirst();
    if (root.isArray()) {
        QJsonArray a = root.toArray();
        a[key.toInt()] = replaced(a[key.toInt()], path, value);
        return a;
    }
    QJsonObject o = root.toObject();
    o[key] = replaced(o[key], path, value);
    return o;
}
static QJsonObject replaced(const QJsonObject &root, const QString &path, const QJsonValue &value)
{
    return replaced(QJsonValue(root), path.split('.'), value).toObject();
}

static QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(); }

// 测试时现场生成的 Ed25519 密钥对
class TestKey
{
public:
    TestKey()
    {
        EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, nullptr);
        EVP_PKEY_keygen_init(ctx);
        EVP_PKEY_keygen(ctx, &m_key);
        EVP_PKEY_CTX_free(ctx);
    }
    ~TestKey() { EVP_PKEY_free(m_key); }

    QByteArray pem() const
    {
        BIO *bio = BIO_new(BIO_s_mem());
        PEM_write_bio_PrivateKey(bio, m_key, nullptr, nullptr, 0, nullptr, nullptr);
        char *data = nullptr;
        const long size = BIO_get_mem_data(bio, &data);
        const QByteArray pem(data, int(size));
        BIO_free(bio);
        return pem;
    }

    bool verify(const QByteArray &message, const QByteArray &signature) const
    {
        EVP_MD_CTX *ctx = EVP_MD_CTX_new();
        EVP_DigestVerifyInit(ctx, nullptr, nullptr, nullptr, m_key);
        const int ok = EVP_DigestVerify(ctx, reinterpret_cast<const uchar *>(signature.constData()), size_t(signature.size()),
                                        reinterpret_cast<const uchar *>(message.constData()), size_t(message.size()));
        EVP_MD_CTX_free(ctx);
        return ok == 1;
    }

private:
    EVP_PKEY *m_key = nullptr;
};

class TestWeather : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_tmp;
    std::unique_ptr<TestHttpServer> m_server;
    std::unique_ptr<TestKey> m_key;
    QDateTime m_now;

    void write(const QString &name, const QByteArray &data)
    {
        QFile f(m_tmp->filePath(name));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(data);
    }

    void writeCredentials(const QByteArray &extra = QByteArray())
    {
        write("ed25519-private.pem", m_key->pem());
        write("qweather.txt", QByteArray("kid=") + kKid + "\nsub=" + kSub + "\nhost=" + kHost + "\n" + extra);
    }

    WeatherConfig config()
    {
        WeatherConfig c;
        c.credentialsDir = m_tmp->path();
        c.apiUrl = m_server->url(QString());
        c.now = [this] { return m_now; };
        c.clockCheckMs = 20;
        c.credentialsCheckMs = 20;
        return c;
    }

    // 加上缓存（每次写入都要落盘，所以只在需要时用），并且让定时检查跑得快一些
    WeatherConfig cachedConfig()
    {
        WeatherConfig c = config();
        c.dataDir = m_tmp->filePath("data");
        c.tickMs = 10;
        return c;
    }

    // 请求实时天气的那些请求。每次加载都会同时请求每日预报
    QList<TestHttpServer::Request> currentRequests() const
    {
        QList<TestHttpServer::Request> list;
        for (const auto &request : m_server->requests()) {
            if (request.path == kCurrentPath)
                list.append(request);
        }
        return list;
    }

    // 收到的第 index 个实时天气请求里的 JWT；验证签名后返回 {header, payload}
    QPair<QJsonObject, QJsonObject> verifiedJwt(int index)
    {
        const QByteArray auth = currentRequests().at(index).headers.value("authorization");
        const QList<QByteArray> parts = auth.mid(int(qstrlen("Bearer "))).split('.');
        const auto decode = [](const QByteArray &part) { return QByteArray::fromBase64(part, QByteArray::Base64UrlEncoding); };
        if (!auth.startsWith("Bearer ") || parts.size() != 3 || auth.contains('=')
            || !m_key->verify(parts[0] + '.' + parts[1], decode(parts[2])))
            return {};
        return { QJsonDocument::fromJson(decode(parts[0])).object(), QJsonDocument::fromJson(decode(parts[1])).object() };
    }

    void serve(const QJsonObject &body) { m_server->setRoute(kCurrentPath, { 200, json(body) }); }
    void serveDaily(const QJsonObject &body) { m_server->setRoute(kDailyPath, { 200, json(body) }); }
    // 先正常打开一次，留下缓存
    void fillCache()
    {
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
    }
    // 时钟往前拨，等定时检查跑过几次。返回新增的加载次数
    int loadsAfter(int secs)
    {
        const int before = currentRequests().size();
        m_now = m_now.addSecs(secs);
        QTest::qWait(30);
        const int loads = currentRequests().size() - before;
        // 等请求结束，下一次拨时钟才有效
        if (!QTest::qWaitFor([this] { return m_server->unfinishedRequests() == 0; }))
            qWarning("server is still busy");
        QTest::qWait(10);
        return loads;
    }
    // 模拟断网：响应传到一半断开
    void takeServerDown() { m_server->setRoute(kCurrentPath, { 200, json(currentWeather()), 0 }); }
    void setNow(const char *iso) { m_now = QDateTime::fromString(iso, Qt::ISODate); }

private slots:
    void init()
    {
        m_tmp = std::make_unique<QTemporaryDir>();
        m_server = std::make_unique<TestHttpServer>();
        m_key = std::make_unique<TestKey>();
        setNow("2026-12-26T15:20:00+08:00");
        serve(currentWeather());
        serveDaily(dailyForecast());
        writeCredentials();
    }

    void showsCurrentWeatherOfDefaultCity()
    {
        WeatherController c(config());
        QCOMPARE(c.status(), WeatherController::Loading);
        QVERIFY(!c.hasWeather());
        QCOMPARE(c.cityName(), QString("广州番禺"));

        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QVERIFY(c.hasWeather());
        QCOMPARE(c.dateText(), QString("12月26日 周六"));
        QCOMPARE(c.temperature(), QString("13"));
        QCOMPARE(c.condition(), QString("多云"));
        QCOMPARE(c.conditionIcon(), QString("101"));
        QCOMPARE(c.windDirection(), QString("北风"));
        QCOMPARE(c.windScale(), QString("5 级"));
        QCOMPARE(c.humidity(), QString("34%"));
        QCOMPARE(c.attributions(), QStringList { "https://developer.qweather.com/attribution.html" });
        QVERIFY(c.message().isEmpty());

        QCOMPARE(currentRequests().size(), 1);
        const auto request = currentRequests().first();
        QCOMPARE(request.method, QByteArray("GET"));
        QCOMPARE(request.query.queryItemValue("localTime"), QString("true"));
        QCOMPARE(request.query.queryItemValue("lang"), QString("zh"));
    }

    // ---- 数据转换 ----

    void convertsValues_data()
    {
        QTest::addColumn<QString>("path");  // 要改的字段，用点分隔
        QTest::addColumn<QJsonValue>("value");
        QTest::addColumn<QByteArray>("property");
        QTest::addColumn<QString>("expected");
        const auto row = [](const char *name, const char *path, const QJsonValue &value, const char *property, const char *expected) {
            QTest::newRow(name) << path << value << QByteArray(property) << QString(expected);
        };
        row("负温度", "temperature.value", -7.4, "temperature", "-7");
        row("接近零的负温度不显示负号", "temperature.value", -0.4, "temperature", "0");
        row("负温度四舍五入", "temperature.value", -2.6, "temperature", "-3");
        row("湿度取整", "humidity", 0.567, "humidity", "57%");
        row("湿度 100%", "humidity", 1, "humidity", "100%");
        row("没有湿度", "humidity", QJsonValue(), "humidity", "--");
        row("无风", "wind.direction.compass", "none", "windDirection", "无风");
        row("风向不定", "wind.direction.compass", "vrb", "windDirection", "风向不定");
        row("16 方位并成 8 方位", "wind.direction.compass", "ssw", "windDirection", "西南风");
        row("西北风", "wind.direction.compass", "nnw", "windDirection", "西北风");
        row("不认识的风向", "wind.direction.compass", "xyz", "windDirection", "--");
        row("0 级风", "wind.scale", 0, "windScale", "0 级");
        row("没有风", "wind", QJsonValue(), "windScale", "--");
        row("未知天气代码用通用图标", "condition.code", "777", "conditionIcon", "999");
        row("未知代码仍显示描述", "condition.text", "火山灰", "condition", "火山灰");
    }

    void convertsValues()
    {
        QFETCH(QString, path);
        QFETCH(QJsonValue, value);
        QFETCH(QByteArray, property);
        QFETCH(QString, expected);
        serve(replaced(currentWeather(), path, value));
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.property(property).toString(), expected);
    }

    void everyWeatherIconIsUsedForItsCode()
    {
        // icons/weather/、qml.qrc 和代码里的列表要一致
        QFile qrc(QStringLiteral(WEATHER_SOURCE_DIR "/qml.qrc"));
        QVERIFY(qrc.open(QIODevice::ReadOnly));
        const QByteArray resources = qrc.readAll();
        const QFileInfoList icons = QDir(QStringLiteral(WEATHER_SOURCE_DIR "/icons/weather")).entryInfoList({ "*.svg" });
        QVERIFY(icons.size() > 50);
        QCOMPARE(resources.count("<file>icons/weather/"), icons.size());
        for (const QFileInfo &icon : icons) {
            QVERIFY2(resources.contains("<file>icons/weather/" + icon.fileName().toUtf8() + "</file>"), qPrintable(icon.fileName()));
            QJsonObject body = currentWeather();
            body["condition"] = QJsonObject { { "text", "x" }, { "code", icon.baseName() } };
            // 夜间样式只在夜里用
            const bool nightIcon = QStringList { "150", "151", "152", "153", "350", "351", "456", "457" }.contains(icon.baseName());
            setNow(nightIcon ? "2026-12-26T22:00:00+08:00" : "2026-12-26T12:00:00+08:00");
            serve(body);
            WeatherController c(config());
            QTRY_COMPARE(c.status(), WeatherController::Ready);
            QCOMPARE(c.conditionIcon(), icon.baseName());
        }
    }

    // ---- 每日预报 ----

    static QStringList column(const WeatherController &c, const char *key)
    {
        QStringList values;
        for (const QVariant &day : c.forecast())
            values << day.toMap().value(key).toString();
        return values;
    }

    void showsForecastForNextFiveDays()
    {
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        const auto request = m_server->requests().last().path == kDailyPath ? m_server->requests().last() : m_server->requests().first();
        QCOMPARE(request.query.queryItemValue("days"), QString("7"));
        QCOMPARE(request.query.queryItemValue("localTime"), QString("true"));

        // 今天的数据在上半部分
        QCOMPARE(c.high(), QString("14"));
        QCOMPARE(c.low(), QString("9"));
        QCOMPARE(c.sunrise(), QString("07:05"));
        QCOMPARE(c.sunset(), QString("17:48"));

        // 预报从明天开始
        QCOMPARE(column(c, "weekday"), (QStringList { "周日", "周一", "周二", "周三", "周四" }));
        QCOMPARE(column(c, "date"), (QStringList { "12/27", "12/28", "12/29", "12/30", "12/31" }));
        QCOMPARE(column(c, "dayText"), (QStringList { "晴", "少云", "小雨", "晴间多云", "多云" }));
        QCOMPARE(column(c, "dayIcon"), (QStringList { "100", "102", "305", "103", "101" }));
        QCOMPARE(column(c, "nightText"), (QStringList { "晴", "小雨", "阴", "多云", "多云" }));
        QCOMPARE(column(c, "nightIcon"), (QStringList { "150", "305", "104", "151", "151" }));
        QCOMPARE(column(c, "low"), (QStringList { "6", "7", "10", "16", "17" }));
        QCOMPARE(column(c, "high"), (QStringList { "15", "17", "19", "23", "24" }));
    }

    void temperatureBarsShareOneScale()
    {
        QJsonObject body = dailyForecast();
        const double lows[] = { -30, 0, 5, 10, 2, 4, -30 };  // 第一个是今天，最后一个超出 5 天，都不算在范围里
        const double highs[] = { 50, 10, 20, 15, 2, 8, 50 };
        for (int i = 0; i < 7; ++i) {
            body = replaced(body, QStringLiteral("days.%1.temperatureMin.value").arg(i), lows[i]);
            body = replaced(body, QStringLiteral("days.%1.temperatureMax.value").arg(i), highs[i]);
        }
        serveDaily(body);
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(column(c, "barStart"), (QStringList { "0", "0.25", "0.5", "0.1", "0.2" }));
        QCOMPARE(column(c, "barEnd"), (QStringList { "0.5", "1", "0.75", "0.1", "0.4" }));
    }

    void temperatureBarsFillTheScaleWhenAllDaysAreEqual()
    {
        QJsonObject body = dailyForecast();
        for (int i = 0; i < 7; ++i) {
            body = replaced(body, QStringLiteral("days.%1.temperatureMin.value").arg(i), 5);
            body = replaced(body, QStringLiteral("days.%1.temperatureMax.value").arg(i), 5);
        }
        serveDaily(body);
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(column(c, "barStart").first(), QString("0"));
        QCOMPARE(column(c, "barEnd").first(), QString("1"));
    }

    void forecastMovesOnAtLocalMidnight()
    {
        setNow("2026-12-26T23:59:30+08:00");
        WeatherConfig ticking = config();
        ticking.tickMs = 20;
        WeatherController c(ticking);
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(column(c, "date").first(), QString("12/27"));
        QSignalSpy changed(&c, &WeatherController::changed);
        QTest::qWait(60);
        QCOMPARE(changed.count(), 0);  // 没有变化时不打扰界面

        takeServerDown();  // 不靠新数据，用已有的数据重新筛选
        setNow("2026-12-27T00:00:10+08:00");
        QVERIFY(changed.wait(1000));
        QCOMPARE(c.dateText(), QString("12月27日 周日"));
        QCOMPARE(column(c, "date"), (QStringList { "12/28", "12/29", "12/30", "12/31", "1/1" }));
        QCOMPARE(c.sunset(), QString("17:49"));
    }

    void usesTheCitysOwnTimeZone()
    {
        // 番禺 12 月 27 日 07:30 时，朗伊尔城是 27 日 00:30；番禺 06:30 时，那里还是 26 日 23:30
        serve(replaced(currentWeather(), "validTime", "2026-12-26T23:15+01:00"));
        serveDaily(readData("daily-polar-night.json"));
        setNow("2026-12-27T06:30:00+08:00");
        WeatherController before(config());
        QTRY_COMPARE(before.status(), WeatherController::Ready);
        QCOMPARE(before.dateText(), QString("12月26日 周六"));
        QCOMPARE(column(before, "date").first(), QString("12/27"));

        setNow("2026-12-27T07:30:00+08:00");
        WeatherController after(config());
        QTRY_COMPARE(after.status(), WeatherController::Ready);
        QCOMPARE(after.dateText(), QString("12月27日 周日"));
        QCOMPARE(column(after, "date").first(), QString("12/28"));
    }

    void localDateDoesNotDependOnTheDeviceTimeZone()
    {
        // 设备是 UTC 时区时，番禺已经是 27 日。还没有数据、请求失败时也要对
        m_server->setRoute(kDailyPath, { 500, "" });
        setNow("2026-12-26T20:00:00+00:00");
        WeatherController c(config());
        QCOMPARE(c.dateText(), QString("12月27日 周日"));
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QCOMPARE(c.dateText(), QString("12月27日 周日"));
    }

    void followsUtcOffsetChangesBetweenDays()
    {
        // 27 日起改用夏令时（+09:00），实时天气还是 26 日取的（+08:00）
        QJsonObject body = dailyForecast();
        for (int i = 1; i < 7; ++i) {
            const QString date = QDate(2026, 12, 26).addDays(i).toString(Qt::ISODate);
            body = replaced(body, QStringLiteral("days.%1.forecastStartTime").arg(i), date + "T00:00+09:00");
        }
        serveDaily(body);
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        setNow("2026-12-28T00:30:00+09:00");
        QCOMPARE(c.dateText(), QString("12月28日 周一"));
        QCOMPARE(column(c, "date").first(), QString("12/29"));
    }

    void dayWithoutConditionKeepsItsTemperatures()
    {
        QJsonObject body = replaced(dailyForecast(), "days.0.daytime", QJsonValue());
        serveDaily(replaced(body, "days.1.nighttime", QJsonValue()));
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.high(), QString("14"));
        QCOMPARE(c.sunrise(), QString("07:05"));
        QCOMPARE(c.forecast().size(), 5);
        QCOMPARE(column(c, "nightText").first(), QString("--"));
        QCOMPARE(column(c, "nightIcon").first(), QString("999"));
    }

    void polarNightHasNoSunriseOrSunset()
    {
        serve(replaced(currentWeather(), "validTime", "2026-12-26T12:00+01:00"));
        serveDaily(readData("daily-polar-night.json"));
        setNow("2026-12-26T12:00:00+01:00");
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.sunrise(), QString("--"));
        QCOMPARE(c.sunset(), QString("--"));
        QCOMPARE(c.high(), QString("-4"));
        QCOMPARE(c.low(), QString("-15"));
        QCOMPARE(c.background(), WeatherController::Cloudy);  // 多云；按 6:00–18:00 算白天
        setNow("2026-12-26T18:00:00+01:00");
        QCOMPARE(c.background(), WeatherController::Night);
        setNow("2026-12-26T05:59:00+01:00");
        QCOMPARE(c.background(), WeatherController::Night);
    }

    void failsWhenForecastIsUnusable()
    {
        m_server->setRoute(kDailyPath, { 500, "" });
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QCOMPARE(c.message(), QString("天气服务暂时不可用"));
        serveDaily(QJsonObject { { "days", QJsonArray() } });
        c.retry();
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        serveDaily(dailyForecast());
        c.retry();
        QTRY_COMPARE(c.status(), WeatherController::Ready);
    }

    // ---- 昼夜和背景 ----

    void nightStartsAtSunsetAndEndsAtSunrise_data()
    {
        QTest::addColumn<QByteArray>("now");
        QTest::addColumn<bool>("night");
        QTest::newRow("日出前") << QByteArray("2026-12-26T07:04:59+08:00") << true;
        QTest::newRow("日出") << QByteArray("2026-12-26T07:05:00+08:00") << false;
        QTest::newRow("日落前") << QByteArray("2026-12-26T17:47:59+08:00") << false;
        QTest::newRow("日落") << QByteArray("2026-12-26T17:48:00+08:00") << true;
    }

    void nightStartsAtSunsetAndEndsAtSunrise()
    {
        QFETCH(QByteArray, now);
        QFETCH(bool, night);
        serve(replaced(currentWeather(), "condition.code", "100"));
        setNow(now);
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.background(), night ? WeatherController::Night : WeatherController::Clear);
        QCOMPARE(c.conditionIcon(), QString(night ? "150" : "100"));
    }

    void usesLocalSunTimesOfAForeignCity()
    {
        // 设备时间是 +08:00，城市是 +01:00，两者的日期和昼夜都不同
        serve(replaced(replaced(currentWeather(), "validTime", "2026-12-26T10:00+01:00"), "condition.code", "100"));
        QJsonObject body = readData("daily-polar-night.json");
        body = replaced(body, "days.0.astro.sunrise", "2026-12-26T10:30+01:00");
        body = replaced(body, "days.0.astro.sunset", "2026-12-26T14:00+01:00");
        serveDaily(body);
        setNow("2026-12-26T17:00:00+08:00");  // 当地 10:00
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.sunrise(), QString("10:30"));
        QCOMPARE(c.sunset(), QString("14:00"));
        QCOMPARE(c.background(), WeatherController::Night);
        setNow("2026-12-26T20:00:00+08:00");  // 当地 13:00
        QCOMPARE(c.background(), WeatherController::Clear);
        setNow("2026-12-26T21:00:00+08:00");  // 当地 14:00
        QCOMPARE(c.background(), WeatherController::Night);
    }

    void withoutSunTimesDayIsSixToSixLocalTime()
    {
        serve(replaced(replaced(currentWeather(), "validTime", "2026-12-26T05:00+01:00"), "condition.code", "100"));
        serveDaily(readData("daily-polar-night.json"));
        setNow("2026-12-26T12:00:00+08:00");  // 当地 5:00
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.background(), WeatherController::Night);
        setNow("2026-12-26T21:00:00+08:00");  // 当地 14:00
        QCOMPARE(c.background(), WeatherController::Clear);
    }

    void sunsetAfterMidnightKeepsTheDayBright()
    {
        // 极圈附近的夏天，和风把零点后的日落记在同一天，所以日落早于日出（南纬 65° 的真实数据）
        serve(replaced(currentWeather(), "condition.code", "100"));
        serveDaily(replaced(replaced(dailyForecast(), "days.0.astro.sunrise", "2026-12-26T02:09+08:00"),
                            "days.0.astro.sunset", "2026-12-26T00:25+08:00"));
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        const auto at = [&](const char *time) {
            setNow((QByteArray("2026-12-26T") + time + "+08:00").constData());
            return c.background();
        };
        QCOMPARE(at("00:10:00"), WeatherController::Clear);
        QCOMPARE(at("00:25:00"), WeatherController::Night);
        QCOMPARE(at("02:08:00"), WeatherController::Night);
        QCOMPARE(at("02:09:00"), WeatherController::Clear);
        QCOMPARE(at("23:50:00"), WeatherController::Clear);
    }

    void interfaceIsToldWhenTheSunSets()
    {
        setNow("2026-12-26T17:47:50+08:00");
        WeatherConfig ticking = config();
        ticking.tickMs = 20;
        WeatherController c(ticking);
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QSignalSpy changed(&c, &WeatherController::changed);
        setNow("2026-12-26T17:48:10+08:00");
        QVERIFY(changed.wait(1000));
        QCOMPARE(c.background(), WeatherController::Night);
    }

    void backgroundFollowsWeather_data()
    {
        QTest::addColumn<QString>("code");
        QTest::addColumn<WeatherController::Background>("day");
        QTest::addColumn<WeatherController::Background>("night");
        using W = WeatherController;
        const auto row = [](const char *code, W::Background day, W::Background night) { QTest::newRow(code) << QString(code) << day << night; };
        row("100", W::Clear, W::Night);
        row("102", W::Clear, W::Night);
        row("103", W::Clear, W::Night);
        row("900", W::Clear, W::Night);
        row("150", W::Clear, W::Night);  // 接口直接给夜间代码时，和对应的白天代码一样
        row("101", W::Cloudy, W::Night);
        row("104", W::Cloudy, W::Night);
        row("901", W::Cloudy, W::Night);
        row("999", W::Cloudy, W::Night);
        row("777", W::Cloudy, W::Night);  // 未知代码
        row("300", W::Rain, W::WetNight);
        row("399", W::Rain, W::WetNight);
        row("400", W::Snow, W::WetNight);
        row("499", W::Snow, W::WetNight);
        row("502", W::Haze, W::Night);
        row("515", W::Haze, W::Night);
    }

    void backgroundFollowsWeather()
    {
        QFETCH(QString, code);
        serve(replaced(currentWeather(), "condition.code", code));
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QTEST(c.background(), "day");
        setNow("2026-12-26T22:00:00+08:00");
        QTEST(c.background(), "night");
    }

    void nightColumnAlwaysUsesNightIcons()
    {
        QJsonObject body = dailyForecast();
        const char *const codes[] = { "100", "301", "407", "305", "150" };
        for (int i = 0; i < 5; ++i) {
            body = replaced(body, QStringLiteral("days.%1.daytime.condition.code").arg(i + 1), codes[i]);
            body = replaced(body, QStringLiteral("days.%1.nighttime.condition.code").arg(i + 1), codes[i]);
        }
        serveDaily(body);
        for (const char *now : { "2026-12-26T12:00:00+08:00", "2026-12-26T22:00:00+08:00" }) {
            setNow(now);
            WeatherController c(config());
            QTRY_COMPARE(c.status(), WeatherController::Ready);
            QCOMPARE(column(c, "dayIcon"), (QStringList { "100", "301", "407", "305", "100" }));
            QCOMPARE(column(c, "nightIcon"), (QStringList { "150", "351", "457", "305", "150" }));
        }
    }

    // ---- 模拟数据 ----

    void mockScenesCoverEveryBackground()
    {
        const QHash<QString, WeatherController::Background> scenes {
            { "sunny", WeatherController::Clear }, { "cloudy", WeatherController::Cloudy }, { "rain", WeatherController::Rain },
            { "snow", WeatherController::Snow }, { "haze", WeatherController::Haze }, { "night", WeatherController::Night },
            { "rain_night", WeatherController::WetNight }, { "snow_night", WeatherController::WetNight },
            { "long_text", WeatherController::Rain },
        };
        for (auto it = scenes.begin(); it != scenes.end(); ++it) {
            WeatherController c(WeatherConfig::forApp("/nowhere/apps/a", "/nowhere/data/a", QString(), it.key()));
            QTRY_COMPARE(c.status(), WeatherController::Ready);
            QCOMPARE(c.background(), it.value());
            QCOMPARE(c.forecast().size(), 5);
            QVERIFY(c.sunrise() != "--");
        }
        QVERIFY(m_server->requests().isEmpty());
    }

    // ---- 认证 ----

    void signsRequestsWithJwt()
    {
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        const auto jwt = verifiedJwt(0);
        const qint64 now = m_now.toSecsSinceEpoch();
        QCOMPARE(jwt.first, (QJsonObject { { "alg", "EdDSA" }, { "kid", kKid } }));
        QCOMPARE(jwt.second, (QJsonObject { { "sub", kSub }, { "iat", now - 30 }, { "exp", now - 30 + 900 } }));
    }

    void includesIssWhenConfigured()
    {
        writeCredentials(QByteArray("iss=") + kIss + "\n");
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(verifiedJwt(0).second["iss"].toString(), QString(kIss));
    }

    void renewsJwtBeforeItExpires()
    {
        m_server->setRoute(kCurrentPath, { 500, "" });
        WeatherController c(config());
        const auto retryAt = [&](int secs) {
            const int count = currentRequests().size();
            m_now = m_now.addSecs(secs);
            c.retry();
            QTRY_COMPARE(currentRequests().size(), count + 1);
            QTRY_COMPARE(c.status(), WeatherController::Failed);
        };
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        retryAt(5 * 60);
        retryAt(9 * 60);  // 共 14 分钟，离到期（签发后 14.5 分钟）不到 1 分钟
        const auto auth = [&](int i) { return currentRequests().at(i).headers.value("authorization"); };
        QCOMPARE(auth(1), auth(0));
        QVERIFY(auth(2) != auth(0));
        QCOMPARE(verifiedJwt(2).second["iat"].toVariant().toLongLong(), m_now.toSecsSinceEpoch() - 30);
        retryAt(-3600);  // 对时把时间往回拨：旧的 JWT 还没生效，也要重新签发
        QCOMPARE(verifiedJwt(3).second["iat"].toVariant().toLongLong(), m_now.toSecsSinceEpoch() - 30);
    }

    void doesNotFollowRedirects()
    {
        TestHttpServer other;
        other.setRoute(kCurrentPath, { 200, json(currentWeather()) });
        for (int status : { 301, 302, 307, 308 }) {
            m_server->setRoute(kCurrentPath, { status, "", -1, 0, { { "Location", other.url(kCurrentPath).toEncoded() } } });
            WeatherController c(config());
            QTRY_COMPARE(c.status(), WeatherController::Failed);
        }
        QVERIFY(other.requests().isEmpty());
    }

    void usesHttpsForTheHostInCredentials()
    {
        // 把假服务器当作代理：HTTPS 请求会先发 CONNECT，明文 HTTP 会直接发 GET
        const QUrl proxy = m_server->url(QString());
        QNetworkProxy::setApplicationProxy({ QNetworkProxy::HttpProxy, proxy.host(), quint16(proxy.port()) });
        WeatherConfig real = config();
        real.apiUrl = QUrl();
        WeatherController c(real);
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
        QVERIFY(!m_server->requests().isEmpty());
        for (const auto &request : m_server->requests()) {
            QCOMPARE(request.method, QByteArray("CONNECT"));
            QCOMPARE(request.headers.value("host").split(':').first(), QByteArray(kHost));
            QVERIFY(!request.headers.contains("authorization"));
        }
    }

    // ---- 应用环境 ----

    void usesSystemConfigAndAppDataDirectories()
    {
        const WeatherConfig c = WeatherConfig::forApp("/opt/phone/apps/com.xpang.weather", "/opt/phone/data/com.xpang.weather", QString());
        QCOMPARE(c.credentialsDir, QString("/opt/phone/config/weather"));
        QCOMPARE(c.dataDir, QString("/opt/phone/data/com.xpang.weather"));
        QVERIFY(c.apiUrl.isEmpty());
    }

    void fakeWeatherIsNotKeptWithRealWeather()
    {
        const QString data = m_tmp->filePath("data");
        const auto dataDir = [&](const char *server, const char *scene) { return WeatherConfig::forApp("/a/apps/b", data, server, scene).dataDir; };
        QVERIFY(dataDir("http://127.0.0.1:9123", "") != data);
        QVERIFY(dataDir("", "rain") != data);
    }

    void fakeServerNeverGetsTheRealKey()
    {
        QDir root(m_tmp->path());
        QVERIFY(root.mkpath("config/weather") && root.mkpath("data/app/test-credentials"));
        for (const char *name : { "ed25519-private.pem", "qweather.txt" })
            QVERIFY(QFile::rename(root.filePath(name), root.filePath(QStringLiteral("config/weather/") + name)));
        WeatherConfig fake = WeatherConfig::forApp(root.filePath("apps/app"), root.filePath("data/app"), m_server->url(QString()).toString());
        fake.now = [this] { return m_now; };
        fake.credentialsCheckMs = 20;
        WeatherController c(fake);
        QTRY_COMPARE(c.status(), WeatherController::MissingCredentials);
        QVERIFY(m_server->requests().isEmpty());

        // 放进测试凭据后才能用
        m_key = std::make_unique<TestKey>();
        writeCredentials();
        for (const char *name : { "ed25519-private.pem", "qweather.txt" })
            QVERIFY(QFile::rename(root.filePath(name), root.filePath(QStringLiteral("data/app/test-credentials/") + name)));
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(verifiedJwt(0).second["sub"].toString(), QString(kSub));
    }

    // ---- 凭据 ----

    void recoversWhenCredentialsAppear()
    {
        QVERIFY(QFile::remove(m_tmp->filePath("qweather.txt")));
        QVERIFY(QFile::remove(m_tmp->filePath("ed25519-private.pem")));
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::MissingCredentials);
        QCOMPARE(c.message(), QString("缺少和风凭据"));
        QVERIFY(!c.canRetry());
        QTest::qWait(60);
        QCOMPARE(c.status(), WeatherController::MissingCredentials);
        QVERIFY(m_server->requests().isEmpty());

        writeCredentials();
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QVERIFY(c.message().isEmpty());
    }

    void invalidCredentialsAreReportedWithoutRequest_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QByteArray>("content");
        QTest::newRow("没有 host") << "qweather.txt" << QByteArray("kid=a\nsub=b\n");
        QTest::newRow("host 带协议") << "qweather.txt" << QByteArray("kid=a\nsub=b\nhost=https://a.example.com\n");
        QTest::newRow("值带引号") << "qweather.txt" << QByteArray("kid=\"a\"\nsub=b\nhost=a.example.com\n");
        QTest::newRow("重复的字段") << "qweather.txt" << QByteArray("kid=a\nkid=c\nsub=b\nhost=a.example.com\n");
        QTest::newRow("私钥不是 PEM") << "ed25519-private.pem" << QByteArray("garbage");
    }

    void invalidCredentialsAreReportedWithoutRequest()
    {
        QFETCH(QString, file);
        QFETCH(QByteArray, content);
        write(file, content);
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::InvalidCredentials);
        QCOMPARE(c.message(), QString("和风凭据格式不对"));
        QVERIFY(m_server->requests().isEmpty());

        writeCredentials();
        QTRY_COMPARE(c.status(), WeatherController::Ready);
    }

    void acceptsCommentsAndWindowsLineEndingsInCredentials()
    {
        write("qweather.txt", QByteArray("\xEF\xBB\xBF# 凭据\r\n\r\nkid = ") + kKid + "\r\nsub=" + kSub + "\r\nhost=" + kHost + "\r\n");
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(verifiedJwt(0).first["kid"].toString(), QString(kKid));
    }

    // ---- 系统时间 ----

    void waitsForClockBeforeSendingRequests()
    {
        const QDateTime synced = m_now;
        m_now = QDateTime::fromString("2017-08-04T09:00:00+08:00", Qt::ISODate);
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::WaitingForClock);
        QCOMPARE(c.message(), QString("正在等待系统时间同步"));
        QCOMPARE(c.dateText(), QString());  // 这时的日期是错的，不能显示
        QVERIFY(!c.canRetry());
        QTest::qWait(60);
        QVERIFY(m_server->requests().isEmpty());

        m_now = synced;
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.dateText(), QString("12月26日 周六"));
    }

    // ---- 请求失败 ----

    void reportsFailureAndRecoversOnRetry_data()
    {
        QTest::addColumn<int>("httpStatus");
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<QString>("message");
        QTest::newRow("401") << 401 << QByteArray("{}") << "和风认证失败";
        QTest::newRow("403") << 403 << QByteArray("{}") << "和风额度或权限异常";
        QTest::newRow("429") << 429 << QByteArray("{}") << "请求过于频繁，请稍后再试";
        QTest::newRow("500") << 500 << QByteArray("oops") << "天气服务暂时不可用";
        QTest::newRow("不是 JSON") << 200 << QByteArray("<html>") << "天气服务暂时不可用";
        QTest::newRow("缺少温度") << 200 << QByteArray("{\"condition\":{\"text\":\"晴\",\"code\":\"100\"}}") << "天气服务暂时不可用";
    }

    void reportsFailureAndRecoversOnRetry()
    {
        QFETCH(int, httpStatus);
        QFETCH(QByteArray, body);
        QFETCH(QString, message);
        m_server->setRoute(kCurrentPath, { httpStatus, body });
        WeatherController c(config());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QCOMPARE(c.message(), message);
        QVERIFY(c.canRetry());
        QVERIFY(!c.hasWeather());
        QTest::qWait(60);
        QCOMPARE(currentRequests().size(), 1);  // 不会自己重试

        serve(currentWeather());
        c.retry();
        QCOMPARE(c.status(), WeatherController::Loading);
        QVERIFY(!c.canRetry());
        c.retry();  // 加载中再点没有作用
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(currentRequests().size(), 2);
    }

    void networkFailures()
    {
        WeatherConfig offline = config();
        offline.apiUrl = QUrl("http://127.0.0.1:1");  // 没有服务在监听
        WeatherController refused(offline);
        QTRY_COMPARE(refused.status(), WeatherController::Failed);
        QCOMPARE(refused.message(), QString("网络连接失败"));

        m_server->setRoute(kCurrentPath, { 200, json(currentWeather()), 20 });  // 传到一半断开
        WeatherController cut(config());
        QTRY_COMPARE(cut.status(), WeatherController::Failed);
        QCOMPARE(cut.message(), QString("网络连接失败"));

        m_server->setRoute(kCurrentPath, { 200, json(currentWeather()), -1, 2000 });
        WeatherConfig impatient = config();
        impatient.requestTimeoutMs = 100;
        WeatherController slow(impatient);
        QTRY_COMPARE_WITH_TIMEOUT(slow.status(), WeatherController::Failed, 1500);
        QCOMPARE(slow.message(), QString("网络连接失败"));
    }

    void timeoutCoversTheWholeRequest()
    {
        // 一直有数据但很慢的连接，也要在限定时间内结束
        QTcpServer trickle;
        QVERIFY(trickle.listen(QHostAddress::LocalHost));
        connect(&trickle, &QTcpServer::newConnection, &trickle, [&trickle] {
            QTcpSocket *s = trickle.nextPendingConnection();
            s->write("HTTP/1.1 200 X\r\nContent-Length: 1000\r\n\r\n");
            auto *timer = new QTimer(s);
            connect(timer, &QTimer::timeout, s, [s] { s->write(" "); });
            timer->start(20);
        });
        WeatherConfig slow = config();
        slow.apiUrl = QUrl(QStringLiteral("http://127.0.0.1:%1").arg(trickle.serverPort()));
        slow.requestTimeoutMs = 200;
        WeatherController c(slow);
        QTRY_COMPARE_WITH_TIMEOUT(c.status(), WeatherController::Failed, 1500);
        QCOMPARE(c.message(), QString("网络连接失败"));
    }

    void canBeDestroyedWhileLoading()
    {
        m_server->setRoute(kCurrentPath, { 200, json(currentWeather()), -1, 100 });
        {
            WeatherController c(config());
            QTRY_COMPARE(currentRequests().size(), 1);
        }
        QTest::qWait(150);
    }

    // ---- 缓存 ----

    void showsCacheAfterRestartWhileOffline()
    {
        fillCache();
        takeServerDown();
        WeatherController c(cachedConfig());
        QVERIFY(c.hasWeather());  // 打开就有，不用等请求
        QCOMPARE(c.status(), WeatherController::Loading);
        QCOMPARE(c.temperature(), QString("13"));
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QCOMPARE(c.message(), QString("网络连接失败"));
        QCOMPARE(c.temperature(), QString("13"));
        QCOMPARE(c.high(), QString("14"));
        QCOMPARE(column(c, "date").first(), QString("12/27"));
        QCOMPARE(c.attributions(), QStringList { "https://developer.qweather.com/attribution.html" });
    }

    void showsUpdateTimeWhenDataIsOld()
    {
        WeatherController c(cachedConfig());
        QCOMPARE(c.updatedText(), QString());  // 还没有数据
        QTRY_COMPARE(c.status(), WeatherController::Ready);  // 15:20 更新
        QCOMPARE(c.updatedText(), QString());
        takeServerDown();
        loadsAfter(60 * 60);
        QCOMPARE(c.updatedText(), QString());

        QSignalSpy changed(&c, &WeatherController::changed);
        loadsAfter(1);
        QVERIFY(changed.count() > 0);  // 界面会得到通知
        QCOMPARE(c.updatedText(), QString("更新于 15:20"));
        setNow("2026-12-27T00:10:00+08:00");
        QCOMPARE(c.updatedText(), QString("更新于 12月26日 15:20"));

        serve(currentWeather());
        c.retry();
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.updatedText(), QString());
    }

    void updateTimeIsLocalToTheCity()
    {
        serve(replaced(currentWeather(), "validTime", "2026-12-26T08:15+01:00"));
        serveDaily(readData("daily-polar-night.json"));
        fillCache();  // 番禺 15:20，当地 08:20
        takeServerDown();
        setNow("2026-12-26T18:00:00+08:00");
        WeatherController c(cachedConfig());
        QCOMPARE(c.updatedText(), QString("更新于 08:20"));
    }

    void showsCacheWithoutCredentials()
    {
        fillCache();
        QVERIFY(QFile::remove(m_tmp->filePath("qweather.txt")));
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::MissingCredentials);
        QCOMPARE(c.notice(), QString("缺少和风凭据"));
        QCOMPARE(c.temperature(), QString("13"));
        QCOMPARE(currentRequests().size(), 1);
        writeCredentials();
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(currentRequests().size(), 2);
    }

    void showsCacheWhileWaitingForClock()
    {
        fillCache();
        const QDateTime synced = m_now;
        setNow("2017-08-04T23:00:00+08:00");
        WeatherController c(cachedConfig());
        QCOMPARE(c.status(), WeatherController::WaitingForClock);
        QVERIFY(c.hasWeather());
        QCOMPARE(c.notice(), QString("正在等待系统时间同步"));
        // 不知道现在几点，所以按更新时的日期和昼夜显示，并说明更新时间
        QCOMPARE(c.dateText(), QString());
        QCOMPARE(c.updatedText(), QString("更新于 12月26日 15:20"));
        QCOMPARE(c.high(), QString("14"));
        QCOMPARE(c.background(), WeatherController::Cloudy);
        QCOMPARE(column(c, "date").first(), QString("12/27"));
        QTest::qWait(60);
        QCOMPARE(currentRequests().size(), 1);

        m_now = synced;
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.updatedText(), QString());
        QCOMPARE(currentRequests().size(), 2);
    }

    void rebuildsBrokenDatabase_data()
    {
        QTest::addColumn<int>("intact");  // 前面多少字节完好；-1：打不开（同名的目录）
        QTest::newRow("不是数据库") << 0;
        QTest::newRow("中间损坏") << 4096;  // 能打开，但读不出数据
        QTest::newRow("打不开") << -1;
    }

    void rebuildsBrokenDatabase()
    {
        QFETCH(int, intact);
        fillCache();
        const QDir data(m_tmp->filePath("data"));
        const QString path = data.filePath("weather.db");
        QByteArray broken;
        if (intact < 0) {
            QVERIFY(QFile::remove(path) && data.mkdir("weather.db"));
        } else {
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadWrite));
            broken = f.readAll();
            QVERIFY(broken.size() > intact);
            broken.replace(intact, broken.size() - intact, QByteArray(broken.size() - intact, 'x'));
            f.seek(0);
            f.write(broken);
        }

        {
            WeatherController c(cachedConfig());
            QVERIFY(!c.hasWeather());
            QTRY_COMPARE(c.status(), WeatherController::Ready);
        }
        const QString backup = data.filePath("weather.db.bak");
        QVERIFY(QFileInfo::exists(backup));
        if (!broken.isEmpty()) {
            QFile f(backup);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), broken);
        }

        // 重建后又能保存缓存
        takeServerDown();
        WeatherController c(cachedConfig());
        QCOMPARE(c.temperature(), QString("13"));
    }

    void keepsOnlyTheLatestBackup()
    {
        for (char content : { 'x', 'y' }) {
            fillCache();
            QFile f(m_tmp->filePath("data/weather.db"));
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write(QByteArray(5000, content));
        }
        fillCache();
        QFile backup(m_tmp->filePath("data/weather.db.bak"));
        QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(backup.read(1), QByteArray("y"));
        QCOMPARE(QDir(m_tmp->filePath("data")).entryList(QDir::Files).size(), 2);
    }

    void worksWithoutUsableDataDirectory()
    {
        write("data", "这里应该是目录");
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.temperature(), QString("13"));
    }

    // ---- 自动刷新 ----

    void refreshesEveryHalfHour()
    {
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(loadsAfter(29 * 60 + 59), 0);

        // 刷新期间一直显示旧数据
        QStringList shown;
        connect(&c, &WeatherController::changed, &c, [&] { shown << c.temperature(); });
        m_server->setRoute(kCurrentPath, { 200, json(replaced(currentWeather(), "temperature.value", 20)), -1, 50 });
        m_now = m_now.addSecs(1);
        QTRY_COMPARE(currentRequests().size(), 2);
        QCOMPARE(c.temperature(), QString("13"));
        QVERIFY(c.hasWeather());
        QTRY_COMPARE(c.temperature(), QString("20"));
        QCOMPARE(c.status(), WeatherController::Ready);
        shown.removeAll("13");
        shown.removeAll("20");
        QCOMPARE(shown, QStringList());

        QCOMPARE(loadsAfter(29 * 60), 0);
        QCOMPARE(loadsAfter(60), 1);
    }

    void refreshesAtLocalMidnight()
    {
        // 朗伊尔城的零点是番禺的 07:00
        serve(replaced(currentWeather(), "validTime", "2026-12-26T23:15+01:00"));
        serveDaily(readData("daily-polar-night.json"));
        setNow("2026-12-27T06:50:00+08:00");
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(loadsAfter(9 * 60 + 59), 0);
        QCOMPARE(loadsAfter(1), 1);
        QCOMPARE(loadsAfter(29 * 60), 0);
        QCOMPARE(loadsAfter(60), 1);
    }

    void refreshesAgainWhenMidnightPassesDuringARequest()
    {
        setNow("2026-12-26T23:59:59+08:00");
        m_server->setRoute(kCurrentPath, { 200, json(currentWeather()), -1, 50 });
        WeatherController c(cachedConfig());
        QTRY_COMPARE(currentRequests().size(), 1);
        setNow("2026-12-27T00:00:00+08:00");
        QTRY_COMPARE(currentRequests().size(), 2);
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QTest::qWait(100);
        QCOMPARE(currentRequests().size(), 2);
    }

    void cacheFromYesterdayIsFilteredByTodaysDate()
    {
        fillCache();
        takeServerDown();
        setNow("2026-12-27T08:00:00+08:00");
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QCOMPARE(c.dateText(), QString("12月27日 周日"));
        QCOMPARE(c.high(), QString("15"));
        QCOMPARE(column(c, "date"), (QStringList { "12/28", "12/29", "12/30", "12/31", "1/1" }));
    }

    // ---- 出错后自动重试 ----

    void retriesNetworkFailuresWithIncreasingDelays_data()
    {
        QTest::addColumn<bool>("cached");
        QTest::addColumn<int>("httpStatus");
        QTest::newRow("断网，有缓存") << true << 0;
        QTest::newRow("断网，没有缓存") << false << 0;
        QTest::newRow("服务器出错") << true << 500;
    }

    void retriesNetworkFailuresWithIncreasingDelays()
    {
        QFETCH(bool, cached);
        QFETCH(int, httpStatus);
        if (cached)
            fillCache();
        if (httpStatus == 0)
            takeServerDown();
        else
            m_server->setRoute(kCurrentPath, { httpStatus, "" });

        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QCOMPARE(c.hasWeather(), cached);
        QVERIFY(c.canRetry());
        for (int minutes : { 1, 2, 5, 30, 30 }) {
            QCOMPARE(loadsAfter(minutes * 60 - 1), 0);
            QCOMPARE(loadsAfter(1), 1);
            QTRY_COMPARE(c.status(), WeatherController::Failed);
            QCOMPARE(c.notice(), QString());
        }

        serve(replaced(currentWeather(), "temperature.value", 20));
        QCOMPARE(loadsAfter(30 * 60), 1);
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(c.temperature(), QString("20"));
        QVERIFY(c.message().isEmpty());

        // 恢复后再断网，重新从 1 分钟开始
        takeServerDown();
        QCOMPARE(loadsAfter(30 * 60), 1);
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QCOMPARE(loadsAfter(60), 1);
    }

    void messageStaysDuringAutomaticRetry()
    {
        takeServerDown();
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QStringList messages;
        connect(&c, &WeatherController::changed, &c, [&] { messages << c.message(); });
        QCOMPARE(loadsAfter(60), 1);
        messages.removeAll("网络连接失败");
        QCOMPARE(messages, QStringList());
    }

    void manualRetryDuringAutomaticRetryDoesNotSendTwice()
    {
        takeServerDown();
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        m_server->setRoute(kCurrentPath, { 200, json(currentWeather()), -1, 100 });
        m_now = m_now.addSecs(60);
        QTRY_COMPARE(currentRequests().size(), 2);
        QVERIFY(c.canRetry());
        c.retry();
        QCOMPARE(c.status(), WeatherController::Loading);
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(currentRequests().size(), 2);
    }

    void retriesWhenTheClockIsSetBack()
    {
        // 开机时系统时间错得靠后，请求失败；对时后不能等到那个错误的时间才重试
        const QDateTime synced = m_now;
        setNow("2028-01-01T00:00:00+08:00");
        takeServerDown();
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        serve(currentWeather());
        m_now = synced;
        QTRY_COMPARE(c.status(), WeatherController::Ready);
    }

    void manualRetryRestartsTheDelays()
    {
        takeServerDown();
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        for (int i = 0; i < 4; ++i) {
            c.retry();
            QTRY_COMPARE(c.status(), WeatherController::Failed);
        }
        QCOMPARE(loadsAfter(60), 1);
    }

    void loadsOnceWhenTheClockIsLostAndRestored()
    {
        WeatherConfig slow = cachedConfig();
        slow.clockCheckMs = 60;
        WeatherController c(slow);
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        const QDateTime synced = m_now;
        setNow("2017-08-04T09:00:00+08:00");
        QTRY_COMPARE(c.status(), WeatherController::WaitingForClock);
        m_server->setRoute(kCurrentPath, { 200, json(currentWeather()), -1, 150 });
        m_now = synced.addSecs(3600);
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QTest::qWait(200);
        QCOMPARE(currentRequests().size(), 2);
    }

    void authenticationFailuresOnlyRetryManually_data()
    {
        QTest::addColumn<int>("httpStatus");
        QTest::addColumn<QString>("message");
        QTest::newRow("401") << 401 << "和风认证失败";
        QTest::newRow("403") << 403 << "和风额度或权限异常";
    }

    void authenticationFailuresOnlyRetryManually()
    {
        QFETCH(int, httpStatus);
        QFETCH(QString, message);
        fillCache();
        // 两个请求出错的原因不同时，以认证失败为准
        takeServerDown();
        m_server->setRoute(kDailyPath, { httpStatus, "" });
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QCOMPARE(c.message(), message);
        QVERIFY(c.hasWeather());
        QCOMPARE(c.notice(), message);
        for (int hours : { 1, 24, 24 })  // 过零点也不请求
            QCOMPARE(loadsAfter(hours * 3600), 0);

        serve(currentWeather());
        serveDaily(dailyForecast());
        c.retry();
        QCOMPARE(c.notice(), QString());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(loadsAfter(30 * 60), 1);  // 恢复自动刷新
    }

    void waitsHalfAnHourWhenRateLimited()
    {
        fillCache();
        takeServerDown();
        m_server->setRoute(kDailyPath, { 429, "" });
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QCOMPARE(c.message(), QString("请求过于频繁，请稍后再试"));
        QCOMPARE(c.notice(), QString());
        QCOMPARE(loadsAfter(30 * 60 - 1), 0);
        QCOMPARE(loadsAfter(1), 1);
    }

    // ---- 密钥不得泄露 ----

    void secretsNeverAppearInLogsOrMessages()
    {
        static QByteArray log;
        log.clear();
        const auto previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &text) {
            log += text.toUtf8() + '\n';
        });
        writeCredentials(QByteArray("iss=") + kIss + "\n");
        QStringList messages;
        for (int status : { 200, 302, 401, 403, 429, 500 }) {
            m_server->setRoute(kCurrentPath, { status, status == 200 ? QByteArray("{}") : QByteArray(kHost) });
            WeatherController c(config());
            QTRY_COMPARE(c.status(), WeatherController::Failed);
            messages << c.message();
        }
        // 用凭据里的 host（.example.com 不存在，连接一定失败）
        WeatherConfig real = config();
        real.apiUrl = QUrl();
        WeatherController c(real);
        QTRY_COMPARE_WITH_TIMEOUT(c.status(), WeatherController::Failed, 11000);
        messages << c.message();
        qInstallMessageHandler(previous);

        const QByteArray output = log + messages.join('\n').toUtf8();
        QVERIFY(log.contains("401") && log.contains(kCurrentPath));
        const QByteArray token = m_server->requests().first().headers.value("authorization").mid(int(qstrlen("Bearer ")));
        QVERIFY(!token.isEmpty());
        for (const QByteArray &secret : { QByteArray(kKid), QByteArray(kSub), QByteArray(kIss), QByteArray(kHost), token,
                                          token.split('.').last(), m_key->pem().split('\n').at(1) })
            QVERIFY(!output.contains(secret));
    }
};

QTEST_GUILESS_MAIN(TestWeather)
#include "tst_weather.moc"
