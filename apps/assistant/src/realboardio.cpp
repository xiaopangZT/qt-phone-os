#include "boardio.h"
#include "pinmap.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QThread>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/gpio.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <linux/spi/spidev.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace {

class Fd
{
public:
    explicit Fd(int fd = -1) : m_fd(fd) {}
    ~Fd() { if (m_fd >= 0) ::close(m_fd); }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    operator int() const { return m_fd; }
    int take() { const int fd = m_fd; m_fd = -1; return fd; }

private:
    int m_fd;
};

bool fail(QString *error, const QString &what)
{
    *error = QStringLiteral("%1：%2").arg(what, QString::fromLocal8Bit(strerror(errno)));
    return false;
}

class ChardevLine : public GpioLine
{
public:
    explicit ChardevLine(int fd) : m_fd(fd) {}

    bool get(bool *high, QString *error) override
    {
        gpio_v2_line_values values {};
        values.mask = 1;
        if (ioctl(m_fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &values) < 0)
            return fail(error, QStringLiteral("读取引脚失败"));
        *high = values.bits & 1;
        return true;
    }
    bool set(bool high, QString *error) override
    {
        gpio_v2_line_values values {};
        values.mask = 1;
        values.bits = high ? 1 : 0;
        if (ioctl(m_fd, GPIO_V2_LINE_SET_VALUES_IOCTL, &values) < 0)
            return fail(error, QStringLiteral("写引脚失败"));
        return true;
    }

private:
    Fd m_fd;
};

// 申请一条线。flags 为 0 时保持原来的方向，只用来读当前电平。
int requestLine(int chip, int line, quint64 flags, bool high, QString *error)
{
    gpio_v2_line_request request {};
    request.offsets[0] = quint32(line);
    request.num_lines = 1;
    request.config.flags = flags;
    strncpy(request.consumer, "phone-assistant", sizeof(request.consumer) - 1);
    if (flags & GPIO_V2_LINE_FLAG_OUTPUT) {
        request.config.num_attrs = 1;
        request.config.attrs[0].mask = 1;
        request.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
        request.config.attrs[0].attr.values = high ? 1 : 0;
    }
    if (ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &request) < 0) {
        fail(error, QStringLiteral("申请引脚失败"));
        return -1;
    }
    return request.fd;
}

int openChip(const QString &pin, int *line, QString *error)
{
    int bank = 0;
    if (!PinMap::find(pin) || !PinMap::parse(pin, &bank, line)) {
        *error = PinMap::rejectReason(pin);
        return -1;
    }
    const int fd = ::open(qPrintable(QStringLiteral("/dev/gpiochip%1").arg(bank)), O_RDWR | O_CLOEXEC);
    if (fd < 0)
        fail(error, QStringLiteral("打不开 gpiochip%1").arg(bank));
    return fd;
}

} // namespace

std::unique_ptr<GpioLine> RealBoardIo::openOutput(const QString &pin, bool offLevel, QString *error)
{
    int line = 0;
    Fd chip(openChip(pin, &line, error));
    if (chip < 0)
        return nullptr;

    bool level = offLevel;
    gpio_v2_line_info info {};
    info.offset = quint32(line);
    if (ioctl(chip, GPIO_V2_GET_LINEINFO_IOCTL, &info) == 0 && (info.flags & GPIO_V2_LINE_FLAG_OUTPUT)
        && !(info.flags & GPIO_V2_LINE_FLAG_USED)) {
        const int fd = requestLine(chip, line, 0, false, error);
        if (fd < 0)
            return nullptr;
        ChardevLine current(fd);
        if (!current.get(&level, error))
            return nullptr;
    }
    const int fd = requestLine(chip, line, GPIO_V2_LINE_FLAG_OUTPUT, level, error);
    return fd < 0 ? nullptr : std::make_unique<ChardevLine>(fd);
}

std::unique_ptr<GpioLine> RealBoardIo::openInput(const QString &pin, GpioPull pull, QString *error)
{
    int line = 0;
    Fd chip(openChip(pin, &line, error));
    if (chip < 0)
        return nullptr;
    quint64 flags = GPIO_V2_LINE_FLAG_INPUT;
    flags |= pull == GpioPull::Up ? GPIO_V2_LINE_FLAG_BIAS_PULL_UP
           : pull == GpioPull::Down ? GPIO_V2_LINE_FLAG_BIAS_PULL_DOWN
                                    : GPIO_V2_LINE_FLAG_BIAS_DISABLED;
    const int fd = requestLine(chip, line, flags, false, error);
    return fd < 0 ? nullptr : std::make_unique<ChardevLine>(fd);
}

bool RealBoardIo::i2c(int bus, int address, const QByteArray &write, int delayMs, int readLength,
                      QByteArray *read, QString *error)
{
    Fd fd(::open(qPrintable(QStringLiteral("/dev/i2c-%1").arg(bus)), O_RDWR | O_CLOEXEC));
    if (fd < 0)
        return fail(error, QStringLiteral("打不开 I2C%1").arg(bus));
    // 只为检查：地址已被内核驱动使用时返回 EBUSY，这时不能再去访问
    if (ioctl(fd, I2C_SLAVE, address) < 0)
        return fail(error, QStringLiteral("I2C 地址不可用"));

    QByteArray out = write;
    QByteArray in(readLength, '\0');
    i2c_msg messages[2] = {};
    int count = 0;
    if (!out.isEmpty())
        messages[count++] = { quint16(address), 0, quint16(out.size()), reinterpret_cast<__u8 *>(out.data()) };
    if (readLength > 0)
        messages[count++] = { quint16(address), I2C_M_RD, quint16(readLength), reinterpret_cast<__u8 *>(in.data()) };

    // 不需要等待时写和读合成一次传输（repeated start），否则分两次
    const bool split = count == 2 && delayMs > 0;
    i2c_rdwr_ioctl_data data { messages, quint32(split ? 1 : count) };
    if (ioctl(fd, I2C_RDWR, &data) < 0)
        return fail(error, QStringLiteral("I2C 设备没有响应"));
    if (split) {
        QThread::msleep(ulong(delayMs));
        data = { messages + 1, 1 };
        if (ioctl(fd, I2C_RDWR, &data) < 0)
            return fail(error, QStringLiteral("I2C 设备没有响应"));
    }
    *read = in;
    return true;
}

bool RealBoardIo::spi(int mode, int speedHz, const QByteArray &write, int delayMs, int readLength,
                      QByteArray *read, QString *error)
{
    Fd fd(::open("/dev/spidev3.0", O_RDWR | O_CLOEXEC));
    if (fd < 0)
        return fail(error, QStringLiteral("打不开 SPI3"));
    quint8 spiMode = quint8(mode);
    if (ioctl(fd, SPI_IOC_WR_MODE, &spiMode) < 0)
        return fail(error, QStringLiteral("设置 SPI 模式失败"));

    QByteArray in(readLength, '\0');
    spi_ioc_transfer transfers[2] = {};
    int count = 0;
    if (!write.isEmpty()) {
        transfers[count].tx_buf = quint64(quintptr(write.constData()));
        transfers[count].len = quint32(write.size());
        transfers[count++].speed_hz = quint32(speedHz);
    }
    if (readLength > 0) {
        transfers[count].rx_buf = quint64(quintptr(in.data()));
        transfers[count].len = quint32(readLength);
        transfers[count++].speed_hz = quint32(speedHz);
    }
    const bool split = count == 2 && delayMs > 0;
    if (ioctl(fd, count == 2 && !split ? SPI_IOC_MESSAGE(2) : SPI_IOC_MESSAGE(1), transfers) < 0)
        return fail(error, QStringLiteral("SPI 传输失败"));
    if (split) {
        QThread::msleep(ulong(delayMs));
        if (ioctl(fd, SPI_IOC_MESSAGE(1), transfers + 1) < 0)
            return fail(error, QStringLiteral("SPI 传输失败"));
    }
    *read = in;
    return true;
}

bool RealBoardIo::uart(int baud, const QByteArray &write, int delayMs, int readLength, int timeoutMs,
                       QByteArray *read, QString *error)
{
    static const QMap<int, speed_t> speeds {
        { 1200, B1200 }, { 2400, B2400 }, { 4800, B4800 }, { 9600, B9600 }, { 19200, B19200 },
        { 38400, B38400 }, { 57600, B57600 }, { 115200, B115200 }, { 230400, B230400 }, { 460800, B460800 },
        { 921600, B921600 },
    };
    if (!speeds.contains(baud)) {
        *error = QStringLiteral("不支持的波特率 %1").arg(baud);
        return false;
    }
    Fd fd(::open("/dev/ttyS3", O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC));
    if (fd < 0)
        return fail(error, QStringLiteral("打不开 UART3"));
    termios tio {};
    if (tcgetattr(fd, &tio) < 0)
        return fail(error, QStringLiteral("读取串口参数失败"));
    cfmakeraw(&tio);
    tio.c_cflag |= CLOCAL | CREAD;
    tio.c_cflag &= ~tcflag_t(CSTOPB | CRTSCTS);
    cfsetspeed(&tio, speeds.value(baud));
    if (tcsetattr(fd, TCSANOW, &tio) < 0)
        return fail(error, QStringLiteral("设置串口参数失败"));
    tcflush(fd, TCIFLUSH);  // 丢掉上次剩下的数据

    int written = 0;
    QElapsedTimer clock;
    clock.start();
    while (written < write.size()) {
        const ssize_t n = ::write(fd, write.constData() + written, size_t(write.size() - written));
        if (n > 0) {
            written += int(n);
            continue;
        }
        if (n < 0 && errno != EAGAIN && errno != EINTR)
            return fail(error, QStringLiteral("写串口失败"));
        pollfd p { fd, POLLOUT, 0 };
        if (clock.elapsed() > 2000 || ::poll(&p, 1, 500) < 0) {
            *error = QStringLiteral("写串口超时");
            return false;
        }
    }
    tcdrain(fd);
    if (delayMs > 0)
        QThread::msleep(ulong(delayMs));

    read->clear();
    clock.restart();
    while (read->size() < readLength) {
        const qint64 left = timeoutMs - clock.elapsed();
        if (left <= 0)
            break;
        pollfd p { fd, POLLIN, 0 };
        if (::poll(&p, 1, int(left)) <= 0)
            continue;
        char buffer[256];
        const ssize_t n = ::read(fd, buffer, size_t(qMin(int(sizeof buffer), readLength - read->size())));
        if (n > 0)
            read->append(buffer, int(n));
        else if (n < 0 && errno != EAGAIN && errno != EINTR)
            return fail(error, QStringLiteral("读串口失败"));
    }
    if (readLength > 0 && read->isEmpty()) {
        *error = QStringLiteral("串口设备没有响应");
        return false;
    }
    return true;
}

bool RealBoardIo::run(const QString &program, const QStringList &arguments, QByteArray *output, QString *error)
{
    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));  // 输出要解析，固定成英文
    process.setProcessEnvironment(env);
    process.start(program, arguments, QIODevice::ReadOnly);
    if (!process.waitForFinished(3000)) {
        *error = QStringLiteral("%1 运行失败：%2").arg(program, process.errorString());
        process.kill();
        process.waitForFinished(500);
        return false;
    }
    *output = process.readAllStandardOutput();
    if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0)
        return true;
    *error = QStringLiteral("%1 失败：%2").arg(program, QString::fromLocal8Bit(process.readAllStandardError()).trimmed());
    return false;
}
