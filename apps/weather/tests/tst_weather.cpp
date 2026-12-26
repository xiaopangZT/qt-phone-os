#include "testhttpserver.h"
#include "weathercontroller.h"

#include <QAbstractItemModel>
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
static const City kBeijing { "101010100", "北京", "Beijing", "北京", "北京市", "中国", 39.90, 116.41 };
static const City kShanghai { "101020100", "上海", "Shanghai", "上海", "上海市", "中国", 31.23, 121.47 };
static const char *const kSearchPath = "/geo/v2/city/lookup";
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
    QList<TestHttpServer::Request> currentRequests() const { return requestsTo(kCurrentPath); }
    QList<TestHttpServer::Request> requestsTo(const QString &path) const
    {
        QList<TestHttpServer::Request> list;
        for (const auto &request : m_server->requests()) {
            if (request.path == path)
                list.append(request);
        }
        return list;
    }

    // 除番禺外，请求实时天气的路径
    QStringList listRequests() const
    {
        QStringList paths;
        for (const auto &request : m_server->requests()) {
            if (request.path.startsWith("/weather/v1/current/") && request.path != kCurrentPath)
                paths << request.path;
        }
        return paths;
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

    // 城市的天气，温度可以指定
    static QString cityPath(const char *kind, const City &city)
    {
        return QStringLiteral("/weather/v1/%1/%2/%3").arg(kind).arg(city.latitude, 0, 'f', 2).arg(city.longitude, 0, 'f', 2);
    }
    void serveCity(const City &city, double temperature, int delayMs = 0)
    {
        m_server->setRoute(cityPath("current", city),
                           { 200, json(replaced(currentWeather(), "temperature.value", temperature)), -1, delayMs });
        m_server->setRoute(cityPath("daily", city), { 200, json(dailyForecast()), -1, delayMs });
    }
    // 城市列表里一列的内容
    static QStringList rows(const WeatherController &c, const QByteArray &role)
    {
        const QAbstractItemModel *model = c.cities();
        QStringList values;
        for (int i = 0; i < model->rowCount(); ++i)
            values << model->index(i, 0).data(model->roleNames().key(role)).toString();
        return values;
    }

    // 城市搜索：每个关键字的响应；没有列出的返回 400，和真实接口一样。查英文名时 location 是城市 id
    void serveSearch(const QHash<QString, TestHttpServer::Route> &results)
    {
        m_server->setHandler(kSearchPath, [results](const TestHttpServer::Request &request) {
            const QString text = request.query.queryItemValue("location", QUrl::FullyDecoded);
            return results.value(text, { 400, "{\"error\":{}}" });
        });
    }
    QStringList searches() const
    {
        QStringList texts;
        for (const auto &request : requestsTo(kSearchPath)) {
            if (request.query.queryItemValue("lang") == "zh")
                texts << request.query.queryItemValue("location", QUrl::FullyDecoded);
        }
        return texts;
    }
    WeatherConfig searchConfig()
    {
        WeatherConfig c = cachedConfig();
        c.searchDelayMs = 40;
        return c;
    }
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

    // ---- 城市列表和历史 ----

    void listsHotCitiesOnFirstStart()
    {
        WeatherController c(cachedConfig());
        QCOMPARE(c.cityName(), QString("广州番禺"));
        QCOMPARE(rows(c, "name"), (QStringList { "北京", "上海", "广州", "深圳", "杭州", "成都", "重庆", "武汉", "西安", "南京" }));
        QCOMPARE(rows(c, "section").count("热门城市"), 10);
        QCOMPARE(rows(c, "region").mid(0, 3), (QStringList { "北京市", "上海市", "广东省" }));
        QCOMPARE(rows(c, "current").count("false"), 10);  // 番禺不在列表里
        QCOMPARE(rows(c, "removable").count("false"), 10);
    }

    void showsAndRemembersSelectedCity()
    {
        serveCity(kBeijing, -6);
        {
            WeatherController c(cachedConfig());
            QTRY_COMPARE(c.status(), WeatherController::Ready);
            c.selectCity(kBeijing.id);
            QTRY_COMPARE(c.cityName(), QString("北京"));
            QCOMPARE(c.status(), WeatherController::Ready);
            QCOMPARE(c.temperature(), QString("-6"));
            QCOMPARE(rows(c, "name").first(), QString("北京"));
            QCOMPARE(rows(c, "current"), QStringList({ "true" }) + QVector<QString>(9, "false").toList());
        }
        WeatherController c(cachedConfig());
        QCOMPARE(c.cityName(), QString("北京"));
        QCOMPARE(c.temperature(), QString("-6"));  // 缓存也是这个城市的
        QCOMPARE(rows(c, "current").first(), QString("true"));
        const int before = m_server->requests().size();
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QVERIFY(m_server->requests().size() > before);
        QCOMPARE(currentRequests().size(), 1);  // 没有再请求番禺
    }

    void historyIsMostRecentFirstWithoutDuplicates()
    {
        // 时钟不走，相当于在同一毫秒里连选
        const QStringList expected { "上海", "南京", "北京", "广州", "深圳", "杭州", "成都", "重庆", "武汉", "西安" };
        {
            WeatherController c(cachedConfig());
            for (const char *id : { "101010100", "101020100", "101190101", "101020100" })
                c.selectCity(id);
            QCOMPARE(rows(c, "name"), expected);
            QCOMPARE(rows(c, "section").mid(0, 4), (QStringList { "历史城市", "历史城市", "历史城市", "热门城市" }));
            QCOMPARE(rows(c, "removable").mid(0, 4), (QStringList { "true", "true", "true", "false" }));

            m_now = m_now.addDays(-1);  // 对时把时钟往回拨，新选的仍在最前
            c.selectCity("101280101");
            QCOMPARE(rows(c, "name").first(), QString("广州"));
            c.removeCity("101280101");
        }
        WeatherController c(cachedConfig());
        QCOMPARE(rows(c, "name"), expected);
    }

    void keepsTwentyCitiesInHistory()
    {
        WeatherConfig many = cachedConfig();
        many.popularCities.clear();
        for (int i = 1; i <= 21; ++i) {
            City city = kBeijing;
            city.id = city.name = QString::number(i);
            many.popularCities.append(city);
        }
        const auto history = [](const WeatherController &c) {
            const QStringList sections = rows(c, "section");
            return rows(c, "name").mid(0, sections.count("历史城市"));
        };
        QStringList expected;
        {
            WeatherController c(many);
            for (int i = 1; i <= 21; ++i) {
                c.selectCity(QString::number(i));
                expected.prepend(QString::number(i));
            }
            expected.removeLast();
            QCOMPARE(history(c), expected);
            QCOMPARE(rows(c, "name").last(), QString("1"));  // 挤出去的回到热门城市
        }
        WeatherController c(many);
        QCOMPARE(history(c), expected);
    }

    void removesCityFromHistory()
    {
        serveCity(kBeijing, -6);
        WeatherController c(cachedConfig());
        c.selectCity("101020100");
        c.selectCity(kBeijing.id);
        QTRY_COMPARE(c.cityName(), QString("北京"));

        c.removeCity(kBeijing.id);  // 正在显示的城市
        QCOMPARE(c.cityName(), QString("北京"));
        QCOMPARE(c.temperature(), QString("-6"));
        QCOMPARE(rows(c, "name").mid(0, 3), (QStringList { "上海", "北京", "广州" }));  // 回到热门城市
        QCOMPARE(rows(c, "section").at(1), QString("热门城市"));
        QCOMPARE(rows(c, "current").at(1), QString("true"));

        c.removeCity("101280101");  // 热门城市删不掉
        QCOMPARE(rows(c, "name").size(), 10);

        WeatherController restarted(cachedConfig());
        QCOMPARE(restarted.cityName(), QString("北京"));
        QCOMPARE(rows(restarted, "section").count("历史城市"), 1);
    }

    void unusableSettingsFallBackToDefaultCity()
    {
        QVERIFY(QDir(m_tmp->path()).mkdir("data"));
        write("data/settings.ini", "[city]\nid=1\nname=x\nlatitude=abc\n");
        WeatherController c(cachedConfig());
        QCOMPARE(c.cityName(), QString("广州番禺"));
        QTRY_COMPARE(c.status(), WeatherController::Ready);
    }

    void citiesCanBeSelectedWithoutUsableDataDirectory()
    {
        write("data", "这里应该是目录");
        serveCity(kBeijing, -6);
        WeatherController c(cachedConfig());
        c.selectCity(kBeijing.id);
        QTRY_COMPARE(c.temperature(), QString("-6"));
        QCOMPARE(rows(c, "section").first(), QString("历史城市"));
    }

    // ---- 切换城市 ----

    void keepsOldCityUntilNewWeatherArrives()
    {
        serveCity(kBeijing, -6, 100);
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QVERIFY(!c.switching());

        c.selectCity(kBeijing.id);
        QVERIFY(c.switching());  // 界面据此淡出
        QCOMPARE(rows(c, "current").first(), QString("true"));
        // 城市名和天气始终是同一个城市的
        QStringList shown;
        connect(&c, &WeatherController::changed, &c, [&] { shown << c.cityName() + c.temperature(); });
        QTRY_VERIFY(!c.switching());
        QCOMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(shown.last(), QString("北京-6"));
        shown.removeAll("北京-6");
        shown.removeAll("广州番禺13");
        QCOMPARE(shown, QStringList());
    }

    void slowSwitchFallsBackToCacheOrLoading()
    {
        serveCity(kBeijing, -6);
        fillCache();
        WeatherConfig impatient = cachedConfig();
        impatient.switchWaitMs = 50;
        {
            WeatherController c(impatient);
            c.selectCity(kBeijing.id);
            QTRY_COMPARE(c.temperature(), QString("-6"));
        }
        serveCity(kBeijing, -7, 300);
        serveCity(kShanghai, 8, 300);
        m_server->setRoute(kCurrentPath, { 200, json(currentWeather()), -1, 300 });
        WeatherController c(impatient);
        c.selectCity(kShanghai.id);  // 没有缓存
        QCOMPARE(c.cityName(), QString("北京"));
        QTRY_VERIFY_WITH_TIMEOUT(!c.switching(), 200);
        QCOMPARE(c.cityName(), QString("上海"));
        QCOMPARE(c.status(), WeatherController::Loading);
        QVERIFY(!c.hasWeather());
        QVERIFY(c.forecast().isEmpty());

        c.selectCity(kBeijing.id);  // 有缓存
        QTRY_VERIFY_WITH_TIMEOUT(!c.switching(), 200);
        QCOMPARE(c.cityName(), QString("北京"));
        QCOMPARE(c.temperature(), QString("-6"));
        QTRY_COMPARE(c.temperature(), QString("-7"));
        QCOMPARE(c.status(), WeatherController::Ready);
    }

    void lastSelectedCityWins()
    {
        serveCity(kBeijing, -6, 150);
        serveCity(kShanghai, 8, 20);
        WeatherController c(cachedConfig());  // 番禺的响应也会晚到
        QStringList names;
        connect(&c, &WeatherController::changed, &c, [&] { names << c.cityName(); });
        c.selectCity(kBeijing.id);
        QTRY_VERIFY(m_server->unfinishedRequests() > 0);
        c.selectCity(kShanghai.id);
        QTRY_COMPARE(c.temperature(), QString("8"));
        QTest::qWait(250);
        QCOMPARE(c.cityName(), QString("上海"));
        QCOMPARE(c.temperature(), QString("8"));
        QVERIFY(!names.contains("北京"));

        // 丢弃的响应也没有存成别的城市的缓存
        WeatherController restarted(cachedConfig());
        QCOMPARE(restarted.temperature(), QString("8"));
    }

    void switchingBackShowsTheOldCityAtOnce()
    {
        serveCity(kShanghai, 8);
        serveCity(kBeijing, -6, 200);
        WeatherController c(cachedConfig());
        c.selectCity(kShanghai.id);
        QTRY_COMPARE(c.temperature(), QString("8"));
        c.selectCity(kBeijing.id);
        c.selectCity(kShanghai.id);
        QVERIFY(!c.switching());
        QCOMPARE(c.temperature(), QString("8"));
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QTest::qWait(250);
        QCOMPARE(c.cityName(), QString("上海"));
    }

    void failedSwitchShowsNewCityWithReason()
    {
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        m_server->setRoute(cityPath("current", kBeijing), { 401, "" });
        m_server->setRoute(cityPath("daily", kBeijing), { 401, "" });
        c.selectCity(kBeijing.id);
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QVERIFY(!c.switching());
        QCOMPARE(c.cityName(), QString("北京"));
        QVERIFY(!c.hasWeather());
        QCOMPARE(c.message(), QString("和风认证失败"));

        // 换一个城市后，没有遗留的错误
        serveCity(kShanghai, 8);
        c.selectCity(kShanghai.id);
        QTRY_COMPARE(c.temperature(), QString("8"));
        QCOMPARE(c.message(), QString());
        const auto requests = [&] { return requestsTo(cityPath("current", kShanghai)).size(); };
        const int before = requests();
        m_now = m_now.addSecs(30 * 60);
        QTRY_COMPARE(requests(), before + 1);  // 恢复自动刷新
    }

    void switchingWhileWaitingForClockShowsCache()
    {
        serveCity(kBeijing, -6);
        serveCity(kShanghai, 8);
        WeatherController c(cachedConfig());
        for (const City &city : { kBeijing, kShanghai }) {
            c.selectCity(city.id);
            QTRY_COMPARE(c.cityName(), city.name);
        }
        setNow("2017-08-04T23:00:00+08:00");
        c.selectCity(kBeijing.id);
        QCOMPARE(c.status(), WeatherController::WaitingForClock);
        QVERIFY(!c.switching());
        QCOMPARE(c.temperature(), QString("-6"));
    }

    void responseForOldCityIsDroppedEvenIfNothingNewIsRequested()
    {
        m_server->setRoute(kCurrentPath, { 200, json(currentWeather()), -1, 80 });
        WeatherController c(cachedConfig());
        QTRY_COMPARE(currentRequests().size(), 1);
        setNow("2017-08-04T23:00:00+08:00");
        c.selectCity(kBeijing.id);
        QTest::qWait(150);
        QCOMPARE(c.cityName(), QString("北京"));
        QVERIFY(!c.hasWeather());
    }

    // ---- 列表温度 ----

    void fetchesTemperaturesOfVisibleRowsOnly()
    {
        serveCity(kBeijing, -6);
        serveCity(kShanghai, 8);
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QTest::qWait(50);
        QCOMPARE(listRequests(), QStringList());  // 面板没打开
        QCOMPARE(rows(c, "temperature").count("--"), 10);

        c.setVisibleRows(0, 1);
        QTRY_COMPARE(rows(c, "temperature").mid(0, 3), (QStringList { "-6", "8", "--" }));
        QCOMPARE(rows(c, "icon").mid(0, 3), (QStringList { "101", "101", "" }));
        QCOMPARE(listRequests().size(), 2);
        QCOMPARE(m_server->requests().size(), 4);  // 列表不请求每日预报
        QCOMPARE(c.listAttributions(), QStringList { "https://developer.qweather.com/attribution.html" });
    }

    void fetchesAtMostFourTemperaturesAtOnce()
    {
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        m_server->setFallback({ 200, json(currentWeather()), -1, 100 });
        c.setVisibleRows(0, 9);
        int most = 0;
        QTRY_VERIFY((most = qMax(most, m_server->unfinishedRequests()), rows(c, "temperature").count("13") == 10));
        QCOMPARE(most, 4);
        QCOMPARE(listRequests().size(), 10);
    }

    void scrolledAwayRowsAreNotFetched()
    {
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        m_server->setFallback({ 200, json(currentWeather()), -1, 50 });
        c.setVisibleRows(0, 5);
        QTRY_COMPARE(listRequests().size(), 4);
        c.setVisibleRows(-1, -1);  // 面板关了，排队的不再请求，发出去的照常用
        QTRY_COMPARE(rows(c, "temperature").count("13"), 4);
        QTest::qWait(100);
        QCOMPARE(listRequests().size(), 4);
    }

    void temperaturesAreCachedForHalfAnHour()
    {
        serveCity(kBeijing, -6);
        {
            WeatherController c(cachedConfig());
            c.setVisibleRows(0, 0);
            QTRY_COMPARE(rows(c, "temperature").first(), QString("-6"));
            serveCity(kBeijing, -7);
            m_now = m_now.addSecs(29 * 60);
            c.setVisibleRows(-1, -1);
            c.setVisibleRows(0, 0);
            QTest::qWait(50);
            QCOMPARE(listRequests().size(), 1);
        }
        // 重启后也还能用，过期后一直开着面板也会更新，更新前显示旧的
        WeatherController c(cachedConfig());
        c.setVisibleRows(0, 0);
        QCOMPARE(rows(c, "temperature").first(), QString("-6"));
        QTest::qWait(50);
        QCOMPARE(listRequests().size(), 1);
        m_now = m_now.addSecs(60);
        QTRY_COMPARE(rows(c, "temperature").first(), QString("-7"));
        QCOMPARE(listRequests().size(), 2);
    }

    void failedTemperatureDoesNotAffectOthers()
    {
        serveCity(kShanghai, 8);  // 北京返回 404
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        c.setVisibleRows(0, 1);
        QTRY_COMPARE(rows(c, "temperature").mid(0, 2), (QStringList { "--", "8" }));
        QCOMPARE(c.status(), WeatherController::Ready);
        QTest::qWait(50);
        QCOMPARE(listRequests().size(), 2);  // 不会马上反复请求

        serveCity(kBeijing, -6);
        m_now = m_now.addSecs(60);
        QTRY_COMPARE(rows(c, "temperature").first(), QString("-6"));
        QCOMPARE(listRequests().size(), 3);
    }

    void failedTemperaturesRetryWithIncreasingDelays()
    {
        WeatherController c(cachedConfig());  // 列表里的城市都返回 404
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        c.setVisibleRows(0, 0);
        QTRY_COMPARE(listRequests().size(), 1);
        const auto requestsAfter = [&](int secs) {
            const int before = listRequests().size();
            loadsAfter(secs);
            return listRequests().size() - before;
        };
        QTest::qWait(30);
        for (int minutes : { 1, 2, 5, 30, 30 }) {
            QCOMPARE(requestsAfter(minutes * 60 - 1), 0);
            QCOMPARE(requestsAfter(1), 1);
        }
        // 重新打开面板时，重新从 1 分钟开始
        c.setVisibleRows(-1, -1);
        QCOMPARE(requestsAfter(60), 0);
        c.setVisibleRows(0, 0);
        QTRY_COMPARE(listRequests().size(), 7);
    }

    void closedPanelFetchesNothingAfterTheClockRecovers()
    {
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        c.setVisibleRows(0, 0);
        QTRY_COMPARE(listRequests().size(), 1);
        const QDateTime synced = m_now;
        setNow("2017-08-04T23:00:00+08:00");
        QTest::qWait(30);
        c.setVisibleRows(-1, -1);
        m_now = synced.addSecs(3600);
        QTRY_COMPARE(currentRequests().size(), 2);
        QTest::qWait(60);
        QCOMPARE(listRequests().size(), 1);
    }

    void oldTemperaturesAreNotShown()
    {
        serveCity(kBeijing, -6);
        WeatherController c(cachedConfig());
        c.setVisibleRows(0, 0);
        QTRY_COMPARE(rows(c, "temperature").first(), QString("-6"));
        m_server->setRoute(cityPath("current", kBeijing), { 500, "" });
        m_now = m_now.addSecs(60 * 60);
        QTest::qWait(60);
        QCOMPARE(rows(c, "temperature").first(), QString("-6"));
        m_now = m_now.addSecs(1);  // 列表里不写更新时间，所以超过 1 小时就不显示了
        QTRY_COMPARE(rows(c, "temperature").first(), QString("--"));
    }

    void temperaturesStopAfterAuthenticationFailure()
    {
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        m_server->setFallback({ 401, "" });
        c.setVisibleRows(0, 9);
        QTRY_COMPARE(listRequests().size(), 4);  // 同时发出去的 4 个
        for (int i = 0; i < 5; ++i) {
            m_now = m_now.addSecs(5 * 60);
            QTest::qWait(30);
        }
        QCOMPARE(listRequests().size(), 4);
    }

    void noTemperatureRequestsWhenCurrentCityFailedAuthentication()
    {
        m_server->setRoute(kCurrentPath, { 403, "" });
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        m_server->setFallback({ 200, json(currentWeather()) });
        c.setVisibleRows(0, 9);
        QTest::qWait(60);
        QCOMPARE(listRequests(), QStringList());

        serve(currentWeather());
        c.retry();
        QTRY_COMPARE(rows(c, "temperature").count("13"), 10);
    }

    void temperaturesWaitHalfAnHourWhenRateLimited()
    {
        WeatherController c(cachedConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        m_server->setRoute(cityPath("current", kBeijing), { 429, "" });
        m_server->setFallback({ 200, json(currentWeather()) });
        c.setVisibleRows(0, 0);
        QTRY_COMPARE(listRequests().size(), 1);
        QTRY_COMPARE(m_server->unfinishedRequests(), 0);
        QTest::qWait(30);
        c.setVisibleRows(0, 3);
        m_now = m_now.addSecs(29 * 60);
        c.selectCity(kShanghai.id);  // 主界面请求成功，也不提前解除
        QTRY_COMPARE(c.cityName(), QString("上海"));
        QTest::qWait(60);
        QCOMPARE(listRequests().size(), 2);
        m_now = m_now.addSecs(60);
        QTRY_COMPARE(rows(c, "temperature").mid(0, 4), (QStringList { "13", "--", "13", "13" }));
    }

    void currentCityRowSharesTheMainWeather()
    {
        serveCity(kBeijing, -6);
        WeatherController c(cachedConfig());
        c.selectCity(kBeijing.id);
        QTRY_COMPARE(c.temperature(), QString("-6"));
        QCOMPARE(rows(c, "temperature").first(), QString("-6"));
        const int before = listRequests().size();
        c.setVisibleRows(0, 0);
        QTest::qWait(50);
        QCOMPARE(listRequests().size(), before);
    }

    void listTemperatureIsNotEnoughToShowACity()
    {
        serveCity(kBeijing, -6);
        WeatherController c(cachedConfig());
        c.setVisibleRows(0, 0);
        QTRY_COMPARE(rows(c, "temperature").first(), QString("-6"));
        m_server->setRoute(cityPath("current", kBeijing), { 500, "" });
        c.selectCity(kBeijing.id);
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QVERIFY(!c.hasWeather());  // 没有预报
    }

    void listIconsFollowLocalDayAndNight()
    {
        QVector<City> cities { kBeijing, kShanghai };
        cities[1].utcOffsetSecs = 0;
        serveCity(kBeijing, -6);
        m_server->setRoute(cityPath("current", kShanghai),
                           { 200, json(replaced(currentWeather(), "validTime", "2026-12-26T09:15+00:00")) });
        setNow("2026-12-26T17:59:00+08:00");  // 伦敦时间 09:59
        WeatherConfig two = cachedConfig();
        two.popularCities = cities;
        WeatherController c(two);
        c.setVisibleRows(0, 1);
        QTRY_COMPARE(rows(c, "icon"), (QStringList { "101", "101" }));
        setNow("2026-12-26T18:00:00+08:00");
        QTRY_COMPARE(rows(c, "icon"), (QStringList { "151", "101" }));

        // 打开过的城市有日出日落（17:48），按它判断
        setNow("2026-12-26T17:50:00+08:00");
        c.selectCity(kBeijing.id);
        QTRY_COMPARE(c.cityName(), QString("北京"));
        QCOMPARE(rows(c, "icon").first(), QString("151"));
    }

    // ---- 筛选城市 ----

    void filtersCitiesWhileTyping_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("names");
        QTest::newRow("中文") << "广" << QStringList { "广州" };
        QTest::newRow("中文在中间") << "京" << QStringList { "北京", "南京" };
        QTest::newRow("全拼开头") << "sh" << QStringList { "上海", "深圳" };
        QTest::newRow("不区分大小写") << "GuangZ" << QStringList { "广州" };
        QTest::newRow("首字母") << "gz" << QStringList { "广州" };
        QTest::newRow("首字母大写") << "CQ" << QStringList { "重庆" };
        QTest::newRow("忽略撇号") << "xian" << QStringList { "西安" };
        QTest::newRow("带撇号") << "Xi'an" << QStringList { "西安" };
        QTest::newRow("拼音之间有空格") << " bei jing " << QStringList { "北京" };
        QTest::newRow("只匹配开头") << "jing" << QStringList();
        QTest::newRow("只有标点") << "'" << QStringList();
    }

    void filtersCitiesWhileTyping()
    {
        QFETCH(QString, text);
        QFETCH(QStringList, names);
        WeatherController c(cachedConfig());
        c.setSearchText(text);
        QCOMPARE(rows(c, "name"), names);  // 立即筛选，不等网络
        c.setSearchText("");
        QCOMPARE(rows(c, "name").size(), 10);
    }

    void filtersHistoryTheSameWay()
    {
        WeatherController c(cachedConfig());
        c.selectCity(kShanghai.id);
        c.setSearchText("sh");
        QCOMPARE(rows(c, "name"), (QStringList { "上海", "深圳" }));
        QCOMPARE(rows(c, "section"), (QStringList { "历史城市", "热门城市" }));
        c.setSearchText("SH");
        c.removeCity(kShanghai.id);  // 筛选时也能删除
        QCOMPARE(rows(c, "section"), (QStringList { "热门城市", "热门城市" }));
    }

    // ---- 联网搜索 ----

    void searchesOnlineAfterAPause()
    {
        serveSearch({ { "bei", { 200, json(readData("cities-bei.json")) } } });
        WeatherController c(searchConfig());
        for (const char *text : { "b", "be", "bei" })
            c.setSearchText(text);
        QCOMPARE(rows(c, "name"), QStringList { "北京" });
        QCOMPARE(c.searchMessage(), QString("正在搜索…"));
        QTRY_VERIFY(rows(c, "name").size() > 1);
        QCOMPARE(searches(), QStringList { "bei" });
        const auto request = requestsTo(kSearchPath).first();
        QCOMPARE(request.query.queryItemValue("number"), QString("20"));
        QVERIFY(request.headers.value("authorization").startsWith("Bearer "));

        // 北京已经在热门城市里，不重复；国内城市排在国外的前面，其他顺序不变
        QCOMPARE(rows(c, "name").mid(0, 6), (QStringList { "北京", "北安", "北屯", "北海", "Reith bei Seefeld", "Weinzierl bei Krems" }));
        QCOMPARE(rows(c, "name").size(), 20);
        QCOMPARE(rows(c, "name").count("北京"), 1);
        QCOMPARE(rows(c, "section").mid(0, 2), (QStringList { "热门城市", "搜索结果" }));
        QCOMPARE(rows(c, "region").mid(1, 2), (QStringList { "黑龙江省 黑河", "新疆维吾尔自治区" }));
        QCOMPARE(rows(c, "region").at(4), QString("奥地利 蒂罗尔州"));
        QCOMPARE(rows(c, "removable").at(1), QString("false"));
        QCOMPARE(c.searchMessage(), QString());

        c.setSearchText("");
        QCOMPARE(rows(c, "name").size(), 10);
        QCOMPARE(rows(c, "section").count("热门城市"), 10);
    }

    void shortTextIsNotSearchedOnline_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("searched");
        QTest::newRow("一个字母") << "b" << false;
        QTest::newRow("一个字母和空格") << " b " << false;
        QTest::newRow("一个字母和标点") << "b'" << false;
        QTest::newRow("数字") << "123" << false;
        QTest::newRow("空格") << "   " << false;
        QTest::newRow("两个字母") << "be" << true;
        QTest::newRow("一个汉字") << "北" << true;
    }

    void shortTextIsNotSearchedOnline()
    {
        QFETCH(QString, text);
        QFETCH(bool, searched);
        WeatherController c(searchConfig());
        c.setSearchText(text);
        // 磁盘慢时保存缓存会占住主线程，所以先等到请求发出，再确认没有多发
        if (searched)
            QTRY_COMPARE(searches().size(), 1);
        QTest::qWait(100);
        QCOMPARE(searches().size(), searched ? 1 : 0);
    }

    void resultsOfOldTextAreDropped()
    {
        serveSearch({ { "bei", { 200, json(readData("cities-bei.json")), -1, 100 } },
                      { "london", { 200, json(readData("cities-london.json")) } } });
        WeatherController c(searchConfig());
        c.setSearchText("bei");
        QTRY_COMPARE(searches().size(), 1);
        c.setSearchText("london");
        QTRY_COMPARE(rows(c, "name").size(), 3);
        QTest::qWait(150);
        QVERIFY(!rows(c, "name").contains("北安"));

        // 已经显示的结果，输入一变也马上消失
        c.setSearchText("londo");
        QCOMPARE(rows(c, "name"), QStringList());
        c.setSearchText("");
        QTest::qWait(100);
        QCOMPARE(rows(c, "name").size(), 10);
    }

    void samePlaceIsListedOnce()
    {
        serveSearch({ { "london", { 200, json(readData("cities-london.json")) } } });
        WeatherController c(searchConfig());
        c.setSearchText("london");
        QTRY_COMPARE(rows(c, "name"), (QStringList { "伦敦", "London", "London" }));
        QCOMPARE(rows(c, "region"), (QStringList { "英国 英格兰", "美国 阿肯色州 Pope County", "美国 Kentucky 劳雷尔县" }));
    }

    void explainsWhenNothingIsFound()
    {
        serveSearch({ { "empty", { 200, "{\"code\":\"200\",\"location\":[]}" } } });
        WeatherController c(searchConfig());
        for (const char *text : { "zzzz", "empty" }) {
            c.setSearchText(text);
            QTRY_COMPARE(c.searchMessage(), QString("没有找到相关城市"));
        }
        for (const char *text : { "v", "123", "'" }) {  // 太短，不联网
            c.setSearchText(text);
            QCOMPARE(c.searchMessage(), QString("没有找到相关城市"));
        }
        c.setSearchText("");
        QCOMPARE(c.searchMessage(), QString());

        // 已经筛选到城市时，不说没有找到
        c.setSearchText("gz");
        QTRY_COMPARE(searches().size(), 3);
        QTRY_COMPARE(c.searchMessage(), QString());
        QCOMPARE(rows(c, "name"), QStringList { "广州" });
    }

    void localFilterWorksWhenSearchFails_data()
    {
        QTest::addColumn<int>("httpStatus");
        QTest::addColumn<QString>("message");
        QTest::newRow("断网") << 0 << "网络连接失败";
        QTest::newRow("服务器出错") << 500 << "天气服务暂时不可用";
        QTest::newRow("401") << 401 << "和风认证失败";
        QTest::newRow("429") << 429 << "请求过于频繁，请稍后再试";
    }

    void localFilterWorksWhenSearchFails()
    {
        QFETCH(int, httpStatus);
        QFETCH(QString, message);
        const TestHttpServer::Route failure = httpStatus ? TestHttpServer::Route { httpStatus, "" }
                                                         : TestHttpServer::Route { 200, "{\"location\":[]}", 0 };
        serveSearch({ { "guang", failure }, { "guangz", failure } });
        WeatherController c(searchConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        c.setSearchText("guang");
        QTRY_COMPARE(c.searchMessage(), message);
        QCOMPARE(rows(c, "name"), QStringList { "广州" });
        QCOMPARE(c.status(), WeatherController::Ready);  // 不影响主界面

        // 认证失败和请求过多时，继续输入也不再请求
        c.setSearchText("guangz");
        QTRY_COMPARE(c.searchMessage(), message);
        QCOMPARE(searches().size(), httpStatus == 401 || httpStatus == 429 ? 1 : 2);
    }

    void searchExplainsMissingCredentialsAndClock()
    {
        WeatherController c(searchConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        const QDateTime synced = m_now;
        setNow("2017-08-04T23:00:00+08:00");
        c.setSearchText("bei");
        QTRY_COMPARE(c.searchMessage(), QString("正在等待系统时间同步"));
        m_now = synced;
        QVERIFY(QFile::remove(m_tmp->filePath("qweather.txt")));
        c.setSearchText("beij");
        QTRY_COMPARE(c.searchMessage(), QString("缺少和风凭据"));
        QCOMPARE(searches(), QStringList());
    }

    void selectedResultBecomesHistoryAndCanBeFoundByPinyin()
    {
        const City beian { "101050606", "北安", "", "黑河", "黑龙江省", "中国", 48.25, 126.51 };
        serveCity(beian, -21);
        serveSearch({ { "北安", { 200, json(readData("cities-bei.json")) } },
                      { beian.id, { 200, "{\"location\":[{\"id\":\"101050606\",\"name\":\"Bei'an\",\"country\":\"China\","
                                         "\"lat\":\"48.24544\",\"lon\":\"126.50874\"}]}" } } });
        {
            WeatherController c(searchConfig());
            c.setSearchText("北安");
            QTRY_VERIFY(rows(c, "name").contains("北安"));
            c.selectCity(beian.id);
            QTRY_COMPARE(c.cityName(), QString("北安"));
            QCOMPARE(c.temperature(), QString("-21"));
            QCOMPARE(requestsTo(kSearchPath).last().query.queryItemValue("lang"), QString("en"));
            c.setSearchText("");
            QCOMPARE(rows(c, "name").first(), QString("北安"));
            QCOMPARE(rows(c, "section").first(), QString("历史城市"));
            c.setSearchText("beian");
            QTRY_COMPARE(rows(c, "name"), QStringList { "北安" });
        }
        // 重启后、再从搜索结果里选一次后，还能用拼音找到，也不用再查英文名
        const int before = requestsTo(kSearchPath).size();
        WeatherController c(searchConfig());
        QCOMPARE(c.cityName(), QString("北安"));
        c.selectCity(kBeijing.id);
        c.setSearchText("北安");
        c.selectCity(beian.id);
        c.setSearchText("beian");
        QCOMPARE(rows(c, "name"), QStringList { "北安" });
        QTRY_COMPARE(requestsTo(kSearchPath).size(), before + 1);
        QTest::qWait(100);
        QCOMPARE(requestsTo(kSearchPath).size(), before + 1);  // 只有 beian 这次搜索
    }

    void missingEnglishNameDoesNotAffectSwitching()
    {
        const City beian { "101050606", "北安", "", "黑河", "黑龙江省", "中国", 48.25, 126.51 };
        serveCity(beian, -21);
        serveSearch({ { "北安", { 200, json(readData("cities-bei.json")) } } });  // 查英文名返回 400
        WeatherController c(searchConfig());
        c.setSearchText("北安");
        QTRY_VERIFY(rows(c, "name").contains("北安"));
        c.selectCity(beian.id);
        QTRY_COMPARE(c.temperature(), QString("-21"));
        QCOMPARE(c.status(), WeatherController::Ready);
        c.setSearchText("北安");
        QCOMPARE(rows(c, "section").first(), QString("历史城市"));
    }

    void foreignCityUsesItsOwnDateBeforeWeatherArrives()
    {
        serveSearch({ { "london", { 200, json(readData("cities-london.json")) } } });
        setNow("2026-12-27T07:00:00+08:00");  // 伦敦还是 26 日
        WeatherController c(searchConfig());
        QTRY_COMPARE(c.dateText(), QString("12月27日 周日"));
        c.setSearchText("london");
        QTRY_VERIFY(rows(c, "name").contains("伦敦"));
        c.selectCity("BA333");  // 天气返回 404
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        QCOMPARE(c.cityName(), QString("伦敦"));
        QCOMPARE(c.dateText(), QString("12月26日 周六"));
    }

    void searchResultsShowTemperatures()
    {
        serveSearch({ { "bei", { 200, json(readData("cities-bei.json")) } } });
        WeatherController c(searchConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        m_server->setFallback({ 200, json(currentWeather()) });
        c.setSearchText("bei");
        c.setVisibleRows(0, 2);
        QTRY_COMPARE(rows(c, "temperature").mid(0, 4), (QStringList { "13", "13", "13", "--" }));
    }

    void newRowsAreFetchedWithoutScrolling()
    {
        // 行号没变、内容换了，界面不会重新报告，也要马上请求新的行
        serveSearch({ { "bei", { 200, json(readData("cities-bei.json")) } } });
        WeatherConfig slowTick = searchConfig();
        slowTick.tickMs = 60 * 1000;
        WeatherController c(slowTick);
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        m_server->setFallback({ 200, json(currentWeather()) });
        c.setVisibleRows(0, 2);
        QTRY_COMPARE(rows(c, "temperature").count("13"), 3);
        c.setSearchText("bei");
        QTRY_COMPARE(rows(c, "name").size(), 20);
        QTRY_COMPARE(rows(c, "temperature").mid(0, 4), (QStringList { "13", "13", "13", "--" }));
    }

    void searchAndListStopTogetherAfterAuthenticationFailure()
    {
        serveSearch({ { "bei", { 401, "" } } });
        WeatherController c(searchConfig());
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        c.setSearchText("bei");
        QTRY_COMPARE(c.searchMessage(), QString("和风认证失败"));
        c.setSearchText("");
        c.setVisibleRows(0, 9);
        QTest::qWait(60);
        QCOMPARE(listRequests(), QStringList());
    }

    void searchTextIsEncoded_data()
    {
        QTest::addColumn<QString>("text");
        for (const char *text : { "番禺", "new york", "a&b=c", "a+b", "100%ab", "a#b?c/d", "%41bc" })
            QTest::newRow(text) << QString(text);
    }

    void searchTextIsEncoded()
    {
        QFETCH(QString, text);
        WeatherController c(searchConfig());
        c.setSearchText("  " + text + " ");
        QTRY_COMPARE(searches(), QStringList { text });
        const auto request = requestsTo(kSearchPath).first();
        QCOMPARE(request.query.queryItems().size(), 3);
        QVERIFY(!request.query.query(QUrl::FullyEncoded).contains('+'));  // 服务器会把“+”当成空格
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
