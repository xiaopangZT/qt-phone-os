#pragma once

#include "processlauncher.h"

#include <QVector>

// 记录启动请求、按需分配 pid 的假启动器；terminate/kill 只记录，进程退出由测试调用 finish() 模拟。
class FakeLauncher : public ProcessLauncher
{
    Q_OBJECT
public:
    QVector<LaunchSpec> started;
    QVector<qint64> terminated;
    QVector<qint64> killed;
    qint64 nextPid = 1000;
    bool failNext = false;

    qint64 start(const LaunchSpec &spec, QString *error) override
    {
        if (failNext) {
            failNext = false;
            *error = "boom";
            return -1;
        }
        started.push_back(spec);
        return nextPid++;
    }
    void terminate(qint64 pid) override { terminated.push_back(pid); }
    void kill(qint64 pid) override { killed.push_back(pid); }

    void finish(qint64 pid, int code = 0, bool crashed = false) { emit processFinished(pid, code, crashed); }
};
