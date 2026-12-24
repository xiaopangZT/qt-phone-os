#pragma once

#include "mcpserver.h"
#include "peripheral.h"

#include <QObject>
#include <QThread>
#include <QVariantList>

class BoardIo;

// 读取 peripherals.json，在工作线程里打开外设并执行工具调用。对外的方法都在主线程调用。
class PeripheralManager : public QObject, public ToolProvider
{
    Q_OBJECT
    // 每项：name、type、location、error（为空表示可用）
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(QString fileError READ fileError NOTIFY changed)
    Q_PROPERTY(QString path READ path CONSTANT)

public:
    // 文件不存在时写入 defaultConfig
    PeripheralManager(std::unique_ptr<BoardIo> io, const QString &path, const QByteArray &defaultConfig, QObject *parent = nullptr);
    ~PeripheralManager() override;  // 关闭 on_exit 为 off 的外设

    QVariantList items() const { return m_items; }
    QString fileError() const { return m_fileError; }
    QString path() const { return m_path; }

    QVector<ToolInfo> tools() const override { return m_tools; }
    void callTool(const QString &name, const QJsonObject &arguments, std::function<void(ToolResult)> done) override;

    Q_INVOKABLE void reload();

signals:
    void changed();
    void reloaded();
    void toolFinished(const QString &peripheral, const QString &summary, bool ok);

private:
    struct Loaded
    {
        QVariantList items;
        QVector<ToolInfo> tools;
        QString error;
    };
    Loaded load();  // 工作线程

    QString m_path;
    QVariantList m_items;
    QVector<ToolInfo> m_tools;
    QString m_fileError;

    // 以下只在工作线程里访问
    std::unique_ptr<BoardIo> m_io;
    std::vector<std::unique_ptr<Peripheral>> m_devices;

    QThread m_thread;
    QObject *m_worker;
};
