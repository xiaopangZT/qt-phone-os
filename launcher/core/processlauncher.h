#pragma once

#include <QHash>
#include <QObject>
#include <QProcessEnvironment>
#include <QStringList>

class QProcess;
class RotatingLog;

struct LaunchSpec
{
    QString program;
    QStringList arguments;
    QString workingDirectory;
    QProcessEnvironment environment;
    // 非空时 stdout、stderr 合并写入这个文件（按 RotatingLog 滚动）；为空则转发到启动器自己的输出。
    QString logFile;
};

// 启动应用进程的接口。生产环境用 QProcessLauncher，测试中替换为假实现。
class ProcessLauncher : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // 启动进程，成功返回 pid，失败返回 -1 并写入 error。
    virtual qint64 start(const LaunchSpec &spec, QString *error) = 0;
    // 向本启动器启动的进程发 SIGTERM / SIGKILL；未知 pid 忽略。退出后照常发 processFinished。
    virtual void terminate(qint64 pid) = 0;
    virtual void kill(qint64 pid) = 0;

signals:
    void processFinished(qint64 pid, int exitCode, bool crashed);
};

class QProcessLauncher : public ProcessLauncher
{
    Q_OBJECT

public:
    using ProcessLauncher::ProcessLauncher;
    ~QProcessLauncher() override;
    qint64 start(const LaunchSpec &spec, QString *error) override;
    void terminate(qint64 pid) override;
    void kill(qint64 pid) override;

private:
    QHash<qint64, QProcess *> m_processes;
    QHash<qint64, RotatingLog *> m_logs;
};
