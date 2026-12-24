#pragma once

#include "backend.h"

#include <functional>

class ToolProvider;

// 模拟后端：没有麦克风和网络也能走完整个流程。
// 每次说话依次演示：普通回复 → 控制外设 → 长回复 → 出错。
class MockBackend : public Backend
{
    Q_OBJECT

public:
    explicit MockBackend(ToolProvider *tools, QObject *parent = nullptr);

    // 固定停在某个状态，用于截图：idle、chat、recording、recognizing、replying、error、activation；
    // tour 轮流播放全部状态。
    void preview(const QString &name);

protected:
    void doStart(State previous) override;
    void doStop() override;
    void doCancel() override;

private:
    void later(int ms, std::function<void()> action);
    void reply(const QStringList &sentences);

    ToolProvider *m_tools;
    QTimer m_levelTimer;
    int m_turn = 0;
    int m_generation = 0;  // 状态被打断后，让排队的步骤作废
    qreal m_phase = 0;
};
