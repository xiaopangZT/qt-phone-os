#pragma once

#include "peripheral.h"

#include <QJsonObject>
#include <QVector>

#include <functional>

class ToolProvider
{
public:
    virtual ~ToolProvider() = default;
    virtual QVector<ToolInfo> tools() const = 0;
    virtual void callTool(const QString &name, const QJsonObject &arguments, std::function<void(ToolResult)> done) = 0;
};

// 设备端 MCP 服务：处理一条 JSON-RPC 请求。协议见小智的 mcp-protocol.md。
// 同时支持 2024-11-05（initialize）和 2026-07-28（每个请求带 _meta），逐个请求判断。
class McpServer
{
public:
    static constexpr int MaxListBytes = 8000;  // tools/list 每页的上限，和官方固件一致

    McpServer(ToolProvider *provider, const QString &name, const QString &version);

    // reply 最多调用一次；通知没有回复。工具调用是异步的。
    void handle(const QJsonObject &payload, std::function<void(QJsonObject)> reply);

    // 不为空时拒绝所有工具调用（用户取消了这次录音）
    void setBlocked(const QString &reason) { m_blocked = reason; }

    // 按工具的 inputSchema 检查参数，返回错误说明，合格返回空
    static QString checkArguments(const QJsonObject &schema, const QJsonObject &arguments);

private:
    QJsonObject serverInfo() const;
    ToolProvider *m_provider;
    QString m_name, m_version, m_blocked;
};
