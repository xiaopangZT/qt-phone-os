#include "processlauncher.h"

#include <QProcess>

qint64 QProcessLauncher::start(const LaunchSpec &spec, QString *error)
{
    auto *process = new QProcess(this);
    process->setProgram(spec.program);
    process->setArguments(spec.arguments);
    process->setWorkingDirectory(spec.workingDirectory);
    process->setProcessEnvironment(spec.environment);
    process->setProcessChannelMode(QProcess::ForwardedChannels);

    process->start();
    if (!process->waitForStarted(3000)) {
        if (error)
            *error = process->errorString();
        delete process;
        return -1;
    }

    const qint64 pid = process->processId();
    m_processes.insert(pid, process);
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, pid, process](int exitCode, QProcess::ExitStatus status) {
                m_processes.remove(pid);
                process->deleteLater();
                emit processFinished(pid, exitCode, status == QProcess::CrashExit);
            });
    return pid;
}

void QProcessLauncher::terminate(qint64 pid)
{
    if (QProcess *p = m_processes.value(pid))
        p->terminate();
}

void QProcessLauncher::kill(qint64 pid)
{
    if (QProcess *p = m_processes.value(pid))
        p->kill();
}
