#pragma once

#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QVector>

#include <memory>

class BoardIo;

struct ToolResult
{
    bool ok = false;
    QString text;     // 给大模型看
    QString summary;  // 显示在对话区，例如“台灯 · 已打开”

    static ToolResult success(const QString &text, const QString &summary) { return { true, text, summary }; }
    static ToolResult failure(const QString &error) { return { false, error, error }; }
};

// 一个 MCP 工具的描述。和设备对象分开，可以跨线程复制。
struct ToolInfo
{
    QString name;  // self.<id>
    QString description;
    QJsonObject inputSchema;
};

// 一个外设对应一个 MCP 工具。所有方法都在外设工作线程里调用。
class Peripheral
{
public:
    virtual ~Peripheral() = default;

    virtual bool open(QString *error) = 0;
    virtual ToolResult call(const QJsonObject &arguments) = 0;
    virtual void turnOff() {}

    QString toolName() const { return QStringLiteral("self.") + id; }
    ToolInfo tool() const { return { toolName(), description, inputSchema }; }

    QString id;
    QString name;
    QString description;
    QString location;  // 引脚或总线，显示在设置页
    QString typeText;
    QJsonObject inputSchema;
    bool offOnExit = false;
};

namespace Peripherals {

// 解析一条配置。失败返回空，error 说明原因。usedPins 记录已被占用的引脚，成功时加入。
std::unique_ptr<Peripheral> fromJson(const QJsonObject &config, BoardIo *io, QSet<QString> *usedPins, QString *error);

// 板载功能：rgb_led、volume、brightness
QStringList builtinIds();
std::unique_ptr<Peripheral> builtin(const QString &id, BoardIo *io);

// 声卡通路：录音和放音前需要打开。没有对应控件时什么都不做。
void openAudioPaths(BoardIo *io);

// 按 format 把读到的字节换算成文字，见 README 的格式表
QString formatValue(const QByteArray &data, const QString &format, double scale, double offset,
                    const QString &unit, QString *error);

} // namespace Peripherals
