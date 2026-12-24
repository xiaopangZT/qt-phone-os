#include "pinmap.h"

#include <QRegularExpression>

namespace {

const PinInfo kFree[] = {
    { "GPIO1_A4", 7, nullptr },   { "GPIO3_A1", 11, nullptr },  { "GPIO3_C4", 12, "fe700020.pwm" },
    { "GPIO3_A2", 13, nullptr },  { "GPIO3_A3", 15, nullptr },  { "GPIO3_A4", 16, nullptr },
    { "GPIO3_A5", 18, nullptr },  { "GPIO3_A6", 22, nullptr },  { "GPIO3_A7", 26, nullptr },
    { "GPIO3_B0", 29, nullptr },  { "GPIO3_C2", 31, nullptr },  { "GPIO3_B1", 33, "fe6f0000.pwm" },
    { "GPIO3_B2", 35, "fe6f0010.pwm" }, { "GPIO3_C3", 36, nullptr }, { "GPIO0_B7", 37, nullptr },
    { "GPIO3_B3", 38, nullptr },  { "GPIO3_B4", 40, nullptr },
};

struct Used { const char *name; const char *by; };
const Used kUsed[] = {
    { "GPIO0_B6", "I2C2" }, { "GPIO0_B5", "I2C2" }, { "GPIO3_B6", "I2C3" }, { "GPIO3_B5", "I2C3" },
    { "GPIO3_B7", "UART3" }, { "GPIO3_C0", "UART3" }, { "GPIO4_C2", "SPI3" }, { "GPIO4_C3", "SPI3" },
    { "GPIO4_C5", "SPI3" }, { "GPIO4_C6", "SPI3" }, { "GPIO3_C5", "红外接收" },
};

} // namespace

const PinInfo *PinMap::find(const QString &name)
{
    for (const PinInfo &pin : kFree)
        if (name == QLatin1String(pin.name))
            return &pin;
    return nullptr;
}

QString PinMap::rejectReason(const QString &name)
{
    if (find(name))
        return QString();
    int bank, line;
    if (!parse(name, &bank, &line))
        return QStringLiteral("引脚“%1”写法不对，应类似 GPIO3_A1").arg(name);
    for (const Used &pin : kUsed)
        if (name == QLatin1String(pin.name))
            return QStringLiteral("%1 已被系统的 %2 占用").arg(name, QString::fromUtf8(pin.by));
    return QStringLiteral("%1 不在 40 针排针上，不允许使用").arg(name);
}

bool PinMap::parse(const QString &name, int *bank, int *line)
{
    static const QRegularExpression re(QStringLiteral("^GPIO([0-4])_([A-D])([0-7])$"));
    const QRegularExpressionMatch m = re.match(name);
    if (!m.hasMatch())
        return false;
    *bank = m.captured(1).toInt();
    *line = (m.captured(2).at(0).unicode() - 'A') * 8 + m.captured(3).toInt();
    return true;
}
