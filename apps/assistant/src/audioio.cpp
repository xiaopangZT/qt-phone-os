#include "audioio.h"

#include "opuscodec.h"

#include <alsa/asoundlib.h>
#include <pulse/pulseaudio.h>

#include <QDebug>

#include <cmath>

namespace {

class Lock
{
public:
    explicit Lock(pa_threaded_mainloop *loop) : m_loop(loop) { pa_threaded_mainloop_lock(m_loop); }
    ~Lock() { pa_threaded_mainloop_unlock(m_loop); }
    Lock(const Lock &) = delete;
    Lock &operator=(const Lock &) = delete;

private:
    pa_threaded_mainloop *m_loop;
};

} // namespace

qreal AudioIo::level(const QByteArray &pcm)
{
    const int samples = pcm.size() / 2;
    if (samples == 0)
        return 0;
    const auto *data = reinterpret_cast<const qint16 *>(pcm.constData());
    double sum = 0;
    for (int i = 0; i < samples; ++i)
        sum += double(data[i]) * data[i];
    const double db = 20 * std::log10(std::sqrt(sum / samples) / 32768 + 1e-6);
    return qBound(0.0, (db + 50) / 40, 1.0);  // -50 dB 以下为 0，-10 dB 以上为 1
}

// 加窗 sinc 低通，截止 7 kHz；抽取前滤掉 8 kHz 以上的部分，避免混叠
Downsampler::Downsampler()
{
    constexpr int count = 63;
    const double cutoff = 7000.0 / 48000;
    double sum = 0;
    for (int i = 0; i < count; ++i) {
        const double x = i - (count - 1) / 2.0;
        const double sinc = x == 0 ? 2 * cutoff : std::sin(2 * M_PI * cutoff * x) / (M_PI * x);
        const double tap = sinc * (0.54 - 0.46 * std::cos(2 * M_PI * i / (count - 1)));
        m_taps << float(tap);
        sum += tap;
    }
    for (float &tap : m_taps)
        tap /= float(sum);
    m_history.fill(0, count - 1);
}

QByteArray Downsampler::process(const qint16 *stereo, int frames)
{
    for (int i = 0; i < frames; ++i)
        m_history << stereo[2 * i];
    QByteArray out;
    int at = 0;
    for (; at + m_taps.size() <= m_history.size(); at += 3) {
        float sum = 0;
        for (int i = 0; i < m_taps.size(); ++i)
            sum += m_taps[i] * m_history[at + i];
        const qint16 sample = qint16(qBound(-32768.0f, sum, 32767.0f));
        out.append(reinterpret_cast<const char *>(&sample), 2);
    }
    m_history.remove(0, at);
    return out;
}

SystemAudioIo::SystemAudioIo(QObject *parent) : AudioIo(parent) {}

SystemAudioIo::~SystemAudioIo()
{
    stopCapture();
    disconnectServer();
}

bool SystemAudioIo::connectServer()
{
    if (m_loop) {
        Lock lock(m_loop);
        if (pa_context_get_state(m_context) == PA_CONTEXT_READY)
            return true;
    }
    disconnectServer();
    m_loop = pa_threaded_mainloop_new();
    m_context = pa_context_new(pa_threaded_mainloop_get_api(m_loop), "phone-assistant");
    pa_context_set_state_callback(m_context, [](pa_context *, void *loop) {
        pa_threaded_mainloop_signal(static_cast<pa_threaded_mainloop *>(loop), 0);
    }, m_loop);
    bool ok = false;
    pa_threaded_mainloop_lock(m_loop);
    if (pa_context_connect(m_context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) >= 0 && pa_threaded_mainloop_start(m_loop) >= 0) {
        // 本机 socket，通常几毫秒就绪；服务没运行时会立即失败
        while (PA_CONTEXT_IS_GOOD(pa_context_get_state(m_context)) && pa_context_get_state(m_context) != PA_CONTEXT_READY)
            pa_threaded_mainloop_wait(m_loop);
        ok = pa_context_get_state(m_context) == PA_CONTEXT_READY;
    }
    pa_threaded_mainloop_unlock(m_loop);
    if (!ok) {
        disconnectServer();
        emit failed(QStringLiteral("声音服务没有运行"));
    }
    return ok;
}

void SystemAudioIo::disconnectServer()
{
    if (!m_loop)
        return;
    closeStream(&m_record);  // ALSA 录音和 PulseAudio 连接无关，不受影响
    stopPlayback();
    pa_threaded_mainloop_stop(m_loop);
    pa_context_set_state_callback(m_context, nullptr, nullptr);
    pa_context_disconnect(m_context);
    pa_context_unref(m_context);
    pa_threaded_mainloop_free(m_loop);
    m_context = nullptr;
    m_loop = nullptr;
}

void SystemAudioIo::closeStream(pa_stream **stream)
{
    if (!*stream)
        return;
    Lock lock(m_loop);
    pa_stream_set_state_callback(*stream, nullptr, nullptr);
    pa_stream_set_read_callback(*stream, nullptr, nullptr);
    pa_stream_disconnect(*stream);
    pa_stream_unref(*stream);
    *stream = nullptr;
}

void SystemAudioIo::startCapture()
{
    stopCapture();
    m_captured.clear();
    if (!startAlsaCapture())
        startPulseCapture();
}

void SystemAudioIo::deliver(int id, const QByteArray &pcm)
{
    m_captured += pcm;
    while (m_captured.size() >= VoiceEncoder::FrameBytes) {
        const QByteArray frame = m_captured.left(VoiceEncoder::FrameBytes);
        m_captured.remove(0, VoiceEncoder::FrameBytes);
        QMetaObject::invokeMethod(this, [this, id, frame] {
            if (id == m_captureId)
                emit frameCaptured(frame);
        }, Qt::QueuedConnection);
    }
}

bool SystemAudioIo::startAlsaCapture()
{
    constexpr int rate = 48000;
    constexpr int period = rate / 50;  // 20 ms
    snd_pcm_t *pcm = nullptr;
    int rc = snd_pcm_open(&pcm, "hw:0,0", SND_PCM_STREAM_CAPTURE, 0);
    if (rc < 0) {
        qInfo("hw:0,0 capture: %s, using PulseAudio", snd_strerror(rc));
        return false;
    }
    rc = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, rate, 0, 200000);
    if (rc >= 0)
        rc = snd_pcm_start(pcm);
    if (rc < 0) {
        qWarning("hw:0,0 capture setup: %s, using PulseAudio", snd_strerror(rc));
        snd_pcm_close(pcm);
        return false;
    }
    m_alsaStop = false;
    m_alsaThread = std::thread([this, pcm, id = m_captureId.load()] {
        Downsampler downsampler;
        QVector<qint16> buffer(period * 2);
        while (!m_alsaStop) {
            // 用带超时的等待，设备卡住时也能退出
            int rc = snd_pcm_wait(pcm, 500);
            snd_pcm_sframes_t n = rc > 0 ? snd_pcm_readi(pcm, buffer.data(), period) : rc == 0 ? -EIO : rc;
            if (n < 0 && rc != 0 && snd_pcm_recover(pcm, int(n), 1) >= 0 && snd_pcm_start(pcm) >= 0)
                continue;  // 读得太慢导致溢出，丢一点数据后继续
            if (n < 0) {
                if (m_alsaStop)
                    break;
                const QString reason = QString::fromUtf8(snd_strerror(int(n)));
                QMetaObject::invokeMethod(this, [this, id, reason] {
                    if (id == m_captureId)
                        emit failed(QStringLiteral("麦克风不可用：%1").arg(reason));
                }, Qt::QueuedConnection);
                break;
            }
            deliver(id, downsampler.process(buffer.constData(), int(n)));
        }
        snd_pcm_close(pcm);
    });
    return true;
}

void SystemAudioIo::startPulseCapture()
{
    if (!connectServer())
        return;
    Lock lock(m_loop);
    const pa_sample_spec spec { PA_SAMPLE_S16LE, quint32(VoiceEncoder::SampleRate), 1 };
    m_record = pa_stream_new(m_context, "voice", &spec, nullptr);
    pa_stream_set_state_callback(m_record, [](pa_stream *stream, void *self) {
        if (pa_stream_get_state(stream) != PA_STREAM_FAILED)
            return;
        auto *io = static_cast<SystemAudioIo *>(self);
        const QString reason = QString::fromUtf8(pa_strerror(pa_context_errno(pa_stream_get_context(stream))));
        QMetaObject::invokeMethod(io, [io, id = io->m_captureId.load(), reason] {
            if (id == io->m_captureId)
                emit io->failed(QStringLiteral("麦克风不可用：%1").arg(reason));
        }, Qt::QueuedConnection);
    }, this);
    pa_stream_set_read_callback(m_record, [](pa_stream *stream, size_t, void *self) {
        auto *io = static_cast<SystemAudioIo *>(self);
        while (pa_stream_readable_size(stream) > 0) {
            const void *data = nullptr;
            size_t bytes = 0;
            if (pa_stream_peek(stream, &data, &bytes) < 0 || bytes == 0)
                break;
            // data 为空表示数据有空洞，补静音
            io->deliver(io->m_captureId, data ? QByteArray(static_cast<const char *>(data), int(bytes)) : QByteArray(int(bytes), '\0'));
            pa_stream_drop(stream);
        }
    }, this);
    pa_buffer_attr attr;
    attr.maxlength = attr.tlength = attr.prebuf = attr.minreq = quint32(-1);
    attr.fragsize = VoiceEncoder::FrameBytes;
    if (pa_stream_connect_record(m_record, nullptr, &attr, PA_STREAM_ADJUST_LATENCY) < 0)
        emit failed(QStringLiteral("麦克风不可用：%1").arg(QString::fromUtf8(pa_strerror(pa_context_errno(m_context)))));
}

void SystemAudioIo::stopCapture()
{
    ++m_captureId;
    if (m_alsaThread.joinable()) {
        m_alsaStop = true;
        m_alsaThread.join();  // 最多等一个周期（20 ms）
    }
    closeStream(&m_record);
}

void SystemAudioIo::startPlayback(int sampleRate)
{
    if (!connectServer())
        return;
    stopPlayback();
    Lock lock(m_loop);
    const pa_sample_spec spec { PA_SAMPLE_S16LE, quint32(sampleRate), 1 };
    m_playback = pa_stream_new(m_context, "reply", &spec, nullptr);
    pa_stream_set_state_callback(m_playback, [](pa_stream *stream, void *self) {
        auto *io = static_cast<SystemAudioIo *>(self);
        const pa_stream_state_t state = pa_stream_get_state(stream);
        if (state == PA_STREAM_READY) {
            io->flushPending();
        } else if (state == PA_STREAM_FAILED) {
            const int id = io->m_playbackId;
            QMetaObject::invokeMethod(io, [io, id] {
                if (id == io->m_playbackId)
                    emit io->failed(QStringLiteral("无法播放声音"));
            }, Qt::QueuedConnection);
        }
    }, this);
    const quint32 second = quint32(sampleRate) * 2;
    pa_buffer_attr attr;
    attr.maxlength = 60 * second;  // 服务器可能一次发来很多，全部交给 PulseAudio 缓冲
    attr.tlength = second * 3 / 10;
    attr.prebuf = second * 15 / 100;  // 攒 150 ms 再放，吸收网络抖动
    attr.minreq = quint32(-1);
    attr.fragsize = quint32(-1);
    if (pa_stream_connect_playback(m_playback, nullptr, &attr, PA_STREAM_ADJUST_LATENCY, nullptr, nullptr) < 0)
        emit failed(QStringLiteral("无法播放声音"));
}

void SystemAudioIo::play(const QByteArray &pcm)
{
    if (!m_playback)
        return;
    Lock lock(m_loop);
    m_pending += pcm;
    if (pa_stream_get_state(m_playback) == PA_STREAM_READY)
        flushPending();
}

void SystemAudioIo::finishPlayback()
{
    if (!m_playback) {
        QMetaObject::invokeMethod(this, [this] { emit playbackFinished(); }, Qt::QueuedConnection);
        return;
    }
    Lock lock(m_loop);
    m_finishing = true;
    if (pa_stream_get_state(m_playback) == PA_STREAM_READY)
        flushPending();
}

void SystemAudioIo::flushPending()
{
    if (!m_pending.isEmpty()) {
        pa_stream_write(m_playback, m_pending.constData(), size_t(m_pending.size()), nullptr, 0, PA_SEEK_RELATIVE);
        m_pending.clear();
    }
    if (!m_finishing)
        return;
    m_finishing = false;
    pa_operation *op = pa_stream_drain(m_playback, [](pa_stream *, int, void *self) {
        auto *io = static_cast<SystemAudioIo *>(self);
        const int id = io->m_playbackId;
        QMetaObject::invokeMethod(io, [io, id] {
            if (id != io->m_playbackId)
                return;
            io->stopPlayback();
            emit io->playbackFinished();
        }, Qt::QueuedConnection);
    }, this);
    if (op)
        pa_operation_unref(op);
}

void SystemAudioIo::stopPlayback()
{
    if (!m_playback)
        return;
    {
        Lock lock(m_loop);
        ++m_playbackId;
        m_pending.clear();
        m_finishing = false;
    }
    closeStream(&m_playback);
}
