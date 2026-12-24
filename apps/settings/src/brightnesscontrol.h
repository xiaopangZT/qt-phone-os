#pragma once

#include <QObject>
#include <QString>

class BootRestore;

// 屏幕亮度：读写 <root>/sys/class/backlight/<第一个设备>/brightness。
// 绝不碰 bl_power，亮度也不低于 MinPercent（DSI 面板关掉后点不亮，见 CLAUDE.md）。
class BrightnessControl : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ isAvailable NOTIFY changed)
    Q_PROPERTY(int percent READ percent WRITE setPercent NOTIFY changed)
    Q_PROPERTY(int minimum READ minimum CONSTANT)
    Q_PROPERTY(QString reason READ reason NOTIFY changed)

public:
    static constexpr int MinPercent = 5;

    BrightnessControl(const QString &root, BootRestore *restore, QObject *parent = nullptr);

    bool isAvailable() const { return m_reason.isEmpty(); }
    int percent() const { return m_percent; }
    int minimum() const { return MinPercent; }
    QString reason() const { return m_reason; }  // 不可用的原因
    void setPercent(int percent);
    Q_INVOKABLE void save();  // 松手时调用：记下来供开机恢复

signals:
    void changed();

private:
    BootRestore *m_restore;
    QString m_file;
    QString m_reason;
    int m_max = 0;
    int m_percent = 100;
};
