#include "processlauncher.h"

#include "rotatinglog.h"

#include <QDateTime>
#include <QProcess>

QProcessLauncher::~QProcessLauncher()
{
    // QProcess 是子对象，随后析构时会杀掉还在跑的进程
    qDeleteAll(m_logs);
}

qint64 QProcessLauncher::start(const LaunchSpec &spec, QString *error)
{
    auto *process = new QProcess(this);
    process->setProgram(spec.program);
    process->setArguments(spec.arguments);
    process->setWorkingDirectory(spec.workingDirectory);
    process->setProcessEnvironment(spec.environment);
    process->setProcessChannelMode(spec.logFile.isEmpty() ? QProcess::ForwardedChannels : QProcess::MergedChannels);

    process->start();
    if (!process->waitForStarted(3000)) {
        if (error)
            *error = process->errorString();
        delete process;
        return -1;
    }

    const qint64 pid = process->processId();
    m_processes.insert(pid, process);

    RotatingLog *log = nullptr;
    if (!spec.logFile.isEmpty()) {
        log = new RotatingLog(spec.logFile);
        m_logs.insert(pid, log);
        log->write(QStringLiteral("=== %1 started, pid %2\n")
                       .arg(QDateTime::currentDateTime().toString(Qt::ISODate))
                       .arg(pid)
                       .toUtf8());
        connect(process, &QProcess::readyReadStandardOutput, this,
                [process, log] { log->write(process->readAllStandardOutput()); });
    }

    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, pid, process, log](int exitCode, QProcess::ExitStatus status) {
                const bool crashed = status == QProcess::CrashExit;
                if (log) {
                    log->write(process->readAllStandardOutput());
                    log->write(QStringLiteral("=== exited, %1 %2\n")
                                   .arg(crashed ? QStringLiteral("crashed") : QStringLiteral("code"))
                                   .arg(exitCode)
                                   .toUtf8());
                    delete m_logs.take(pid);
                }
                m_processes.remove(pid);
                process->deleteLater();
                emit processFinished(pid, exitCode, crashed);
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
