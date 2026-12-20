#pragma once

#include <QHash>
#include <QObject>
#include <QProcessEnvironment>
#include <QStringList>

class QProcess;

struct LaunchSpec
{
    QString program;
    QStringList arguments;
    QString workingDirectory;
    QProcessEnvironment environment;
};

// 启动应用进程的接口。生产环境用 QProcessLauncher，测试中替换为假实现。
class ProcessLauncher : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // 启动进程，成功返回 pid，失败返回 -1 并写入 error。
    virtual qint64 start(const LaunchSpec &spec, QString *error) = 0;

signals:
    void processFinished(qint64 pid, int exitCode, bool crashed);
};

class QProcessLauncher : public ProcessLauncher
{
    Q_OBJECT

public:
    using ProcessLauncher::ProcessLauncher;
    qint64 start(const LaunchSpec &spec, QString *error) override;

private:
    QHash<qint64, QProcess *> m_processes;
};
