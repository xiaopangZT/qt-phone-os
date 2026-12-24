#include "backend.h"

Backend::Backend(QObject *parent) : QObject(parent)
{
    m_tick.setInterval(100);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        m_recordingMs = int(m_clock.elapsed());
        emit recordingMsChanged();
        if (m_recordingMs >= MaxRecordingMs) {
            stopRecording();
            emit notice(QStringLiteral("最长录音 60 秒，已自动结束"));
        }
    });
}

void Backend::startRecording()
{
    if (m_state == Recording)
        return;
    const QString reason = blockReason();
    if (!reason.isEmpty()) {
        emit notice(reason);
        return;
    }
    const State previous = m_state;
    m_recordingMs = 0;
    emit recordingMsChanged();
    m_clock.start();
    m_tick.start();
    setState(Recording);
    doStart(previous);
}

void Backend::stopRecording()
{
    if (m_state != Recording)
        return;
    if (m_clock.elapsed() < MinRecordingMs) {
        cancelRecording();
        emit notice(QStringLiteral("说话时间太短"));
        return;
    }
    setState(Recognizing);
    doStop();
}

void Backend::cancelRecording()
{
    if (m_state != Recording)
        return;
    doCancel();
    setState(Idle);
}

void Backend::addToolMessage(const QString &peripheral, const QString &summary, bool ok)
{
    m_messages.append(ok ? QStringLiteral("tool") : QStringLiteral("toolError"), peripheral + QStringLiteral(" · ") + summary);
}

void Backend::setState(State state)
{
    if (state != Recording) {
        m_tick.stop();
        setAudioLevel(0);
    }
    if (state != Error)
        m_errorText.clear();
    if (m_state == state)
        return;
    m_state = state;
    emit stateChanged();
}

void Backend::setError(const QString &text)
{
    const bool same = m_state == Error;
    m_errorText = text;
    setState(Error);
    if (same)
        emit stateChanged();
}

void Backend::setAudioLevel(qreal level)
{
    level = qBound(0.0, level, 1.0);
    if (qFuzzyCompare(1 + m_audioLevel, 1 + level))
        return;
    m_audioLevel = level;
    emit audioLevelChanged();
}

void Backend::setService(const QString &text, const QString &activationCode)
{
    if (m_serviceText == text && m_activationCode == activationCode)
        return;
    m_serviceText = text;
    m_activationCode = activationCode;
    emit serviceChanged();
}
