#include "appsettings.h"
#include "audioio.h"
#include "boardio.h"
#include "mcpserver.h"
#include "mockbackend.h"
#include "peripheralmanager.h"
#include "pinmap.h"
#include "testhttpserver.h"
#include "voicebackend.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QWebSocketServer>
#include <QtTest>

#include <cmath>

namespace {

QJsonObject json(const char *text)
{
    QJsonParseError e;
    const QJsonDocument d = QJsonDocument::fromJson(text, &e);
    if (e.error)
        qFatal("bad json in test: %s", text);
    return d.object();
}

QByteArray body(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

// 固定的工具列表，立即返回结果
class FakeTools : public ToolProvider
{
public:
    QVector<ToolInfo> list;
    QStringList called;
    bool ok = true;
    QVector<ToolInfo> tools() const override { return list; }
    void callTool(const QString &name, const QJsonObject &, std::function<void(ToolResult)> done) override
    {
        called << name;
        done(ok ? ToolResult::success("done", "done") : ToolResult::failure("broken"));
    }
};

class FakeAudio : public AudioIo
{
public:
    bool capturing = false, playing = false, autoFinish = true;
    int rate = 0;
    QByteArray played;
    void startCapture() override { capturing = true; }
    void stopCapture() override { capturing = false; }
    void startPlayback(int sampleRate) override { playing = true; rate = sampleRate; }
    void play(const QByteArray &pcm) override { played += pcm; }
    void finishPlayback() override { if (autoFinish) QTimer::singleShot(0, this, [this] { emit playbackFinished(); }); }
    void stopPlayback() override { playing = false; }
    void speak(int frames)
    {
        QByteArray pcm(VoiceEncoder::FrameBytes, '\0');
        auto *s = reinterpret_cast<qint16 *>(pcm.data());
        for (int i = 0; i < VoiceEncoder::FrameSamples; ++i)
            s[i] = qint16(8000 * std::sin(i * 0.2));
        for (int i = 0; i < frames; ++i)
            emit frameCaptured(pcm);
    }
};

// 小智服务器：记录收到的消息，由测试决定回什么
class FakeXiaozhi : public QObject
{
public:
    QWebSocketServer server { "fake", QWebSocketServer::NonSecureMode };
    QWebSocket *client = nullptr;
    QList<QJsonObject> messages;
    int audioFrames = 0, connections = 0;
    QByteArray authorization;

    FakeXiaozhi()
    {
        if (!server.listen(QHostAddress::LocalHost))
            qFatal("listen failed");
        connect(&server, &QWebSocketServer::newConnection, this, [this] {
            client = server.nextPendingConnection();
            client->setParent(this);
            ++connections;
            authorization = client->request().rawHeader("Authorization");
            connect(client, &QWebSocket::binaryMessageReceived, this, [this] { ++audioFrames; });
            connect(client, &QWebSocket::textMessageReceived, this, [this](const QString &text) {
                const QJsonObject m = QJsonDocument::fromJson(text.toUtf8()).object();
                messages << m;
                if (m.value("type") == "hello")
                    send(R"({"type":"hello","transport":"websocket","session_id":"s1","audio_params":{"sample_rate":24000}})");
            });
        });
    }
    void send(const char *text) { client->sendTextMessage(QString::fromUtf8(text)); }
    int count(const QString &type, const QString &state = QString()) const
    {
        int n = 0;
        for (const QJsonObject &m : messages)
            n += m.value("type").toString() == type && (state.isEmpty() || m.value("state").toString() == state);
        return n;
    }
    QJsonObject lastMcp() const
    {
        for (int i = messages.size() - 1; i >= 0; --i)
            if (messages.at(i).value("type") == "mcp")
                return messages.at(i).value("payload").toObject();
        return {};
    }
};

struct Conversation
{
    QTemporaryDir dir;
    TestHttpServer http;
    FakeXiaozhi xiaozhi;
    FakeTools tools;
    FakeAudio *audio = new FakeAudio;
    std::unique_ptr<AppSettings> settings;
    std::unique_ptr<VoiceBackend> backend;

    explicit Conversation(bool bound = true)
    {
        QDir().mkpath(dir.filePath("net/wlan0"));
        QFile mac(dir.filePath("net/wlan0/address"));
        if (mac.open(QIODevice::WriteOnly))
            mac.write("02:00:00:00:00:01\n");
        mac.close();
        settings.reset(new AppSettings(dir.filePath("config.json"), dir.filePath("net")));
        if (bound)
            bind();
        settings->saveOtaUrl(http.url("/ota/").toString());
        tools.list = { { "self.lamp", "lamp", json(R"({"type":"object","properties":{}})") } };
        backend.reset(new VoiceBackend(settings.get(), &tools, std::unique_ptr<AudioIo>(audio), "1.0.0"));
        backend->ota().setPollInterval(50);
        backend->start();
    }
    void bind()
    {
        const QJsonObject websocket { { "url", QString("ws://127.0.0.1:%1").arg(xiaozhi.server.serverPort()) }, { "token", "tok" } };
        const QJsonObject firmware { { "version", "9" }, { "url", "" } };
        http.setRoute("/ota/", { 200, body({ { "websocket", websocket }, { "firmware", firmware } }), -1 });
        http.setRoute("/ota/activate", { 200, "{}", -1 });
    }
    bool ready() { return QTest::qWaitFor([this] { return backend->serviceText() == QStringLiteral("已就绪"); }, 5000); }
    // 说一句足够长的话
    void talk()
    {
        backend->startRecording();
        QTest::qWait(Backend::MinRecordingMs + 50);
        audio->speak(3);
    }
    QString text(int row, int role = ChatModel::TextRole) const
    {
        return backend->messages()->data(backend->messages()->index(row), role).toString();
    }
};

} // namespace

class TestAssistant : public QObject
{
    Q_OBJECT

    static QString configError(const char *text)
    {
        QTemporaryDir dir;
        FakeBoardIo io(dir.path());
        QSet<QString> pins { "GPIO3_A7" };
        QString error;
        const auto device = Peripherals::fromJson(json(text), &io, &pins, &error);
        return device ? QString() : error;
    }

private slots:
    void pinTable()
    {
        int bank, line;
        QVERIFY(PinMap::parse("GPIO3_C4", &bank, &line));
        QCOMPARE(bank * 32 + line, 116);  // 教程公式：32×3 + 8×2 + 4
        QVERIFY(PinMap::parse("GPIO0_B7", &bank, &line));
        QCOMPARE(bank * 32 + line, 15);
        QVERIFY(PinMap::find("GPIO3_A1"));
        QVERIFY(!PinMap::find("GPIO3_C1"));  // 屏幕复位脚
        QVERIFY(PinMap::rejectReason("GPIO0_B6").contains("I2C2"));
        QVERIFY(PinMap::rejectReason("GPIO3_C1").contains("不允许"));
        QVERIFY(PinMap::rejectReason("gpio3").contains("GPIO3_A1"));
    }

    void rejectsBadConfig_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("expected");
        const auto row = [](const char *name, const char *text, const char *expected) {
            QTest::newRow(name) << QString::fromUtf8(text) << QString::fromUtf8(expected);
        };
        row("no type", R"({"id":"a","name":"A"})", "type");
        row("unknown type", R"({"id":"a","name":"A","type":"laser"})", "laser");
        row("typo", R"({"id":"a","name":"A","type":"gpio_out","pin":"GPIO3_A1","activ_low":true})", "activ_low");
        row("bad id", R"({"id":"Desk LED","name":"A","type":"gpio_out","pin":"GPIO3_A1"})", "id");
        row("reserved id", R"({"id":"volume","name":"A","type":"gpio_out","pin":"GPIO3_A1"})", "volume");
        row("no name", R"({"id":"a","type":"gpio_out","pin":"GPIO3_A1"})", "name");
        row("panel reset", R"({"id":"a","name":"A","type":"gpio_out","pin":"GPIO3_C1"})", "GPIO3_C1");
        row("pin in use", R"({"id":"a","name":"A","type":"gpio_out","pin":"GPIO3_A7"})", "GPIO3_A7");
        row("not pwm", R"({"id":"a","name":"A","type":"pwm","pin":"GPIO3_A1"})", "PWM");
        row("wrong bool", R"({"id":"a","name":"A","type":"gpio_out","pin":"GPIO3_A1","active_low":1})", "active_low");
        row("servo range", R"({"id":"a","name":"A","type":"servo","pin":"GPIO3_B1","min_us":2000,"max_us":1000})", "min_us");
        row("pmic bus", R"({"id":"a","name":"A","type":"i2c","bus":0,"address":"0x20","commands":[{"name":"x","read":1}]})", "bus");
        row("address", R"({"id":"a","name":"A","type":"i2c","bus":2,"address":"0x99","commands":[{"name":"x","read":1}]})", "address");
        row("no commands", R"({"id":"a","name":"A","type":"spi"})", "commands");
        row("odd hex", R"({"id":"a","name":"A","type":"spi","commands":[{"name":"x","write":"123"}]})", "write");
        row("short read", R"({"id":"a","name":"A","type":"spi","commands":[{"name":"x","read":1,"format":"u16be"}]})", "read");
        row("empty command", R"({"id":"a","name":"A","type":"spi","commands":[{"name":"x"}]})", "write");
        row("same command", R"({"id":"a","name":"A","type":"spi","commands":[{"name":"x","read":1},{"name":"x","read":2}]})", "x");
        row("text on i2c", R"({"id":"a","name":"A","type":"i2c","bus":2,"address":"0x23","commands":[{"name":"x","write_text":"hi"}]})", "write_text");
    }
    void rejectsBadConfig()
    {
        QFETCH(QString, text);
        QFETCH(QString, expected);
        const QString error = configError(text.toUtf8());
        QVERIFY2(error.contains(expected), qPrintable(error));
    }

    void formatsValues()
    {
        QString e;
        const auto f = [&](const char *hex, const char *format, double scale = 1, double offset = 0, const char *unit = "") {
            return Peripherals::formatValue(QByteArray::fromHex(hex), format, scale, offset, unit, &e);
        };
        QCOMPARE(f("0190", "u16be", 0.8333, 0, "lx"), QString("333.32 lx"));
        QCOMPARE(f("9001", "u16le"), QString("400"));
        QCOMPARE(f("ff38", "i16be", 0.1), QString("-20"));
        QCOMPARE(f("ff", "i8"), QString("-1"));
        QCOMPARE(f("fffffffe", "i32be"), QString("-2"));
        QCOMPARE(f("ffffffff", "u32le"), QString("4294967295"));
        QCOMPARE(f("01ab", "hex"), QString("01 AB"));
        QVERIFY(e.isEmpty());
        f("01", "u16be");
        QVERIFY(!e.isEmpty());
    }

    void gpioAndPwm()
    {
        QTemporaryDir dir;
        FakeBoardIo io(dir.path());
        QSet<QString> pins;
        QString error;
        auto lamp = Peripherals::fromJson(json(R"({"id":"lamp","name":"灯","type":"gpio_out","pin":"GPIO3_A1","active_low":true})"), &io, &pins, &error);
        QVERIFY2(lamp && lamp->open(&error), qPrintable(error));
        QCOMPARE(io.levels->value("GPIO3_A1"), true);  // 低电平有效，初始为关
        QVERIFY(lamp->call({ { "state", "on" } }).ok);
        QCOMPARE(io.levels->value("GPIO3_A1"), false);
        QCOMPARE(lamp->call({}).summary, QString("现在是打开的"));
        lamp->call({ { "state", "toggle" } });
        QCOMPARE(io.levels->value("GPIO3_A1"), true);

        const auto read = [&](const char *pwm, const char *file) {
            QFile f(dir.filePath(QString("sys/devices/platform/%1/pwm/pwmchip1/pwm0/%2").arg(pwm, file)));
            return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
        };
        auto fan = Peripherals::fromJson(json(R"({"id":"fan","name":"风扇","type":"pwm","pin":"GPIO3_B1","frequency_hz":1000})"), &io, &pins, &error);
        QVERIFY2(fan && fan->open(&error), qPrintable(error));
        QVERIFY(fan->call({ { "percent", 25 } }).ok);
        QCOMPARE(read("fe6f0000.pwm", "period"), QByteArray("1000000"));
        QCOMPARE(read("fe6f0000.pwm", "duty_cycle"), QByteArray("250000"));
        QCOMPARE(read("fe6f0000.pwm", "enable"), QByteArray("1"));
        QCOMPARE(fan->call({}).summary, QString("现在是 25%"));

        auto servo = Peripherals::fromJson(json(R"({"id":"servo","name":"舵机","type":"servo","pin":"GPIO3_C4"})"), &io, &pins, &error);
        QVERIFY2(servo && servo->open(&error), qPrintable(error));
        QVERIFY(servo->call({ { "angle", 90 } }).ok);
        QCOMPARE(read("fe700020.pwm", "period"), QByteArray("20000000"));
        QCOMPARE(read("fe700020.pwm", "duty_cycle"), QByteArray("1500000"));
        QCOMPARE(servo->call({}).summary, QString("现在是 90 度"));
    }

    void busCommand()
    {
        QTemporaryDir dir;
        FakeBoardIo io(dir.path());
        QSet<QString> pins;
        QString error;
        auto light = Peripherals::fromJson(json(R"({"id":"light","name":"光照","type":"i2c","bus":2,"address":"0x23",
            "commands":[{"name":"read","write":"10","delay_ms":1,"read":2,"format":"u16be","scale":0.5,"unit":"lx"}]})"), &io, &pins, &error);
        QVERIFY2(light, qPrintable(error));
        const ToolResult result = light->call({});
        QVERIFY(result.ok);
        QCOMPARE(result.summary, QString("200 lx"));
        QCOMPARE(io.lastWrite, QByteArray::fromHex("10"));
    }

    void downsamples()
    {
        const auto gain = [](double hz) {
            Downsampler d;
            QVector<qint16> in(48000 * 2);
            for (int i = 0; i < 48000; ++i)
                in[2 * i] = in[2 * i + 1] = qint16(10000 * std::sin(2 * M_PI * hz * i / 48000));
            QByteArray out;
            for (int i = 0; i < 48000; i += 960)
                out += d.process(in.constData() + 2 * i, 960);
            const auto *s = reinterpret_cast<const qint16 *>(out.constData());
            double sum = 0;
            for (int i = 0; i < out.size() / 2; ++i)
                sum += double(s[i]) * s[i];
            return out.size() == 32000 ? std::sqrt(sum / 16000) / (10000 / std::sqrt(2)) : -1;
        };
        QVERIFY(std::fabs(gain(1000) - 1) < 0.02);
        QVERIFY(gain(3000) > 0.97);
        const double alias = gain(12000);
        QVERIFY(alias >= 0 && alias < 0.02);
    }

    // 错误的条目不影响其他条目；退出时按 on_exit 处理
    void managerLoadsAndReloads()
    {
        QTemporaryDir dir;
        auto *io = new FakeBoardIo(dir.path());
        const auto levels = io->levels;
        const QString path = dir.filePath("peripherals.json");
        {
            PeripheralManager m(std::unique_ptr<BoardIo>(io), path, R"({"builtin":{"volume":false},"devices":[
                {"id":"a","name":"甲","type":"gpio_out","pin":"GPIO3_A1","on_exit":"off"},
                {"id":"b","name":"乙","type":"gpio_out","pin":"GPIO3_C1"},
                {"id":"c","name":"丙","type":"gpio_out","pin":"GPIO3_A2"},
                {"id":"a","name":"丁","type":"gpio_out","pin":"GPIO3_A3"}]})");
            QSignalSpy loaded(&m, &PeripheralManager::reloaded);
            QVERIFY(loaded.wait());
            QCOMPARE(m.items().size(), 6);
            QStringList names;
            for (const ToolInfo &t : m.tools())
                names << t.name;
            QCOMPARE(names, QStringList({ "self.rgb_led", "self.brightness", "self.a", "self.c" }));
            QVERIFY(m.items().at(3).toMap().value("error").toString().contains("GPIO3_C1"));
            QVERIFY(m.items().at(5).toMap().value("error").toString().contains("重复"));

            QSignalSpy finished(&m, &PeripheralManager::toolFinished);
            m.callTool("self.a", { { "state", "on" } }, [](ToolResult) {});
            m.callTool("self.c", { { "state", "on" } }, [](ToolResult) {});
            QTRY_COMPARE(finished.count(), 2);
            QCOMPARE(finished.at(0).at(0).toString(), QString("甲"));
            QVERIFY(levels->value("GPIO3_A1") && levels->value("GPIO3_A2"));

            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("{\n\"devices\": [\n oops ]}");
            f.close();
            m.reload();
            QVERIFY(loaded.wait());
            QVERIFY(m.fileError().contains("第 3 行"));

            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(R"({"devices":[{"id":"a","name":"甲","type":"gpio_out","pin":"GPIO3_A1","on_exit":"off"}]})");
            f.close();
            m.reload();
            QVERIFY(loaded.wait());
            QVERIFY(m.fileError().isEmpty());
            QVERIFY(levels->value("GPIO3_A1"));  // 重新加载不改变外设状态
        }
        QVERIFY(!levels->value("GPIO3_A1"));
        QVERIFY(levels->value("GPIO3_A2"));
    }

    void brightnessNeverTurnsOff()
    {
        QTemporaryDir dir;
        FakeBoardIo io(dir.path());
        auto b = Peripherals::builtin("brightness", &io);
        QString error;
        QVERIFY(b->open(&error));
        b->call({ { "percent", 0 } });
        QFile f(dir.filePath("sys/class/backlight/fake/brightness"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll().trimmed(), QByteArray("13"));  // 5%
    }

    void mcpLegacyAndModern()
    {
        FakeTools tools;
        tools.list = { { "self.fan", "fan", json(R"({"type":"object","properties":{"percent":{"type":"integer","minimum":0,"maximum":100}},"required":["percent"]})") } };
        McpServer server(&tools, "board", "1");
        QJsonObject reply;
        const auto ask = [&](const QByteArray &text) {
            reply = {};
            server.handle(json(text), [&](const QJsonObject &r) { reply = r; });
            return reply;
        };
        const auto code = [&] { return reply.value("error").toObject().value("code").toInt(); };
        const auto result = [&] { return reply.value("result").toObject(); };

        ask(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2024-11-05","capabilities":{}}})");
        QCOMPARE(result().value("protocolVersion").toString(), QString("2024-11-05"));
        QVERIFY(ask(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").isEmpty());
        ask(R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{"cursor":""}})");
        QCOMPARE(result().value("tools").toArray().size(), 1);
        QVERIFY(!result().contains("resultType"));
        ask(R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"self.fan","arguments":{"percent":50}}})");
        QCOMPARE(result().value("content").toArray().at(0).toObject().value("text").toString(), QString("done"));
        QCOMPARE(reply.value("id").toInt(), 3);

        // 参数不合格时不执行
        for (const char *bad : { R"({})", R"({"percent":101})", R"({"percent":1.5})", R"({"percent":"50"})", R"({"percent":5,"x":1})" }) {
            ask(QByteArray(R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"self.fan","arguments":)") + bad + "}}");
            QCOMPARE(code(), -32602);
        }
        ask(R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"self.nope"}})");
        QCOMPARE(code(), -32602);
        ask(R"({"jsonrpc":"2.0","id":6,"method":"resources/list"})");
        QCOMPARE(code(), -32601);
        ask(R"({"jsonrpc":"2.0","id":1.5,"method":"tools/list"})");
        QCOMPARE(code(), -32600);
        QCOMPARE(tools.called.size(), 1);

        const QByteArray meta = R"("_meta":{"io.modelcontextprotocol/protocolVersion":"2026-07-28","io.modelcontextprotocol/clientCapabilities":{}})";
        ask(R"({"jsonrpc":"2.0","id":"d","method":"server/discover","params":{)" + meta + "}}");
        QCOMPARE(result().value("supportedVersions").toArray().size(), 2);
        QCOMPARE(reply.value("id").toString(), QString("d"));
        ask(R"({"jsonrpc":"2.0","id":7,"method":"tools/list","params":{)" + meta + "}}");
        QCOMPARE(result().value("resultType").toString(), QString("complete"));
        ask(R"({"jsonrpc":"2.0","id":8,"method":"server/discover","params":{}})");
        QCOMPARE(code(), -32602);
        ask(R"({"jsonrpc":"2.0","id":9,"method":"tools/list","params":{"_meta":{"io.modelcontextprotocol/protocolVersion":"2099-01-01","io.modelcontextprotocol/clientCapabilities":{}}}})");
        QCOMPARE(code(), -32022);

        // 执行失败：旧版是 error，新版是 isError
        tools.ok = false;
        ask(R"({"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"self.fan","arguments":{"percent":1}}})");
        QCOMPARE(code(), -32603);
        ask(R"({"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"self.fan","arguments":{"percent":1},)" + meta + "}}");
        QCOMPARE(result().value("isError").toBool(), true);
    }

    void mcpListPages()
    {
        FakeTools tools;
        for (int i = 0; i < 60; ++i)
            tools.list << ToolInfo { QString("self.tool%1").arg(i), QString(100, QChar(0x706f)), json(R"({"type":"object","properties":{}})") };
        McpServer server(&tools, "board", "1");
        QStringList seen;
        QString cursor;
        int pages = 0;
        do {
            QJsonObject reply;
            server.handle({ { "jsonrpc", "2.0" }, { "id", 1 }, { "method", "tools/list" }, { "params", QJsonObject { { "cursor", cursor } } } },
                          [&](const QJsonObject &r) { reply = r; });
            QVERIFY(QJsonDocument(reply).toJson(QJsonDocument::Compact).size() <= McpServer::MaxListBytes);
            const QJsonObject result = reply.value("result").toObject();
            for (const QJsonValue &t : result.value("tools").toArray())
                seen << t.toObject().value("name").toString();
            cursor = result.value("nextCursor").toString();
        } while (!cursor.isEmpty() && ++pages < 100);
        QCOMPARE(seen.size(), 60);
        QCOMPARE(QSet<QString>(seen.begin(), seen.end()).size(), 60);
        QVERIFY(pages > 1);
    }

    void settingsPersist()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("config.json");
        QString client;
        {
            AppSettings s(path, dir.path());
            QVERIFY(s.deviceId().isEmpty());
            client = s.clientId();
            QVERIFY(!s.saveOtaUrl("ftp://x/").isEmpty());
            QVERIFY(!s.saveOtaUrl("example.com").isEmpty());
            QVERIFY(s.saveOtaUrl("http://192.168.1.2:8003/xiaozhi/ota/").isEmpty());
            s.setDarkMode(true);
        }
        AppSettings s(path, dir.path());
        QCOMPARE(s.clientId(), client);
        QVERIFY(s.darkMode());
        QCOMPARE(s.otaUrl(), QString("http://192.168.1.2:8003/xiaozhi/ota/"));
        QVERIFY(s.saveOtaUrl("").isEmpty());
        QCOMPARE(s.otaUrl(), AppSettings::defaultOtaUrl());
        QCOMPARE(OtaClient::activateUrl(QUrl("http://a/ota")).toString(), QString("http://a/ota/activate"));
        QCOMPARE(OtaClient::activateUrl(QUrl("http://a/ota/")).toString(), QString("http://a/ota/activate"));
    }

    void fullConversation()
    {
        Conversation c;
        QVERIFY(c.ready());
        QCOMPARE(c.xiaozhi.authorization, QByteArray("Bearer tok"));
        QVERIFY(c.xiaozhi.messages.first().value("features").toObject().value("mcp").toBool());

        c.talk();
        QCOMPARE(c.backend->state(), Backend::Recording);
        QVERIFY(c.backend->audioLevel() > 0);
        QTRY_COMPARE(c.xiaozhi.audioFrames, 3);
        c.backend->stopRecording();
        QCOMPARE(c.backend->state(), Backend::Recognizing);
        QVERIFY(!c.audio->capturing);
        QTRY_COMPARE(c.xiaozhi.count("listen", "stop"), 1);
        QCOMPARE(c.xiaozhi.count("listen", "start"), 1);
        QCOMPARE(c.xiaozhi.messages.last().value("session_id").toString(), QString("s1"));

        c.xiaozhi.send(R"({"type":"stt","text":"开灯"})");
        c.xiaozhi.send(R"({"type":"mcp","payload":{"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"self.lamp","arguments":{}}}})");
        QTRY_COMPARE(c.xiaozhi.lastMcp().value("id").toInt(), 7);
        QCOMPARE(c.tools.called, QStringList({ "self.lamp" }));
        c.xiaozhi.send(R"({"type":"tts","state":"start"})");
        c.xiaozhi.send(R"({"type":"tts","state":"sentence_start","text":"好的，"})");
        c.xiaozhi.client->sendBinaryMessage(VoiceEncoder().encode(QByteArray(VoiceEncoder::FrameBytes, '\0')));
        c.xiaozhi.send(R"({"type":"tts","state":"sentence_start","text":"已打开。"})");
        QTRY_COMPARE(c.audio->played.size(), 24000 * 60 / 1000 * 2);
        QCOMPARE(c.backend->state(), Backend::Replying);
        QCOMPARE(c.audio->rate, 24000);
        c.xiaozhi.send(R"({"type":"tts","state":"stop"})");
        QTRY_COMPARE(c.backend->state(), Backend::Idle);
        QCOMPARE(c.backend->messages()->count(), 2);
        QCOMPARE(c.text(0), QString("开灯"));
        QCOMPARE(c.text(1), QString("好的，已打开。"));
    }

    void shortPressUploadsNothing()
    {
        Conversation c;
        QVERIFY(c.ready());
        QSignalSpy notice(c.backend.get(), &Backend::notice);
        c.backend->startRecording();
        c.audio->speak(3);
        c.backend->stopRecording();
        QCOMPARE(c.backend->state(), Backend::Idle);
        QCOMPARE(notice.value(0).value(0).toString(), QString("说话时间太短"));
        QTest::qWait(100);
        QCOMPARE(c.xiaozhi.audioFrames, 0);
        QCOMPARE(c.xiaozhi.count("listen"), 0);
    }

    // 取消后，服务器迟到的结果不显示，工具也不能执行
    void cancelBlocksLateResults()
    {
        Conversation c;
        QVERIFY(c.ready());
        c.talk();
        QTRY_COMPARE(c.xiaozhi.audioFrames, 3);
        c.backend->cancelRecording();
        QCOMPARE(c.backend->state(), Backend::Idle);
        QTRY_COMPARE(c.xiaozhi.count("abort"), 1);
        c.xiaozhi.send(R"({"type":"stt","text":"不该出现"})");
        c.xiaozhi.send(R"({"type":"tts","state":"start"})");
        c.xiaozhi.send(R"({"type":"mcp","payload":{"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"self.lamp"}}})");
        QTRY_COMPARE(c.xiaozhi.lastMcp().value("id").toInt(), 8);
        QVERIFY(c.xiaozhi.lastMcp().contains("error"));
        QVERIFY(c.tools.called.isEmpty());
        QCOMPARE(c.backend->state(), Backend::Idle);
        QCOMPARE(c.backend->messages()->count(), 0);

        // 下一轮恢复正常
        c.talk();
        QTRY_COMPARE(c.xiaozhi.audioFrames, 6);
        c.xiaozhi.send(R"({"type":"mcp","payload":{"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"self.lamp"}}})");
        QTRY_COMPARE(c.tools.called.size(), 1);
    }

    void interruptReply()
    {
        Conversation c;
        QVERIFY(c.ready());
        c.talk();
        c.backend->stopRecording();
        c.xiaozhi.send(R"({"type":"tts","state":"start"})");
        QTRY_COMPARE(c.backend->state(), Backend::Replying);
        c.backend->startRecording();
        QCOMPARE(c.backend->state(), Backend::Recording);
        QVERIFY(!c.audio->playing);
        QTRY_COMPARE(c.xiaozhi.count("abort"), 1);
        c.xiaozhi.send(R"({"type":"tts","state":"stop"})");  // 上一轮迟到的结束
        QTest::qWait(100);
        QCOMPARE(c.backend->state(), Backend::Recording);
    }

    // 上一段还没放完，服务器又开始说：两段都要放完才算结束
    void consecutiveSegments()
    {
        Conversation c;
        QVERIFY(c.ready());
        c.audio->autoFinish = false;
        c.talk();
        c.backend->stopRecording();
        const QByteArray opus = VoiceEncoder().encode(QByteArray(VoiceEncoder::FrameBytes, '\0'));
        for (int i = 0; i < 2; ++i) {
            c.xiaozhi.send(R"({"type":"tts","state":"start"})");
            c.xiaozhi.client->sendBinaryMessage(opus);
            c.xiaozhi.send(R"({"type":"tts","state":"stop"})");
        }
        QTRY_COMPARE(c.audio->played.size(), 2880);
        QTest::qWait(100);
        emit c.audio->playbackFinished();
        QCOMPARE(c.audio->played.size(), 5760);
        QCOMPARE(c.backend->state(), Backend::Replying);
        emit c.audio->playbackFinished();
        QCOMPARE(c.backend->state(), Backend::Idle);
    }

    // 服务器空闲断开后，按下时重新连接，期间的声音不丢
    void reconnectsOnDemand()
    {
        Conversation c;
        QVERIFY(c.ready());
        c.xiaozhi.client->close();
        QTest::qWait(100);
        QCOMPARE(c.backend->state(), Backend::Idle);
        QCOMPARE(c.xiaozhi.connections, 1);
        c.backend->startRecording();
        c.audio->speak(4);
        QTest::qWait(Backend::MinRecordingMs + 50);
        c.backend->stopRecording();
        QTRY_COMPARE(c.xiaozhi.count("listen", "stop"), 1);
        QCOMPARE(c.xiaozhi.connections, 2);
        QCOMPARE(c.xiaozhi.audioFrames, 4);
    }

    void failures()
    {
        Conversation c;
        QVERIFY(c.ready());
        c.backend->setReplyTimeout(200);
        c.talk();
        c.backend->stopRecording();
        QTRY_COMPARE(c.backend->state(), Backend::Error);
        QVERIFY(c.backend->errorText().contains("没有响应"));
        c.backend->setReplyTimeout(20000);
        c.talk();
        QCOMPARE(c.backend->state(), Backend::Recording);
        QTRY_COMPARE(c.xiaozhi.audioFrames, 6);
        c.xiaozhi.client->close();
        QTRY_COMPARE(c.backend->state(), Backend::Error);
        QVERIFY(!c.audio->capturing);
        emit c.audio->failed("麦克风不可用");
        QCOMPARE(c.backend->errorText(), QString("麦克风不可用"));
    }

    void activation()
    {
        Conversation c(false);
        c.http.setRoute("/ota/activate", { 202, "", -1 });
        // 带激活码时即使给了 WebSocket 地址也不能连
        c.http.setRoute("/ota/", { 200, body({ { "activation", QJsonObject { { "code", "123456" }, { "challenge", "x" } } },
                                               { "websocket", QJsonObject { { "url", "ws://127.0.0.1:1" } } } }), -1 });
        QTRY_VERIFY(!c.backend->activationCode().isEmpty());
        QCOMPARE(c.backend->activationCode(), QString("123456"));
        QSignalSpy notice(c.backend.get(), &Backend::notice);
        c.backend->startRecording();
        QCOMPARE(c.backend->state(), Backend::Idle);
        QCOMPARE(notice.count(), 1);
        QTest::qWait(200);
        QCOMPARE(c.xiaozhi.connections, 0);
        c.bind();
        QVERIFY(c.ready());
        QVERIFY(c.backend->activationCode().isEmpty());
        QCOMPARE(c.xiaozhi.connections, 1);
    }

    void mockShowsEveryState()
    {
        FakeTools tools;
        MockBackend b(&tools);
        const QMap<QString, Backend::State> expected {
            { "idle", Backend::Idle }, { "recording", Backend::Recording }, { "recognizing", Backend::Recognizing },
            { "replying", Backend::Replying }, { "error", Backend::Error }, { "activation", Backend::Idle },
        };
        for (auto it = expected.begin(); it != expected.end(); ++it) {
            b.preview(it.key());
            QCOMPARE(b.state(), it.value());
            b.cancelRecording();
        }
        b.preview("idle");
        b.startRecording();
        QTRY_VERIFY(b.audioLevel() > 0);
        QTest::qWait(Backend::MinRecordingMs);
        b.stopRecording();
        QTRY_COMPARE(b.state(), Backend::Replying);
        QTRY_COMPARE_WITH_TIMEOUT(b.state(), Backend::Idle, 10000);
        QCOMPARE(b.messages()->count(), 2);
    }

    void chatKeepsLastHundred()
    {
        ChatModel m;
        for (int i = 0; i < 130; ++i)
            m.append("user", QString::number(i));
        QCOMPARE(m.count(), ChatModel::MaxItems);
        QCOMPARE(m.data(m.index(0), ChatModel::TextRole).toString(), QString("30"));
    }
};

QTEST_GUILESS_MAIN(TestAssistant)
#include "tst_assistant.moc"
