#include "peripheralmanager.h"

#include "boardio.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

PeripheralManager::PeripheralManager(std::unique_ptr<BoardIo> io, const QString &path, const QByteArray &defaultConfig, QObject *parent)
    : QObject(parent)
    , m_path(path)
    , m_io(std::move(io))
    , m_worker(new QObject)
{
    if (!QFile::exists(path)) {
        QDir().mkpath(path.section('/', 0, -2));
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(defaultConfig) < 0 || !f.commit())
            qWarning() << "cannot create" << path << f.errorString();
    }
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
    QMetaObject::invokeMethod(m_worker, [this] { Peripherals::openAudioPaths(m_io.get()); }, Qt::QueuedConnection);
    reload();
}

PeripheralManager::~PeripheralManager()
{
    QMetaObject::invokeMethod(m_worker, [this] {
        for (const auto &device : m_devices)
            if (device->offOnExit)
                device->turnOff();
        m_devices.clear();
    }, Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
}

void PeripheralManager::reload()
{
    QMetaObject::invokeMethod(m_worker, [this] {
        const Loaded loaded = load();
        QMetaObject::invokeMethod(this, [this, loaded] {
            m_items = loaded.items;
            m_tools = loaded.tools;
            m_fileError = loaded.error;
            emit changed();
            emit reloaded();
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}

PeripheralManager::Loaded PeripheralManager::load()
{
    Loaded result;
    m_devices.clear();  // 先释放引脚，再重新申请

    QJsonObject root;
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly)) {
        result.error = QStringLiteral("读不到配置文件：%1").arg(f.errorString());
    } else {
        const QByteArray text = f.readAll();
        QJsonParseError parse;
        const QJsonDocument doc = QJsonDocument::fromJson(text, &parse);
        if (parse.error != QJsonParseError::NoError)
            result.error = QStringLiteral("第 %1 行附近有语法错误：%2").arg(text.left(parse.offset).count('\n') + 1).arg(parse.errorString());
        else if (!doc.isObject() || (doc.object().contains("devices") && !doc.object().value("devices").isArray()))
            result.error = QStringLiteral("最外层应为对象，其中“devices”是数组");
        else
            root = doc.object();
    }

    const auto add = [&](std::unique_ptr<Peripheral> device, const QString &label, QString error) {
        if (device && !device->open(&error))
            qWarning() << "peripheral" << device->id << error;
        result.items << QVariantMap {
            { "name", device ? device->name : label },
            { "type", device ? device->typeText : QString() },
            { "location", device ? device->location : QString() },
            { "error", error },
        };
        if (device && error.isEmpty()) {
            result.tools << device->tool();
            m_devices.push_back(std::move(device));
        }
    };

    const QJsonObject builtin = root.value("builtin").toObject();
    for (const QString &id : Peripherals::builtinIds())
        if (builtin.value(id).toBool(true))
            add(Peripherals::builtin(id, m_io.get()), id, QString());

    QSet<QString> pins, ids;
    const QJsonArray devices = root.value("devices").toArray();
    for (int i = 0; i < devices.size(); ++i) {
        const QJsonObject config = devices.at(i).toObject();
        QString error;
        auto device = Peripherals::fromJson(config, m_io.get(), &pins, &error);
        if (device && ids.contains(device->id)) {
            error = QStringLiteral("id“%1”重复").arg(device->id);
            device.reset();
        }
        if (device)
            ids.insert(device->id);
        const QString name = config.value("name").toString();
        add(std::move(device), name.isEmpty() ? QStringLiteral("第 %1 条").arg(i + 1) : name, error);
    }
    return result;
}

void PeripheralManager::callTool(const QString &name, const QJsonObject &arguments, std::function<void(ToolResult)> done)
{
    QMetaObject::invokeMethod(m_worker, [this, name, arguments, done] {
        ToolResult result = ToolResult::failure(QStringLiteral("外设不存在"));
        QString label = name;
        for (const auto &device : m_devices) {
            if (device->toolName() != name)
                continue;
            result = device->call(arguments);
            label = device->name;
        }
        qInfo().noquote() << "tool" << name << (result.ok ? "ok:" : "failed:") << result.text;
        QMetaObject::invokeMethod(this, [this, result, label, done] {
            emit toolFinished(label, result.summary, result.ok);
            done(result);
        }, Qt::QueuedConnection);
    }, Qt::QueuedConnection);
}
