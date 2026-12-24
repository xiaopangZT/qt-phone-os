#include "mcpserver.h"

#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>

#include <cmath>

namespace {

const QString kModern = QStringLiteral("2026-07-28");
const QString kLegacy = QStringLiteral("2024-11-05");
const QString kVersionKey = QStringLiteral("io.modelcontextprotocol/protocolVersion");
const QString kCapabilitiesKey = QStringLiteral("io.modelcontextprotocol/clientCapabilities");
const QString kClientInfoKey = QStringLiteral("io.modelcontextprotocol/clientInfo");
const QString kServerInfoKey = QStringLiteral("io.modelcontextprotocol/serverInfo");

bool isInteger(const QJsonValue &v)
{
    const double d = v.toDouble(std::nan(""));
    return v.isDouble() && d == std::floor(d) && std::fabs(d) <= 9007199254740991.0;
}

QJsonObject envelope(const QJsonValue &id)
{
    return { { "jsonrpc", "2.0" }, { "id", id } };
}
QJsonObject errorReply(const QJsonValue &id, int code, const QString &message, const QJsonObject &data = {})
{
    QJsonObject error { { "code", code }, { "message", message } };
    if (!data.isEmpty())
        error.insert("data", data);
    QJsonObject reply = envelope(id);
    reply.insert("error", error);
    return reply;
}

} // namespace

McpServer::McpServer(ToolProvider *provider, const QString &name, const QString &version)
    : m_provider(provider)
    , m_name(name)
    , m_version(version)
{
}

QJsonObject McpServer::serverInfo() const
{
    return { { "name", m_name }, { "version", m_version } };
}

QString McpServer::checkArguments(const QJsonObject &schema, const QJsonObject &arguments)
{
    const QJsonObject properties = schema.value("properties").toObject();
    for (const QJsonValue &key : schema.value("required").toArray())
        if (!arguments.contains(key.toString()))
            return QStringLiteral("Missing argument: %1").arg(key.toString());
    for (auto it = arguments.begin(); it != arguments.end(); ++it) {
        if (!properties.contains(it.key()))
            return QStringLiteral("Unknown argument: %1").arg(it.key());
        const QJsonObject p = properties.value(it.key()).toObject();
        const QString type = p.value("type").toString();
        const QJsonValue v = it.value();
        if (type == QLatin1String("integer")
            && (!isInteger(v) || v.toDouble() < p.value("minimum").toDouble() || v.toDouble() > p.value("maximum").toDouble()))
            return QStringLiteral("Argument %1 must be an integer from %2 to %3")
                .arg(it.key()).arg(p.value("minimum").toInt()).arg(p.value("maximum").toInt());
        if (type == QLatin1String("string") && (!v.isString() || !p.value("enum").toArray().contains(v)))
            return QStringLiteral("Argument %1 has an unsupported value").arg(it.key());
    }
    return QString();
}

void McpServer::handle(const QJsonObject &payload, std::function<void(QJsonObject)> reply)
{
    const QJsonValue id = payload.value("id");
    const QString method = payload.value("method").toString();
    if (method.isEmpty() && (payload.contains("result") || payload.contains("error")))
        return;  // 对方的回复；我们不发请求，忽略
    const bool validId = id.isString() || isInteger(id);
    if (payload.value("jsonrpc").toString() != QLatin1String("2.0") || method.isEmpty() || (payload.contains("id") && !validId)) {
        reply(errorReply(validId ? id : QJsonValue(), -32600, QStringLiteral("Invalid request")));
        return;
    }
    qInfo().noquote() << "mcp request:" << method << payload.value("params").toObject().value("name").toString();
    if (!payload.contains("id"))
        return;  // 通知（如 notifications/initialized）

    const QJsonValue rawParams = payload.value("params");
    if (!rawParams.isUndefined() && !rawParams.isObject()) {
        reply(errorReply(id, -32602, QStringLiteral("params must be an object")));
        return;
    }
    const QJsonObject params = rawParams.toObject();
    const QJsonObject meta = params.value("_meta").toObject();
    const bool modern = method == QLatin1String("server/discover") || meta.contains(kVersionKey)
        || meta.contains(kCapabilitiesKey) || meta.contains(kClientInfoKey);
    if (modern) {
        if (!meta.value(kVersionKey).isString() || !meta.value(kCapabilitiesKey).isObject()) {
            reply(errorReply(id, -32602, QStringLiteral("Missing protocolVersion or clientCapabilities in _meta")));
            return;
        }
        const QString requested = meta.value(kVersionKey).toString();
        if (requested != kModern) {
            reply(errorReply(id, -32022, QStringLiteral("Unsupported protocol version"),
                             { { "supported", QJsonArray { kModern, kLegacy } }, { "requested", requested } }));
            return;
        }
    }
    const QJsonObject info = serverInfo();
    const auto succeed = [=](QJsonObject result) {
        if (modern) {
            result.insert("resultType", "complete");
            result.insert("_meta", QJsonObject { { kServerInfoKey, info } });
        }
        QJsonObject message = envelope(id);
        message.insert("result", result);
        return message;
    };

    if (method == QLatin1String("server/discover")) {
        reply(succeed({ { "supportedVersions", QJsonArray { kModern, kLegacy } },
                        { "capabilities", QJsonObject { { "tools", QJsonObject() } } },
                        { "ttlMs", 60000 }, { "cacheScope", "private" } }));
    } else if (method == QLatin1String("initialize") && !modern) {
        reply(succeed({ { "protocolVersion", kLegacy },
                        { "capabilities", QJsonObject { { "tools", QJsonObject() } } },
                        { "serverInfo", info } }));
    } else if (method == QLatin1String("ping") && !modern) {
        reply(succeed({}));
    } else if (method == QLatin1String("tools/list")) {
        // 游标就是下一页第一个工具的名称
        const QVector<ToolInfo> tools = m_provider->tools();
        const QString cursor = params.value("cursor").toString();
        int i = 0;
        if (!cursor.isEmpty()) {
            while (i < tools.size() && tools.at(i).name != cursor)
                ++i;
            if (i == tools.size()) {
                reply(errorReply(id, -32602, QStringLiteral("Invalid cursor")));
                return;
            }
        }
        QJsonObject result;
        if (modern) {
            result.insert("ttlMs", 60000);
            result.insert("cacheScope", "private");
        }
        QJsonArray page;
        QJsonObject message;
        for (; i < tools.size(); ++i) {
            QJsonArray next = page;
            next.append(QJsonObject { { "name", tools.at(i).name }, { "description", tools.at(i).description },
                                      { "inputSchema", tools.at(i).inputSchema } });
            QJsonObject trial = result;
            trial.insert("tools", next);
            // 给 nextCursor 留出位置，这样加上游标后仍不超过上限
            if (!page.isEmpty() && QJsonDocument(succeed(trial)).toJson(QJsonDocument::Compact).size() > MaxListBytes - 80) {
                result.insert("nextCursor", tools.at(i).name);
                break;
            }
            page = next;
        }
        result.insert("tools", page);
        qInfo() << "mcp tools listed:" << page.size() << "of" << tools.size();
        reply(succeed(result));
    } else if (method == QLatin1String("tools/call")) {
        const QString name = params.value("name").toString();
        const QJsonValue arguments = params.value("arguments");
        const ToolInfo *tool = nullptr;
        const QVector<ToolInfo> tools = m_provider->tools();
        for (const ToolInfo &t : tools)
            if (t.name == name)
                tool = &t;
        QString problem;
        if (!tool)
            problem = QStringLiteral("Unknown tool: %1").arg(name);
        else if (!arguments.isUndefined() && !arguments.isNull() && !arguments.isObject())
            problem = QStringLiteral("arguments must be an object");
        else
            problem = checkArguments(tool->inputSchema, arguments.toObject());
        if (!problem.isEmpty()) {
            reply(errorReply(id, -32602, problem));
            return;
        }
        const auto finish = [=](const ToolResult &result) {
            if (!result.ok && !modern) {
                reply(errorReply(id, -32603, result.text));
                return;
            }
            reply(succeed({ { "content", QJsonArray { QJsonObject { { "type", "text" }, { "text", result.text } } } },
                            { "isError", !result.ok } }));
        };
        if (m_blocked.isEmpty())
            m_provider->callTool(name, arguments.toObject(), finish);
        else
            finish(ToolResult::failure(m_blocked));
    } else {
        reply(errorReply(id, -32601, QStringLiteral("Unknown method: %1").arg(method)));
    }
}
