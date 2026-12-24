#include "peripheral.h"

#include "boardio.h"
#include "pinmap.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QRegularExpression>

#include <cmath>

namespace {

// ---- 读配置 ----

// 逐个取字段并检查类型和范围，记下第一个错误。取过的字段之外还有别的，说明写错了名字。
class Reader
{
public:
    explicit Reader(const QJsonObject &object) : m_object(object) {}

    bool has(const char *key)
    {
        const QString k = QLatin1String(key);
        m_known.insert(k);
        return m_object.contains(k);
    }
    QString string(const char *key, const QString &fallback = QString())
    {
        if (!has(key))
            return fallback;
        const QJsonValue v = m_object.value(QLatin1String(key));
        if (!v.isString())
            fail(QStringLiteral("“%1”应为字符串").arg(QLatin1String(key)));
        return v.toString();
    }
    QString choice(const char *key, const QStringList &allowed, const QString &fallback)
    {
        const QString v = string(key, fallback);
        if (!allowed.contains(v))
            fail(QStringLiteral("“%1”只能是 %2").arg(QLatin1String(key), allowed.join(QStringLiteral("、"))));
        return v;
    }
    bool boolean(const char *key, bool fallback)
    {
        if (!has(key))
            return fallback;
        const QJsonValue v = m_object.value(QLatin1String(key));
        if (!v.isBool())
            fail(QStringLiteral("“%1”应为 true 或 false").arg(QLatin1String(key)));
        return v.toBool();
    }
    int integer(const char *key, int min, int max, int fallback)
    {
        if (!has(key))
            return fallback;
        const QJsonValue v = m_object.value(QLatin1String(key));
        const double d = v.toDouble(std::nan(""));
        if (!(d >= min && d <= max) || d != std::floor(d)) {
            fail(QStringLiteral("“%1”应为 %2 到 %3 的整数").arg(QLatin1String(key)).arg(min).arg(max));
            return min;
        }
        return int(d);
    }
    double number(const char *key, double fallback)
    {
        if (!has(key))
            return fallback;
        const QJsonValue v = m_object.value(QLatin1String(key));
        if (!v.isDouble())
            fail(QStringLiteral("“%1”应为数字").arg(QLatin1String(key)));
        return v.toDouble();
    }
    QJsonArray array(const char *key)
    {
        if (!has(key))
            return {};
        const QJsonValue v = m_object.value(QLatin1String(key));
        if (!v.isArray())
            fail(QStringLiteral("“%1”应为数组").arg(QLatin1String(key)));
        return v.toArray();
    }
    void fail(const QString &message)
    {
        if (m_error.isEmpty())
            m_error = message;
    }
    // 所有字段取完后调用
    bool finish(QString *error)
    {
        // 名字写错往往会连带出别的错误，所以优先报这个
        for (auto it = m_object.begin(); it != m_object.end(); ++it)
            if (!m_known.contains(it.key()))
                m_error = QStringLiteral("不认识的字段“%1”").arg(it.key());
        *error = m_error;
        return m_error.isEmpty();
    }

private:
    QJsonObject m_object;
    QSet<QString> m_known;
    QString m_error;
};

// ---- 工具参数的 schema ----

QJsonObject schema(const QJsonObject &properties, const QJsonArray &required = {})
{
    return { { "type", "object" }, { "properties", properties }, { "required", required } };
}
QJsonObject enumProperty(const QStringList &values, const QString &description)
{
    return { { "type", "string" }, { "enum", QJsonArray::fromStringList(values) }, { "description", description } };
}
QJsonObject integerProperty(int min, int max, const QString &description)
{
    return { { "type", "integer" }, { "minimum", min }, { "maximum", max }, { "description", description } };
}

// ---- sysfs ----

bool writeSysfs(const QString &path, const QByteArray &value, QString *error)
{
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Unbuffered) && f.write(value + '\n') > 0)
        return true;
    *error = QStringLiteral("写 %1 失败：%2").arg(path.section('/', -1), f.errorString());
    return false;
}
QByteArray readSysfs(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
}

// ---- GPIO ----

class GpioOut : public Peripheral
{
public:
    BoardIo *io = nullptr;
    QString pin, initial;
    bool activeLow = false;

    bool open(QString *error) override
    {
        m_line = io->openOutput(pin, activeLow, error);
        if (!m_line)
            return false;
        return initial.isEmpty() || m_line->set((initial == QLatin1String("on")) != activeLow, error);
    }
    ToolResult call(const QJsonObject &arguments) override
    {
        const QString state = arguments.value("state").toString();
        QString error;
        bool high = false;
        if (!m_line->get(&high, &error))
            return ToolResult::failure(error);
        bool on = high != activeLow;
        if (state.isEmpty())
            return ToolResult::success(on ? QStringLiteral("%1现在是打开的").arg(name) : QStringLiteral("%1现在是关闭的").arg(name),
                                       on ? QStringLiteral("现在是打开的") : QStringLiteral("现在是关闭的"));
        on = state == QLatin1String("toggle") ? !on : state == QLatin1String("on");
        if (!m_line->set(on != activeLow, &error))
            return ToolResult::failure(error);
        const QString done = on ? QStringLiteral("已打开") : QStringLiteral("已关闭");
        return ToolResult::success(name + done, done);
    }
    void turnOff() override
    {
        QString error;
        if (m_line)
            m_line->set(activeLow, &error);
    }

private:
    std::unique_ptr<GpioLine> m_line;
};

class GpioIn : public Peripheral
{
public:
    BoardIo *io = nullptr;
    QString pin, onText, offText;
    GpioPull pull = GpioPull::None;
    bool activeLow = false;

    bool open(QString *error) override
    {
        m_line = io->openInput(pin, pull, error);
        return bool(m_line);
    }
    ToolResult call(const QJsonObject &) override
    {
        QString error;
        bool high = false;
        if (!m_line->get(&high, &error))
            return ToolResult::failure(error);
        const QString state = high != activeLow ? onText : offText;
        return ToolResult::success(QStringLiteral("%1：%2").arg(name, state), state);
    }

private:
    std::unique_ptr<GpioLine> m_line;
};

// ---- PWM ----

class PwmChannel
{
public:
    bool open(const QString &root, const QString &pin, qint64 periodNs, QString *error)
    {
        m_period = periodNs;
        const QDir chips(QDir(root).filePath(QStringLiteral("sys/devices/platform/%1/pwm").arg(QLatin1String(PinMap::find(pin)->pwmPlatform))));
        const QStringList found = chips.entryList({ QStringLiteral("pwmchip*") }, QDir::Dirs);
        if (found.isEmpty()) {
            *error = QStringLiteral("系统里没有 %1 对应的 PWM 控制器").arg(pin);
            return false;
        }
        const QString chip = chips.filePath(found.first());
        m_dir = chip + QStringLiteral("/pwm0/");
        if (!QFile::exists(m_dir) && !writeSysfs(chip + QStringLiteral("/export"), "0", error))
            return false;
        // 周期没变就沿用上次的输出；变了要先把占空比清零，因为内核不允许占空比大于周期
        if (readSysfs(m_dir + "period").toLongLong() == m_period)
            return true;
        return writeSysfs(m_dir + "duty_cycle", "0", error) && writeSysfs(m_dir + "period", QByteArray::number(m_period), error);
    }
    bool setDuty(qint64 ns, QString *error)
    {
        return writeSysfs(m_dir + "duty_cycle", QByteArray::number(ns), error) && writeSysfs(m_dir + "enable", "1", error);
    }
    qint64 duty() const { return readSysfs(m_dir + "enable") == "1" ? readSysfs(m_dir + "duty_cycle").toLongLong() : 0; }
    qint64 period() const { return m_period; }

private:
    QString m_dir;
    qint64 m_period = 0;
};

class Pwm : public Peripheral
{
public:
    BoardIo *io = nullptr;
    QString pin;
    int frequency = 1000;
    int initial = -1;

    bool open(QString *error) override
    {
        return m_pwm.open(io->root(), pin, 1000000000LL / frequency, error)
            && (initial < 0 || m_pwm.setDuty(m_pwm.period() * initial / 100, error));
    }
    ToolResult call(const QJsonObject &arguments) override
    {
        QString error;
        const bool query = !arguments.contains("percent");
        const int percent = query ? qRound(m_pwm.duty() * 100.0 / m_pwm.period()) : arguments.value("percent").toInt();
        if (!query && !m_pwm.setDuty(m_pwm.period() * percent / 100, &error))
            return ToolResult::failure(error);
        const QString state = (query ? QStringLiteral("现在是 %1%") : QStringLiteral("已调到 %1%")).arg(percent);
        return ToolResult::success(name + state, state);
    }
    void turnOff() override
    {
        QString error;
        m_pwm.setDuty(0, &error);
    }

private:
    PwmChannel m_pwm;
};

class Servo : public Peripheral
{
public:
    BoardIo *io = nullptr;
    QString pin;
    int minUs = 500, maxUs = 2500, maxAngle = 180;
    int initial = -1;

    bool open(QString *error) override
    {
        return m_pwm.open(io->root(), pin, 20000000, error) && (initial < 0 || m_pwm.setDuty(toNs(initial), error));
    }
    ToolResult call(const QJsonObject &arguments) override
    {
        QString error;
        if (!arguments.contains("angle")) {
            const qint64 duty = m_pwm.duty();
            if (duty == 0)
                return ToolResult::success(QStringLiteral("%1还没有转到任何角度").arg(name), QStringLiteral("还没有设置角度"));
            const QString state = QStringLiteral("现在是 %1 度").arg(qRound((duty / 1000.0 - minUs) * maxAngle / (maxUs - minUs)));
            return ToolResult::success(name + state, state);
        }
        const int angle = arguments.value("angle").toInt();
        if (!m_pwm.setDuty(toNs(angle), &error))
            return ToolResult::failure(error);
        const QString state = QStringLiteral("已转到 %1 度").arg(angle);
        return ToolResult::success(name + state, state);
    }
    void turnOff() override
    {
        QString error;
        m_pwm.setDuty(0, &error);
    }

private:
    qint64 toNs(int angle) const { return (minUs + qint64(maxUs - minUs) * angle / maxAngle) * 1000; }
    PwmChannel m_pwm;
};

// ---- I2C / SPI / UART 具名命令 ----

struct BusCommand
{
    QString name, description, format, unit;
    QByteArray write;
    int delayMs = 0, readLength = 0, timeoutMs = 1000;
    double scale = 1, offset = 0;
};

class BusDevice : public Peripheral
{
public:
    enum Kind { I2c, Spi, Uart };
    BoardIo *io = nullptr;
    Kind kind = I2c;
    int bus = 0, address = 0, mode = 0, speedHz = 1000000, baud = 9600;
    QVector<BusCommand> commands;

    // 不在启动时访问设备：没接好也允许注册，调用时再报错
    bool open(QString *) override { return true; }

    ToolResult call(const QJsonObject &arguments) override
    {
        const BusCommand *command = &commands.first();
        if (arguments.contains("command")) {
            const QString wanted = arguments.value("command").toString();
            for (const BusCommand &c : commands)
                if (c.name == wanted)
                    command = &c;
        }
        const BusCommand &c = *command;
        QByteArray data;
        QString error;
        const bool ok = kind == I2c ? io->i2c(bus, address, c.write, c.delayMs, c.readLength, &data, &error)
                      : kind == Spi ? io->spi(mode, speedHz, c.write, c.delayMs, c.readLength, &data, &error)
                                    : io->uart(baud, c.write, c.delayMs, c.readLength, c.timeoutMs, &data, &error);
        if (!ok)
            return ToolResult::failure(error);
        const QString label = c.description.isEmpty() ? c.name : c.description;
        if (c.readLength == 0) {
            const QString state = QStringLiteral("已执行“%1”").arg(label);
            return ToolResult::success(name + state, state);
        }
        const QString value = Peripherals::formatValue(data, c.format, c.scale, c.offset, c.unit, &error);
        if (!error.isEmpty())
            return ToolResult::failure(error);
        return ToolResult::success(QStringLiteral("%1 %2：%3").arg(name, label, value), value);
    }
};

const QStringList kNumberFormats { "u8", "i8", "u16be", "u16le", "i16be", "i16le", "u32be", "u32le", "i32be", "i32le" };

int formatSize(const QString &format)
{
    return !kNumberFormats.contains(format) ? 0 : format.contains(QLatin1String("32")) ? 4 : format.contains(QLatin1String("16")) ? 2 : 1;
}

bool readCommand(const QJsonValue &value, bool uart, BusCommand *command, QString *error)
{
    if (!value.isObject()) {
        *error = QStringLiteral("应为对象");
        return false;
    }
    Reader r(value.toObject());
    command->name = r.string("name");
    static const QRegularExpression nameRe(QStringLiteral("^[a-z][a-z0-9_]{0,31}$"));
    if (!nameRe.match(command->name).hasMatch())
        r.fail(QStringLiteral("“name”只能用小写字母、数字和下划线，以字母开头"));
    command->description = r.string("description");

    const QString hex = r.string("write").remove(' ');
    static const QRegularExpression hexRe(QStringLiteral("^([0-9A-Fa-f]{2}){0,64}$"));
    if (!hexRe.match(hex).hasMatch())
        r.fail(QStringLiteral("“write”应为十六进制字节，例如 \"01 FF\"，最多 64 字节"));
    command->write = QByteArray::fromHex(hex.toLatin1());
    if (uart) {
        const QString text = r.string("write_text");
        if (!text.isEmpty() && !hex.isEmpty())
            r.fail(QStringLiteral("“write”和“write_text”只能写一个"));
        if (!text.isEmpty())
            command->write = text.toUtf8();
        command->timeoutMs = r.integer("timeout_ms", 1, 5000, 1000);
    }
    command->delayMs = r.integer("delay_ms", 0, 2000, 0);
    command->readLength = r.integer("read", 0, 64, 0);
    command->format = r.choice("format", kNumberFormats + QStringList { "hex", "text" }, QStringLiteral("hex"));
    command->scale = r.number("scale", 1);
    command->offset = r.number("offset", 0);
    command->unit = r.string("unit");
    if (command->write.isEmpty() && command->readLength == 0)
        r.fail(QStringLiteral("“write”和“read”至少要有一个"));
    if (command->readLength > 0 && command->readLength < formatSize(command->format))
        r.fail(QStringLiteral("“read”太小，格式 %1 需要 %2 字节").arg(command->format).arg(formatSize(command->format)));
    return r.finish(error);
}

// ---- 板载功能 ----

class RgbLed : public Peripheral
{
public:
    BoardIo *io = nullptr;
    bool open(QString *error) override
    {
        if (QFile::exists(path("r", "brightness")))
            return true;
        *error = QStringLiteral("没有找到板载 RGB 灯");
        return false;
    }
    ToolResult call(const QJsonObject &arguments) override
    {
        static const struct { const char *color; const char *text; const char *on; } colors[] = {
            { "red", "红色", "r" }, { "green", "绿色", "g" }, { "blue", "蓝色", "b" }, { "yellow", "黄色", "rg" },
            { "cyan", "青色", "gb" }, { "purple", "紫色", "rb" }, { "white", "白色", "rgb" }, { "off", "关闭", "" },
        };
        const QString color = arguments.value("color").toString();
        QString error;
        if (color == QLatin1String("blink")) {
            for (const char *led : { "r", "g", "b" })
                if (!writeSysfs(path(led, "trigger"), "timer", &error))
                    return ToolResult::failure(error);
            return ToolResult::success(QStringLiteral("指示灯已恢复闪烁"), QStringLiteral("已恢复闪烁"));
        }
        for (const auto &c : colors) {
            if (color != QLatin1String(c.color))
                continue;
            for (const char *led : { "r", "g", "b" }) {
                // 先停掉触发器，否则它会继续改亮度
                if (!writeSysfs(path(led, "trigger"), "none", &error)
                    || !writeSysfs(path(led, "brightness"), strchr(c.on, *led) ? "1" : "0", &error))
                    return ToolResult::failure(error);
            }
            const QString state = *c.on ? QStringLiteral("已变成%1").arg(QString::fromUtf8(c.text)) : QStringLiteral("已关闭");
            return ToolResult::success(QStringLiteral("指示灯") + state, state);
        }
        return ToolResult::failure(QStringLiteral("不支持的颜色"));
    }

private:
    QString path(const char *led, const char *file) const
    {
        return QDir(io->root()).filePath(QStringLiteral("sys/class/leds/rgb-led-%1/%2").arg(QLatin1String(led), QLatin1String(file)));
    }
};

class Volume : public Peripheral
{
public:
    BoardIo *io = nullptr;
    bool open(QString *) override { return true; }  // PulseAudio 可能稍后才启动
    ToolResult call(const QJsonObject &arguments) override
    {
        QByteArray output;
        QString error;
        const QString sink = QStringLiteral("@DEFAULT_SINK@");
        if (arguments.contains("percent")) {
            const int percent = arguments.value("percent").toInt();
            if (!io->run("pactl", { "set-sink-volume", sink, QStringLiteral("%1%").arg(percent) }, &output, &error)
                || (percent > 0 && !io->run("pactl", { "set-sink-mute", sink, "0" }, &output, &error)))
                return ToolResult::failure(error);
            const QString state = QStringLiteral("已调到 %1%").arg(percent);
            return ToolResult::success(name + state, state);
        }
        if (!io->run("pactl", { "get-sink-volume", sink }, &output, &error))
            return ToolResult::failure(error);
        static const QRegularExpression re(QStringLiteral("(\\d+)%"));
        const QRegularExpressionMatch m = re.match(QString::fromUtf8(output));
        if (!m.hasMatch())
            return ToolResult::failure(QStringLiteral("读取不到音量"));
        const QString state = QStringLiteral("现在是 %1%").arg(m.captured(1));
        return ToolResult::success(name + state, state);
    }
};

// 绝不碰 bl_power，亮度也不低于 5%（DSI 面板关掉后点不亮，见 CLAUDE.md）
class Brightness : public Peripheral
{
public:
    static constexpr int MinPercent = 5;
    BoardIo *io = nullptr;
    bool open(QString *error) override
    {
        const QDir dir(QDir(io->root()).filePath(QStringLiteral("sys/class/backlight")));
        const QStringList devices = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        if (!devices.isEmpty()) {
            m_file = dir.filePath(devices.first()) + QStringLiteral("/brightness");
            m_max = readSysfs(dir.filePath(devices.first()) + QStringLiteral("/max_brightness")).toInt();
        }
        if (m_max > 0)
            return true;
        *error = QStringLiteral("此设备的屏幕没有可调节的背光");
        return false;
    }
    ToolResult call(const QJsonObject &arguments) override
    {
        QString error;
        QString state;
        if (arguments.contains("percent")) {
            const int percent = qBound(MinPercent, arguments.value("percent").toInt(), 100);
            if (!writeSysfs(m_file, QByteArray::number(qMax(1, qRound(percent * m_max / 100.0))), &error))
                return ToolResult::failure(error);
            state = QStringLiteral("已调到 %1%").arg(percent);
        } else {
            state = QStringLiteral("现在是 %1%").arg(qRound(readSysfs(m_file).toInt() * 100.0 / m_max));
        }
        return ToolResult::success(name + state, state);
    }

private:
    QString m_file;
    int m_max = 0;
};

const QString kQueryHint = QStringLiteral("不传参数时只查询当前状态。");

} // namespace

std::unique_ptr<Peripheral> Peripherals::fromJson(const QJsonObject &config, BoardIo *io, QSet<QString> *usedPins, QString *error)
{
    Reader r(config);
    const QString id = r.string("id");
    const QString name = r.string("name").trimmed();
    const QString note = r.string("description").trimmed();
    const QString type = r.string("type");
    std::unique_ptr<Peripheral> result;
    QString pin;

    const auto readPin = [&](bool pwm) {
        pin = r.string("pin");
        const QString reason = PinMap::rejectReason(pin);
        if (!reason.isEmpty())
            r.fail(reason);
        else if (usedPins->contains(pin))
            r.fail(QStringLiteral("%1 已被前面的外设使用").arg(pin));
        else if (pwm && !PinMap::find(pin)->pwmPlatform)
            r.fail(QStringLiteral("%1 不能输出 PWM，只能用 GPIO3_B1、GPIO3_B2、GPIO3_C4").arg(pin));
    };
    const auto readExit = [&] { return r.choice("on_exit", { "keep", "off" }, "keep") == QLatin1String("off"); };

    if (type == QLatin1String("gpio_out")) {
        auto d = std::make_unique<GpioOut>();
        readPin(false);
        d->io = io;
        d->pin = pin;
        d->activeLow = r.boolean("active_low", false);
        if (r.has("initial"))
            d->initial = r.choice("initial", { "on", "off" }, "off");
        d->offOnExit = readExit();
        d->typeText = QStringLiteral("开关");
        d->inputSchema = schema({ { "state", enumProperty({ "on", "off", "toggle" }, QStringLiteral("on 打开，off 关闭，toggle 切换。") + kQueryHint) } });
        d->description = QStringLiteral("控制或查询“%1”的开关。").arg(name);
        result = std::move(d);
    } else if (type == QLatin1String("gpio_in")) {
        auto d = std::make_unique<GpioIn>();
        readPin(false);
        d->io = io;
        d->pin = pin;
        d->activeLow = r.boolean("active_low", false);
        const QString pull = r.choice("pull", { "none", "up", "down" }, "none");
        d->pull = pull == QLatin1String("up") ? GpioPull::Up : pull == QLatin1String("down") ? GpioPull::Down : GpioPull::None;
        d->onText = r.string("on_text", QStringLiteral("触发"));
        d->offText = r.string("off_text", QStringLiteral("未触发"));
        d->typeText = QStringLiteral("输入");
        d->inputSchema = schema({});
        d->description = QStringLiteral("查询“%1”的当前状态（%2 或 %3）。").arg(name, d->onText, d->offText);
        result = std::move(d);
    } else if (type == QLatin1String("pwm")) {
        auto d = std::make_unique<Pwm>();
        readPin(true);
        d->io = io;
        d->pin = pin;
        d->frequency = r.integer("frequency_hz", 1, 100000, 1000);
        d->initial = r.integer("initial", 0, 100, -1);
        d->offOnExit = readExit();
        d->typeText = QStringLiteral("PWM");
        d->inputSchema = schema({ { "percent", integerProperty(0, 100, QStringLiteral("输出强度百分比，0 为关闭。") + kQueryHint) } });
        d->description = QStringLiteral("调节或查询“%1”的强度。").arg(name);
        result = std::move(d);
    } else if (type == QLatin1String("servo")) {
        auto d = std::make_unique<Servo>();
        readPin(true);
        d->io = io;
        d->pin = pin;
        d->minUs = r.integer("min_us", 200, 3000, 500);
        d->maxUs = r.integer("max_us", 200, 3000, 2500);
        d->maxAngle = r.integer("max_angle", 1, 360, 180);
        d->initial = r.integer("initial", 0, d->maxAngle, -1);
        if (d->minUs >= d->maxUs)
            r.fail(QStringLiteral("“min_us”必须小于“max_us”"));
        d->offOnExit = readExit();
        d->typeText = QStringLiteral("舵机");
        d->inputSchema = schema({ { "angle", integerProperty(0, d->maxAngle, QStringLiteral("目标角度。") + kQueryHint) } });
        d->description = QStringLiteral("转动“%1”到指定角度，或查询当前角度。").arg(name);
        result = std::move(d);
    } else if (type == QLatin1String("i2c") || type == QLatin1String("spi") || type == QLatin1String("uart")) {
        auto d = std::make_unique<BusDevice>();
        d->io = io;
        if (type == QLatin1String("i2c")) {
            d->kind = BusDevice::I2c;
            d->bus = r.integer("bus", 0, 9, -1);
            if (d->bus != 2 && d->bus != 3)
                r.fail(QStringLiteral("“bus”只能是 2 或 3，其他 I2C 总线上有系统芯片"));
            bool ok = false;
            d->address = r.string("address").toInt(&ok, 16);
            if (!ok || d->address < 0x08 || d->address > 0x77)
                r.fail(QStringLiteral("“address”应为 7 位地址的字符串，范围 0x08 到 0x77，例如 \"0x23\""));
            d->location = QStringLiteral("I2C%1 0x%2").arg(d->bus).arg(d->address, 2, 16, QLatin1Char('0'));
            d->typeText = QStringLiteral("I2C");
        } else if (type == QLatin1String("spi")) {
            d->kind = BusDevice::Spi;
            d->mode = r.integer("mode", 0, 3, 0);
            d->speedHz = r.integer("speed_hz", 1000, 20000000, 1000000);
            d->location = QStringLiteral("SPI3");
            d->typeText = QStringLiteral("SPI");
        } else {
            d->kind = BusDevice::Uart;
            d->baud = r.integer("baud", 1200, 921600, 9600);
            if (!QList<int> { 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600 }.contains(d->baud))
                r.fail(QStringLiteral("“baud”不是常用波特率"));
            d->location = QStringLiteral("UART3 %1").arg(d->baud);
            d->typeText = QStringLiteral("串口");
        }
        QStringList names, lines;
        const QJsonArray commands = r.array("commands");
        if (commands.isEmpty() || commands.size() > 16)
            r.fail(QStringLiteral("“commands”应有 1 到 16 条命令"));
        for (int i = 0; i < commands.size(); ++i) {
            BusCommand c;
            QString problem;
            if (!readCommand(commands.at(i), d->kind == BusDevice::Uart, &c, &problem))
                r.fail(QStringLiteral("第 %1 条命令：%2").arg(i + 1).arg(problem));
            if (names.contains(c.name))
                r.fail(QStringLiteral("命令“%1”重复").arg(c.name));
            names << c.name;
            lines << (c.description.isEmpty() ? c.name : QStringLiteral("%1 %2").arg(c.name, c.description));
            d->commands << c;
        }
        // 只有一条命令时可以不传
        d->inputSchema = schema({ { "command", enumProperty(names, lines.join(QStringLiteral("；"))) } },
                                names.size() > 1 ? QJsonArray { "command" } : QJsonArray());
        d->description = QStringLiteral("操作“%1”。命令：%2。").arg(name, lines.join(QStringLiteral("；")));
        result = std::move(d);
    } else {
        *error = type.isEmpty() ? QStringLiteral("缺少“type”") : QStringLiteral("不支持的类型“%1”").arg(type);
        return nullptr;
    }

    static const QRegularExpression idRe(QStringLiteral("^[a-z][a-z0-9_]{0,31}$"));
    if (!idRe.match(id).hasMatch())
        r.fail(QStringLiteral("“id”只能用小写字母、数字和下划线，以字母开头，最多 32 个字符"));
    else if (builtinIds().contains(id))
        r.fail(QStringLiteral("“%1”是板载功能的名称，请换一个 id").arg(id));
    if (name.isEmpty() || name.size() > 32)
        r.fail(QStringLiteral("“name”不能为空，最多 32 个字"));
    if (note.size() > 200)
        r.fail(QStringLiteral("“description”最多 200 个字"));
    if (!r.finish(error))
        return nullptr;

    result->id = id;
    result->name = name;
    if (!note.isEmpty())
        result->description += note;
    if (!pin.isEmpty()) {
        usedPins->insert(pin);
        result->location = QStringLiteral("%1 · 引脚 %2").arg(pin).arg(PinMap::find(pin)->header);
    }
    return result;
}

QStringList Peripherals::builtinIds()
{
    return { QStringLiteral("rgb_led"), QStringLiteral("volume"), QStringLiteral("brightness") };
}

std::unique_ptr<Peripheral> Peripherals::builtin(const QString &id, BoardIo *io)
{
    std::unique_ptr<Peripheral> result;
    if (id == QLatin1String("rgb_led")) {
        auto d = std::make_unique<RgbLed>();
        d->io = io;
        d->name = QStringLiteral("指示灯");
        d->description = QStringLiteral("设置开发板上的 RGB 指示灯颜色。");
        d->inputSchema = schema({ { "color", enumProperty({ "red", "green", "blue", "yellow", "cyan", "purple", "white", "off", "blink" },
                                                          QStringLiteral("颜色；off 关闭；blink 恢复默认闪烁")) } }, { "color" });
        result = std::move(d);
    } else if (id == QLatin1String("volume")) {
        auto d = std::make_unique<Volume>();
        d->io = io;
        d->name = QStringLiteral("音量");
        d->description = QStringLiteral("调节或查询系统音量。要相对调节时，先查询再设置。");
        d->inputSchema = schema({ { "percent", integerProperty(0, 100, QStringLiteral("音量百分比。") + kQueryHint) } });
        result = std::move(d);
    } else if (id == QLatin1String("brightness")) {
        auto d = std::make_unique<Brightness>();
        d->io = io;
        d->name = QStringLiteral("屏幕亮度");
        d->description = QStringLiteral("调节或查询屏幕亮度。要相对调节时，先查询再设置。");
        d->inputSchema = schema({ { "percent", integerProperty(Brightness::MinPercent, 100, QStringLiteral("亮度百分比。") + kQueryHint) } });
        result = std::move(d);
    } else {
        return nullptr;
    }
    result->id = id;
    result->typeText = QStringLiteral("板载");
    return result;
}

void Peripherals::openAudioPaths(BoardIo *io)
{
    const struct { const char *control; const char *off; const char *on; } paths[] = {
        { "Capture MIC Path", "MIC OFF", "Main Mic" },
        { "Playback Path", "OFF", "SPK" },
    };
    for (const auto &p : paths) {
        QByteArray output;
        QString error;
        const QString control = QLatin1String(p.control);
        if (!io->run("amixer", { "-c", "0", "sget", control }, &output, &error)) {
            qWarning("audio path '%s': %s", p.control, qPrintable(error));
            continue;
        }
        if (output.contains(QByteArray("Item0: '") + p.off + "'")
            && !io->run("amixer", { "-q", "-c", "0", "sset", control, QLatin1String(p.on) }, &output, &error))
            qWarning("audio path '%s': %s", p.control, qPrintable(error));
    }
}

QString Peripherals::formatValue(const QByteArray &data, const QString &format, double scale, double offset,
                                 const QString &unit, QString *error)
{
    if (format == QLatin1String("hex"))
        return QString::fromLatin1(data.toHex(' ').toUpper());
    if (format == QLatin1String("text"))
        return QString::fromUtf8(data).trimmed();

    const int size = formatSize(format);
    if (size == 0 || data.size() < size) {
        *error = QStringLiteral("设备返回的数据不够：需要 %1 字节，收到 %2 字节").arg(size).arg(data.size());
        return QString();
    }
    const bool little = format.endsWith(QLatin1String("le"));
    quint32 raw = 0;
    for (int i = 0; i < size; ++i)
        raw = (raw << 8) | quint8(data.at(little ? size - 1 - i : i));
    double value = raw;
    if (format.startsWith('i'))
        value = size == 1 ? double(qint8(raw)) : size == 2 ? double(qint16(raw)) : double(qint32(raw));
    value = value * scale + offset;
    const QString text = QString::number(std::round(value * 1000) / 1000, 'g', 10);
    return unit.isEmpty() ? text : text + ' ' + unit;
}
