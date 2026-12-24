#include "brightnesscontrol.h"

#include "bootrestore.h"

#include <QDir>
#include <QFile>

static int readInt(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed().toInt() : -1;
}

BrightnessControl::BrightnessControl(const QString &root, BootRestore *restore, QObject *parent)
    : QObject(parent)
    , m_restore(restore)
{
    const QDir dir(QDir(root).filePath(QStringLiteral("sys/class/backlight")));
    const QStringList devices = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    if (devices.isEmpty()) {
        m_reason = QStringLiteral("此设备的屏幕没有可调节的背光");
        return;
    }
    const QString device = dir.filePath(devices.first());
    m_file = device + QStringLiteral("/brightness");
    m_max = readInt(device + QStringLiteral("/max_brightness"));
    const int value = readInt(m_file);
    if (m_max <= 0 || value < 0) {
        m_reason = QStringLiteral("读取不到背光信息");
        return;
    }
    QFile f(m_file);
    if (!f.open(QIODevice::WriteOnly)) {
        m_reason = QStringLiteral("没有调节背光的权限");
        return;
    }
    m_percent = qBound(MinPercent, qRound(value * 100.0 / m_max), 100);
}

void BrightnessControl::setPercent(int percent)
{
    percent = qBound(MinPercent, percent, 100);
    if (!isAvailable() || percent == m_percent)
        return;
    const QByteArray raw = QByteArray::number(qMax(1, qRound(percent * m_max / 100.0)));
    QFile f(m_file);
    if (f.open(QIODevice::WriteOnly) && f.write(raw + '\n') > 0 && f.flush())
        m_percent = percent;
    else
        m_reason = QStringLiteral("写入背光失败：%1").arg(f.errorString());
    emit changed();
}

void BrightnessControl::save()
{
    if (isAvailable() && m_restore)
        m_restore->set(QStringLiteral("brightness_percent"), QString::number(m_percent));
}
