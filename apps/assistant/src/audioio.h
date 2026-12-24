#pragma once

#include <QByteArray>
#include <QObject>
#include <QVector>

#include <atomic>
#include <thread>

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

// 48 kHz 交错双声道 → 16 kHz 单声道。只取左声道：板子的麦克风只接在左边，混合会让音量减半
class Downsampler
{
public:
    Downsampler();
    QByteArray process(const qint16 *stereo, int frames);

private:
    QVector<float> m_taps;
    QVector<float> m_history;  // 还没用完的单声道输入
};

// 播放走 PulseAudio，录音直接走 ALSA。
// 板子上 PulseAudio 在放音设备还开着时打开录音设备，录音流会停在 PREPARED，一帧都收不到，反过来也一样；
// 直接用 ALSA 时两边可以同时工作。没有 hw:0,0（宿主机）或它被占用时，才退回 PulseAudio 录音。
class SystemAudioIo : public AudioIo
{
    Q_OBJECT

public:
    explicit SystemAudioIo(QObject *parent = nullptr);
    ~SystemAudioIo() override;

    void startCapture() override;
    void stopCapture() override;
    void startPlayback(int sampleRate) override;
    void play(const QByteArray &pcm) override;
    void finishPlayback() override;
    void stopPlayback() override;

private:
    bool startAlsaCapture();
    void deliver(int id, const QByteArray &pcm);  // 录音线程调用：凑满一帧就发到主线程
    void startPulseCapture();
    bool connectServer();  // 已连接或连接成功返回 true；失败时发 failed
    void disconnectServer();
    void closeStream(pa_stream **stream);
    void flushPending();  // 调用时已加锁

    std::thread m_alsaThread;
    std::atomic<bool> m_alsaStop { false };

    pa_threaded_mainloop *m_loop = nullptr;
    pa_context *m_context = nullptr;
    pa_stream *m_record = nullptr;
    pa_stream *m_playback = nullptr;
    // 每次开始或停止时加一，用来丢弃排队中的旧回调
    std::atomic<int> m_captureId { 0 };
    int m_playbackId = 0;
    QByteArray m_captured;  // 凑一帧，只在录音线程里用
    QByteArray m_pending;   // 播放流就绪之前收到的声音
    bool m_finishing = false;
};
