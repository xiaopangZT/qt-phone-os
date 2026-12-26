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
static const char *const kKid = "TESTKID001";
static const char *const kSub = "TESTSUB002";
static const char *const kIss = "TESTISS003";
static const char *const kHost = "api.weather.example.com";

// 和风 v1 实时天气的响应，字段按官方文档
static QJsonObject currentWeather()
{
    return {
        { "metadata", QJsonObject { { "tag", "abc" }, { "attributions", QJsonArray { "https://developer.example.com/attribution.html" } } } },
        { "validTime", "2026-12-25T20:45+08:00" },
        { "condition", QJsonObject { { "text", "多云" }, { "code", "101" } } },
        { "temperature", QJsonObject { { "value", 21.6 }, { "unit", "°C" } } },
        { "humidity", 0.65 },
        { "wind", QJsonObject { { "direction", QJsonObject { { "degree", 0 }, { "compass", "n" } } },
                                { "speed", QJsonObject { { "value", 12.3 }, { "unit", "m/s" } } },
                                { "scale", 6 } } },
    };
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

    // 收到的第 index 个请求里的 JWT；验证签名后返回 {header, payload}
    QPair<QJsonObject, QJsonObject> verifiedJwt(int index)
    {
        const QByteArray auth = m_server->requests().at(index).headers.value("authorization");
        const QList<QByteArray> parts = auth.mid(int(qstrlen("Bearer "))).split('.');
        const auto decode = [](const QByteArray &part) { return QByteArray::fromBase64(part, QByteArray::Base64UrlEncoding); };
        if (!auth.startsWith("Bearer ") || parts.size() != 3 || auth.contains('=')
            || !m_key->verify(parts[0] + '.' + parts[1], decode(parts[2])))
            return {};
        return { QJsonDocument::fromJson(decode(parts[0])).object(), QJsonDocument::fromJson(decode(parts[1])).object() };
    }

    void serve(const QJsonObject &body) { m_server->setRoute(kCurrentPath, { 200, json(body) }); }

private slots:
    void init()
    {
        m_tmp = std::make_unique<QTemporaryDir>();
        m_server = std::make_unique<TestHttpServer>();
        m_key = std::make_unique<TestKey>();
        m_now = QDateTime::fromString("2026-12-25T20:50:00+08:00", Qt::ISODate);
        serve(currentWeather());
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
        QCOMPARE(c.dateText(), QString("12月25日 周五"));
        QCOMPARE(c.temperature(), QString("22"));
        QCOMPARE(c.condition(), QString("多云"));
        QCOMPARE(c.conditionIcon(), QString("101"));
        QCOMPARE(c.windDirection(), QString("北风"));
        QCOMPARE(c.windScale(), QString("6 级"));
        QCOMPARE(c.humidity(), QString("65%"));
        QCOMPARE(c.attributions(), QStringList { "https://developer.example.com/attribution.html" });
        QVERIFY(c.message().isEmpty());

        QCOMPARE(m_server->requests().size(), 1);
        const auto request = m_server->requests().first();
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
        row("城市当地日期", "validTime", "2026-12-26T01:45+13:00", "dateText", "12月26日 周六");
    }

    void convertsValues()
    {
        QFETCH(QString, path);
        QFETCH(QJsonValue, value);
        QFETCH(QByteArray, property);
        QFETCH(QString, expected);
        std::function<QJsonObject(QJsonObject, QStringList)> replaced = [&](QJsonObject o, QStringList keys) {
            const QString key = keys.takeFirst();
            o[key] = keys.isEmpty() ? value : QJsonValue(replaced(o[key].toObject(), keys));
            return o;
        };
        serve(replaced(currentWeather(), path.split('.')));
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
            serve(body);
            WeatherController c(config());
            QTRY_COMPARE(c.status(), WeatherController::Ready);
            QCOMPARE(c.conditionIcon(), icon.baseName());
        }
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
            const int count = m_server->requests().size();
            m_now = m_now.addSecs(secs);
            c.retry();
            QTRY_COMPARE(m_server->requests().size(), count + 1);
            QTRY_COMPARE(c.status(), WeatherController::Failed);
        };
        QTRY_COMPARE(c.status(), WeatherController::Failed);
        retryAt(5 * 60);
        retryAt(9 * 60);  // 共 14 分钟，离到期（签发后 14.5 分钟）不到 1 分钟
        const auto auth = [&](int i) { return m_server->requests().at(i).headers.value("authorization"); };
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

    void readsCredentialsFromSystemConfigDirectory()
    {
        const WeatherConfig c = WeatherConfig::forApp("/opt/phone/apps/com.xpang.weather", "/opt/phone/data/com.xpang.weather", QString());
        QCOMPARE(c.credentialsDir, QString("/opt/phone/config/weather"));
        QVERIFY(c.apiUrl.isEmpty());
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
        QCOMPARE(c.dateText(), QString("12月25日 周五"));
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
        QCOMPARE(m_server->requests().size(), 1);  // 不会自己重试

        serve(currentWeather());
        c.retry();
        QCOMPARE(c.status(), WeatherController::Loading);
        QVERIFY(!c.canRetry());
        c.retry();  // 加载中再点没有作用
        QTRY_COMPARE(c.status(), WeatherController::Ready);
        QCOMPARE(m_server->requests().size(), 2);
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
            QTRY_COMPARE(m_server->requests().size(), 1);
        }
        QTest::qWait(150);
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
