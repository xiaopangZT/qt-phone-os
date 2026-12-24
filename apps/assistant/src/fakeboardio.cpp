#include "boardio.h"
#include "pinmap.h"

#include <QDir>
#include <QFile>

namespace {

class FakeLine : public GpioLine
{
public:
    FakeLine(std::shared_ptr<QMap<QString, bool>> levels, const QString &pin) : m_levels(std::move(levels)), m_pin(pin) {}
    bool get(bool *high, QString *) override { *high = m_levels->value(m_pin); return true; }
    bool set(bool high, QString *) override { m_levels->insert(m_pin, high); return true; }

private:
    std::shared_ptr<QMap<QString, bool>> m_levels;
    QString m_pin;
};

void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(path.section('/', 0, -2));
    QFile f(path);
    if (!f.exists() && f.open(QIODevice::WriteOnly))
        f.write(text);
}

} // namespace

FakeBoardIo::FakeBoardIo(const QString &rootDir) : m_root(rootDir)
{
    for (const char *color : { "r", "g", "b" }) {
        const QString led = rootDir + QStringLiteral("/sys/class/leds/rgb-led-") + QLatin1String(color);
        put(led + "/trigger", "none [timer]\n");
        put(led + "/brightness", "1\n");
    }
    put(rootDir + "/sys/class/backlight/fake/max_brightness", "255\n");
    put(rootDir + "/sys/class/backlight/fake/brightness", "128\n");
    for (const char *pwm : { "fe6f0000.pwm", "fe6f0010.pwm", "fe700020.pwm" }) {
        const QString channel = rootDir + QStringLiteral("/sys/devices/platform/%1/pwm/pwmchip1/pwm0").arg(QLatin1String(pwm));
        for (const char *file : { "period", "duty_cycle", "enable" })
            put(channel + '/' + QLatin1String(file), "0\n");
    }
}

std::unique_ptr<GpioLine> FakeBoardIo::openOutput(const QString &pin, bool offLevel, QString *error)
{
    if (!PinMap::find(pin)) {
        *error = PinMap::rejectReason(pin);
        return nullptr;
    }
    if (!levels->contains(pin))
        levels->insert(pin, offLevel);
    return std::make_unique<FakeLine>(levels, pin);
}

std::unique_ptr<GpioLine> FakeBoardIo::openInput(const QString &pin, GpioPull pull, QString *error)
{
    return openOutput(pin, pull == GpioPull::Up, error);
}

bool FakeBoardIo::i2c(int, int, const QByteArray &write, int, int readLength, QByteArray *read, QString *)
{
    lastWrite = write;
    *read = busReply.leftJustified(readLength, '\0', true);
    return true;
}

bool FakeBoardIo::spi(int, int, const QByteArray &write, int, int readLength, QByteArray *read, QString *error)
{
    return i2c(0, 0, write, 0, readLength, read, error);
}

bool FakeBoardIo::uart(int, const QByteArray &write, int, int readLength, int, QByteArray *read, QString *error)
{
    return i2c(0, 0, write, 0, readLength, read, error);
}

bool FakeBoardIo::run(const QString &program, const QStringList &arguments, QByteArray *output, QString *error)
{
    if (program != QLatin1String("pactl")) {
        *error = QStringLiteral("仿真环境没有 %1").arg(program);
        return false;
    }
    if (arguments.value(0) == QLatin1String("set-sink-volume"))
        volume = arguments.value(2).chopped(1).toInt();
    *output = "Volume: front-left: 1 / " + QByteArray::number(volume) + "% / 0 dB";
    return true;
}
