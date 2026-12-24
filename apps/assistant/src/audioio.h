#pragma once

#include <QByteArray>
#include <QObject>

struct pa_context;
struct pa_stream;
struct pa_threaded_mainloop;

// 录音和播放。PCM 都是 16 位单声道。
class AudioIo : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    virtual void startCapture() = 0;  // 16 kHz，每 60 ms 发一次 frameCaptured
    virtual void stopCapture() = 0;   // 返回后不会再有 frameCaptured

    virtual void startPlayback(int sampleRate) = 0;
    virtual void play(const QByteArray &pcm) = 0;
    virtual void finishPlayback() = 0;  // 放完已写入的声音后发 playbackFinished
    virtual void stopPlayback() = 0;    // 立即停止，不发 playbackFinished

    // 0–1，按分贝换算，适合直接驱动声波动画
    static qreal level(const QByteArray &pcm);

signals:
    void frameCaptured(const QByteArray &pcm);
    void playbackFinished();
    void failed(const QString &error);
};

// PulseAudio 实现。回调在 libpulse 的线程里，转回主线程处理。
class PulseAudioIo : public AudioIo
{
    Q_OBJECT

public:
    explicit PulseAudioIo(QObject *parent = nullptr);
    ~PulseAudioIo() override;

    void startCapture() override;
    void stopCapture() override;
    void startPlayback(int sampleRate) override;
    void play(const QByteArray &pcm) override;
    void finishPlayback() override;
    void stopPlayback() override;

private:
    bool connectServer();  // 已连接或连接成功返回 true；失败时发 failed
    void disconnectServer();
    void closeStream(pa_stream **stream);
    void flushPending();  // 调用时已加锁

    pa_threaded_mainloop *m_loop = nullptr;
    pa_context *m_context = nullptr;
    pa_stream *m_record = nullptr;
    pa_stream *m_playback = nullptr;
    // 每次开始或停止时加一，用来丢弃排队中的旧回调
    int m_captureId = 0;
    int m_playbackId = 0;
    QByteArray m_captured;  // 凑一帧，只在 libpulse 线程里用
    QByteArray m_pending;   // 播放流就绪之前收到的声音
    bool m_finishing = false;
};
