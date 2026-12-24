#include "audiocontrol.h"

#include "bootrestore.h"

#include <QDebug>

#include <alsa/asoundlib.h>
#include <pulse/pulseaudio.h>

namespace {

class Lock
{
public:
    explicit Lock(pa_threaded_mainloop *loop) : m_loop(loop) { pa_threaded_mainloop_lock(m_loop); }
    ~Lock() { pa_threaded_mainloop_unlock(m_loop); }

private:
    pa_threaded_mainloop *m_loop;
};

void release(pa_operation *op)
{
    if (op)
        pa_operation_unref(op);
}

} // namespace

AudioControl::AudioControl(BootRestore *restore, QObject *parent)
    : QObject(parent)
    , m_restore(restore)
{
    m_retry.setSingleShot(true);
    m_retry.setInterval(3000);
    connect(&m_retry, &QTimer::timeout, this, &AudioControl::open);
    open();
}

AudioControl::~AudioControl()
{
    close();
}

void AudioControl::open()
{
    close();
    m_loop = pa_threaded_mainloop_new();
    m_context = pa_context_new(pa_threaded_mainloop_get_api(m_loop), "phone-settings");
    pa_context_set_state_callback(m_context, [](pa_context *context, void *self) {
        auto *audio = static_cast<AudioControl *>(self);
        const pa_context_state_t state = pa_context_get_state(context);
        if (state == PA_CONTEXT_READY) {
            pa_context_set_subscribe_callback(context, [](pa_context *, pa_subscription_event_type_t, uint32_t, void *s) {
                auto *a = static_cast<AudioControl *>(s);
                QMetaObject::invokeMethod(a, [a] { a->query(); }, Qt::QueuedConnection);
            }, self);
            release(pa_context_subscribe(context,
                                         pa_subscription_mask_t(PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SERVER),
                                         nullptr, nullptr));
            QMetaObject::invokeMethod(audio, [audio] { audio->query(); }, Qt::QueuedConnection);
        } else if (state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED) {
            QMetaObject::invokeMethod(audio, [audio] { audio->fail(QStringLiteral("声音服务没有运行")); }, Qt::QueuedConnection);
        }
    }, this);
    if (pa_context_connect(m_context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0
        || pa_threaded_mainloop_start(m_loop) < 0)
        fail(QStringLiteral("声音服务没有运行"));
}

void AudioControl::close()
{
    if (!m_loop)
        return;
    pa_threaded_mainloop_stop(m_loop);  // 线程已结束，之后不用加锁
    pa_context_set_state_callback(m_context, nullptr, nullptr);
    pa_context_disconnect(m_context);
    pa_context_unref(m_context);
    pa_threaded_mainloop_free(m_loop);
    m_context = nullptr;
    m_loop = nullptr;
    m_sending = false;
}

void AudioControl::fail(const QString &reason)
{
    m_available = false;
    m_reason = reason;
    emit changed();
    m_retry.start();
}

void AudioControl::query()
{
    if (!m_loop)
        return;
    Lock lock(m_loop);
    if (pa_context_get_state(m_context) != PA_CONTEXT_READY)
        return;
    release(pa_context_get_sink_info_by_name(m_context, "@DEFAULT_SINK@", [](pa_context *, const pa_sink_info *info, int eol, void *self) {
        auto *audio = static_cast<AudioControl *>(self);
        if (eol < 0) {
            QMetaObject::invokeMethod(audio, [audio] {
                audio->m_available = false;
                audio->m_reason = QStringLiteral("没有找到声音输出设备");
                emit audio->changed();
            }, Qt::QueuedConnection);
        }
        if (eol != 0 || !info)
            return;
        const int percent = qRound(pa_cvolume_max(&info->volume) * 100.0 / PA_VOLUME_NORM);
        QMetaObject::invokeMethod(audio, [audio, name = QString::fromUtf8(info->name), channels = int(info->volume.channels),
                                          percent, muted = info->mute != 0] {
            audio->onSink(name, channels, percent, muted);
        }, Qt::QueuedConnection);
    }, this));
}

void AudioControl::onSink(const QString &name, int channels, int percent, bool muted)
{
    m_sink = name;
    m_channels = channels;
    m_muted = muted;
    m_available = true;
    if (!m_sending)
        m_percent = muted ? 0 : qBound(0, percent, 100);
    emit changed();
}

void AudioControl::setPercent(int percent)
{
    percent = qBound(0, percent, 100);
    if (!m_available || percent == m_percent)
        return;
    if (!m_pathChecked) {
        m_pathChecked = true;
        const QString path = ensureSpeakerPath();
        if (!path.isEmpty() && m_restore)
            m_restore->set(QStringLiteral("playback_path"), path);
    }
    m_percent = percent;
    if (!m_sending)
        send();
    emit changed();
}

void AudioControl::save()
{
    if (m_available && m_restore)
        m_restore->set(QStringLiteral("volume_percent"), QString::number(m_percent));
}

void AudioControl::send()
{
    Lock lock(m_loop);
    if (pa_context_get_state(m_context) != PA_CONTEXT_READY)
        return;
    const QByteArray sink = m_sink.toUtf8();
    if (m_muted) {
        release(pa_context_set_sink_mute_by_name(m_context, sink.constData(), 0, nullptr, nullptr));
        m_muted = false;
    }
    pa_cvolume volume;
    pa_cvolume_set(&volume, unsigned(m_channels), pa_volume_t(qRound64(m_percent / 100.0 * PA_VOLUME_NORM)));
    pa_operation *op = pa_context_set_sink_volume_by_name(m_context, sink.constData(), &volume, [](pa_context *, int, void *self) {
        auto *audio = static_cast<AudioControl *>(self);
        QMetaObject::invokeMethod(audio, [audio] {
            audio->m_sending = false;
            if (audio->m_available && audio->m_percent != audio->m_sentPercent)
                audio->send();
            else
                audio->query();
        }, Qt::QueuedConnection);
    }, this);
    m_sending = op != nullptr;
    m_sentPercent = m_percent;
    release(op);
}

QString AudioControl::ensureSpeakerPath()
{
    snd_ctl_t *ctl = nullptr;
    if (snd_ctl_open(&ctl, "hw:0", SND_CTL_NONBLOCK) < 0)
        return QString();
    QString result;
    snd_ctl_elem_info_t *info;
    snd_ctl_elem_value_t *value;
    snd_ctl_elem_info_alloca(&info);
    snd_ctl_elem_value_alloca(&value);
    snd_ctl_elem_info_set_interface(info, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_info_set_name(info, "Playback Path");
    snd_ctl_elem_value_set_interface(value, SND_CTL_ELEM_IFACE_MIXER);
    snd_ctl_elem_value_set_name(value, "Playback Path");
    if (snd_ctl_elem_info(ctl, info) == 0 && snd_ctl_elem_read(ctl, value) == 0
        && snd_ctl_elem_info_get_type(info) == SND_CTL_ELEM_TYPE_ENUMERATED) {
        const auto itemName = [&](unsigned item) {
            snd_ctl_elem_info_set_item(info, item);
            return snd_ctl_elem_info(ctl, info) == 0 ? QString::fromLatin1(snd_ctl_elem_info_get_item_name(info)) : QString();
        };
        const unsigned items = snd_ctl_elem_info_get_items(info);
        result = itemName(snd_ctl_elem_value_get_enumerated(value, 0));
        for (unsigned i = 0; result == QLatin1String("OFF") && i < items; ++i) {
            if (itemName(i) != QLatin1String("SPK"))
                continue;
            snd_ctl_elem_value_set_enumerated(value, 0, i);
            const int rc = snd_ctl_elem_write(ctl, value);
            if (rc < 0)
                qWarning() << "cannot switch Playback Path:" << snd_strerror(rc);
            else
                result = QStringLiteral("SPK");
            break;
        }
    }
    snd_ctl_close(ctl);
    return result;
}
