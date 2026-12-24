#include "opuscodec.h"

#include <opus/opus.h>

#include <QDebug>

VoiceEncoder::VoiceEncoder()
{
    int error = OPUS_OK;
    m_encoder = opus_encoder_create(SampleRate, 1, OPUS_APPLICATION_VOIP, &error);
    if (!m_encoder)
        qFatal("opus_encoder_create: %s", opus_strerror(error));
    opus_encoder_ctl(m_encoder, OPUS_SET_BITRATE(24000));
    opus_encoder_ctl(m_encoder, OPUS_SET_COMPLEXITY(5));
    opus_encoder_ctl(m_encoder, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
}

VoiceEncoder::~VoiceEncoder()
{
    opus_encoder_destroy(m_encoder);
}

void VoiceEncoder::reset()
{
    opus_encoder_ctl(m_encoder, OPUS_RESET_STATE);
}

QByteArray VoiceEncoder::encode(const QByteArray &pcm)
{
    if (pcm.size() != FrameBytes)
        return QByteArray();
    QByteArray out(1500, Qt::Uninitialized);
    const int n = opus_encode(m_encoder, reinterpret_cast<const opus_int16 *>(pcm.constData()), FrameSamples,
                              reinterpret_cast<unsigned char *>(out.data()), out.size());
    if (n < 0) {
        qWarning("opus_encode: %s", opus_strerror(n));
        return QByteArray();
    }
    out.truncate(n);
    return out;
}

VoiceDecoder::~VoiceDecoder()
{
    if (m_decoder)
        opus_decoder_destroy(m_decoder);
}

bool VoiceDecoder::open(int sampleRate)
{
    if (m_decoder)
        opus_decoder_destroy(m_decoder);
    int error = OPUS_OK;
    m_decoder = opus_decoder_create(sampleRate, 1, &error);
    m_sampleRate = m_decoder ? sampleRate : 0;
    return m_decoder;
}

QByteArray VoiceDecoder::decode(const QByteArray &opus)
{
    if (!m_decoder)
        return QByteArray();
    const int maxSamples = m_sampleRate * 120 / 1000;  // Opus 一包最长 120 ms
    QByteArray pcm(maxSamples * 2, Qt::Uninitialized);
    const int n = opus_decode(m_decoder, reinterpret_cast<const unsigned char *>(opus.constData()), opus.size(),
                              reinterpret_cast<opus_int16 *>(pcm.data()), maxSamples, 0);
    if (n < 0) {
        qWarning("opus_decode: %s", opus_strerror(n));
        return QByteArray();
    }
    pcm.truncate(n * 2);
    return pcm;
}
