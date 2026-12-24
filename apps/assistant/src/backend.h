#pragma once

#include "chatmodel.h"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

// 界面用的后端接口。录音时长的规则写在这里，真实后端和模拟后端共用。
class Backend : public QObject
{
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(qreal audioLevel READ audioLevel NOTIFY audioLevelChanged)
    Q_PROPERTY(int recordingMs READ recordingMs NOTIFY recordingMsChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY stateChanged)
    Q_PROPERTY(QString serviceText READ serviceText NOTIFY serviceChanged)
    Q_PROPERTY(QString activationCode READ activationCode NOTIFY serviceChanged)
    Q_PROPERTY(ChatModel *messages READ messages CONSTANT)

public:
    enum State { Idle, Recording, Recognizing, Replying, Error };
    Q_ENUM(State)

    static constexpr int MinRecordingMs = 500;
    static constexpr int MaxRecordingMs = 60000;

    explicit Backend(QObject *parent = nullptr);

    State state() const { return m_state; }
    qreal audioLevel() const { return m_audioLevel; }
    int recordingMs() const { return m_recordingMs; }
    QString errorText() const { return m_errorText; }
    QString serviceText() const { return m_serviceText; }
    QString activationCode() const { return m_activationCode; }
    ChatModel *messages() { return &m_messages; }

    Q_INVOKABLE void startRecording();
    Q_INVOKABLE void stopRecording();    // 不足 0.5 秒按取消处理，并发 notice
    Q_INVOKABLE void cancelRecording();

    void addToolMessage(const QString &peripheral, const QString &summary, bool ok);

signals:
    void stateChanged();
    void audioLevelChanged();
    void recordingMsChanged();
    void serviceChanged();
    void notice(const QString &text);  // 短暂显示在提示行

protected:
    // 现在不能录音的原因，可以录音返回空
    virtual QString blockReason() const { return QString(); }
    // previous 是按下前的状态：Recognizing 或 Replying 时要先打断上一轮
    virtual void doStart(State previous) = 0;
    virtual void doStop() = 0;
    virtual void doCancel() = 0;

    void setState(State state);
    void setError(const QString &text);
    void setAudioLevel(qreal level);
    void setService(const QString &text, const QString &activationCode = QString());
    qint64 recordedFor() const { return m_clock.elapsed(); }

private:
    State m_state = Idle;
    qreal m_audioLevel = 0;
    int m_recordingMs = 0;
    QString m_errorText, m_serviceText, m_activationCode;
    ChatModel m_messages;
    QElapsedTimer m_clock;
    QTimer m_tick;
};
