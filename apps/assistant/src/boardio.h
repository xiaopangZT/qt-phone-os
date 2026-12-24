#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>

#include <memory>

// 一个已申请的 GPIO。电平是物理电平，active_low 由上层处理。析构时释放。
class GpioLine
{
public:
    virtual ~GpioLine() = default;
    virtual bool get(bool *high, QString *error) = 0;
    virtual bool set(bool high, QString *error) = 0;
};

enum class GpioPull { None, Up, Down };

// 硬件访问接口。只在外设工作线程里调用，允许短时间阻塞。
class BoardIo
{
public:
    virtual ~BoardIo() = default;

    // 该脚已经是输出时沿用当前电平，否则以 offLevel 开始输出
    virtual std::unique_ptr<GpioLine> openOutput(const QString &pin, bool offLevel, QString *error) = 0;
    virtual std::unique_ptr<GpioLine> openInput(const QString &pin, GpioPull pull, QString *error) = 0;

    // write、readLength 至少有一个不为空；delayMs 是写完到读之间的等待
    virtual bool i2c(int bus, int address, const QByteArray &write, int delayMs, int readLength,
                     QByteArray *read, QString *error) = 0;
    virtual bool spi(int mode, int speedHz, const QByteArray &write, int delayMs, int readLength,
                     QByteArray *read, QString *error) = 0;
    // 读满 readLength 或到 timeoutMs 为止；一个字节都没读到算失败
    virtual bool uart(int baud, const QByteArray &write, int delayMs, int readLength, int timeoutMs,
                      QByteArray *read, QString *error) = 0;

    // 运行系统命令（pactl、amixer），返回标准输出
    virtual bool run(const QString &program, const QStringList &arguments, QByteArray *output, QString *error) = 0;

    // /sys 所在的根目录，真板子上是 "/"
    virtual QString root() const = 0;
};

class RealBoardIo : public BoardIo
{
public:
    std::unique_ptr<GpioLine> openOutput(const QString &pin, bool offLevel, QString *error) override;
    std::unique_ptr<GpioLine> openInput(const QString &pin, GpioPull pull, QString *error) override;
    bool i2c(int bus, int address, const QByteArray &write, int delayMs, int readLength,
             QByteArray *read, QString *error) override;
    bool spi(int mode, int speedHz, const QByteArray &write, int delayMs, int readLength,
             QByteArray *read, QString *error) override;
    bool uart(int baud, const QByteArray &write, int delayMs, int readLength, int timeoutMs,
              QByteArray *read, QString *error) override;
    bool run(const QString &program, const QStringList &arguments, QByteArray *output, QString *error) override;
    QString root() const override { return QStringLiteral("/"); }
};

// 宿主机仿真和测试：GPIO、总线都在内存里，sysfs 用 rootDir 下的普通文件。
class FakeBoardIo : public BoardIo
{
public:
    explicit FakeBoardIo(const QString &rootDir);  // 建好 LED、背光、PWM 的假目录

    std::unique_ptr<GpioLine> openOutput(const QString &pin, bool offLevel, QString *error) override;
    std::unique_ptr<GpioLine> openInput(const QString &pin, GpioPull pull, QString *error) override;
    bool i2c(int bus, int address, const QByteArray &write, int delayMs, int readLength,
             QByteArray *read, QString *error) override;
    bool spi(int mode, int speedHz, const QByteArray &write, int delayMs, int readLength,
             QByteArray *read, QString *error) override;
    bool uart(int baud, const QByteArray &write, int delayMs, int readLength, int timeoutMs,
              QByteArray *read, QString *error) override;
    bool run(const QString &program, const QStringList &arguments, QByteArray *output, QString *error) override;
    QString root() const override { return m_root; }

    std::shared_ptr<QMap<QString, bool>> levels = std::make_shared<QMap<QString, bool>>();
    QByteArray busReply = QByteArray::fromHex("0190");
    QByteArray lastWrite;
    int volume = 50;

private:
    QString m_root;
};
