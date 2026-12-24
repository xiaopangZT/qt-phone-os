#include "mockbackend.h"

#include "mcpserver.h"

#include <QRandomGenerator>

#include <cmath>
#include <functional>

MockBackend::MockBackend(ToolProvider *tools, QObject *parent)
    : Backend(parent)
    , m_tools(tools)
{
    setService(QStringLiteral("模拟"));
    m_levelTimer.setInterval(60);
    connect(&m_levelTimer, &QTimer::timeout, this, [this] {
        m_phase += 0.35;
        const qreal voice = 0.45 + 0.35 * std::sin(m_phase) * std::sin(m_phase * 0.37);
        setAudioLevel(voice + 0.2 * (QRandomGenerator::global()->generateDouble() - 0.5));
    });
}

void MockBackend::later(int ms, std::function<void()> action)
{
    QTimer::singleShot(ms, this, [this, action, id = m_generation] {
        if (id == m_generation)
            action();
    });
}

void MockBackend::doStart(State)
{
    ++m_generation;
    m_levelTimer.start();
}

void MockBackend::doCancel()
{
    ++m_generation;
    m_levelTimer.stop();
}

void MockBackend::doStop()
{
    m_levelTimer.stop();
    const int turn = m_turn++ % 4;
    later(900, [this, turn] {
        static const char *const questions[] = { "今天适合出门吗？", "把指示灯变成蓝色", "给我讲讲泰山派开发板", "现在几点了？" };
        messages()->append(QStringLiteral("user"), QString::fromUtf8(questions[turn]));
        later(900, [this, turn] {
            messages()->beginReply();
            if (turn == 0) {
                reply({ QStringLiteral("今天天气不错，"), QStringLiteral("很适合出去走走。") });
            } else if (turn == 1) {
                m_tools->callTool(QStringLiteral("self.rgb_led"), { { "color", "blue" } }, [](const ToolResult &) {});
                reply({ QStringLiteral("好的，指示灯已经变成蓝色了。") });
            } else if (turn == 2) {
                reply({ QStringLiteral("泰山派是一块基于 RK3566 的开发板。"), QStringLiteral("它有四个 Cortex-A55 核心和一块 Mali-G52 图形处理器，"),
                        QStringLiteral("还引出了 40 针排针，可以接各种外设。") });
            } else {
                setError(QStringLiteral("连接已断开"));
            }
        });
    });
}

void MockBackend::reply(const QStringList &sentences)
{
    setState(Replying);
    int at = 200;
    for (const QString &sentence : sentences) {
        later(at, [this, sentence] { messages()->appendSentence(sentence); });
        at += 500 + sentence.size() * 90;
    }
    later(at, [this] { setState(Idle); });
}

void MockBackend::preview(const QString &name)
{
    ++m_generation;
    m_levelTimer.stop();
    if (name == QLatin1String("tour")) {
        static const char *const steps[] = { "idle", "activation", "recording", "recognizing", "replying", "error" };
        const int step = m_turn++ % 6;
        preview(QLatin1String(steps[step]));
        later(4000, [this] { preview(QStringLiteral("tour")); });
        return;
    }
    messages()->clear();
    setService(QStringLiteral("模拟"));
    setState(Idle);
    if (name == QLatin1String("idle"))
        return;
    if (name == QLatin1String("activation")) {
        setService(QStringLiteral("待绑定"), QStringLiteral("123456"));
        return;
    }
    messages()->append(QStringLiteral("user"), QStringLiteral("今天适合出门吗？"));
    messages()->append(QStringLiteral("assistant"), QStringLiteral("今天天气不错，很适合出去走走。"));
    messages()->append(QStringLiteral("user"), QStringLiteral("把台灯打开，亮度调到 60%"));
    addToolMessage(QStringLiteral("台灯"), QStringLiteral("已调到 60%"), true);
    addToolMessage(QStringLiteral("光照"), QStringLiteral("I2C 设备没有响应"), false);
    messages()->append(QStringLiteral("assistant"), QStringLiteral("台灯已经调到 60% 了。不过光照传感器没有响应，请检查一下接线。"));
    if (name == QLatin1String("recording")) {
        startRecording();
    } else if (name == QLatin1String("recognizing")) {
        setState(Recognizing);
    } else if (name == QLatin1String("replying")) {
        setState(Replying);
    } else if (name == QLatin1String("error")) {
        setError(QStringLiteral("连接已断开"));
    }
}
