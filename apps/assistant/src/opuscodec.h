#pragma once

#include <QByteArray>

struct OpusEncoder;
struct OpusDecoder;

// 上行：16 kHz 单声道，每帧 60 ms
class VoiceEncoder
{
public:
    static constexpr int SampleRate = 16000;
    static constexpr int FrameSamples = SampleRate * 60 / 1000;
    static constexpr int FrameBytes = FrameSamples * 2;

    VoiceEncoder();
    ~VoiceEncoder();
    void reset();
    QByteArray encode(const QByteArray &pcm);  // 正好一帧；失败返回空

private:
    OpusEncoder *m_encoder;
};

// 下行：单声道，采样率由服务器决定
class VoiceDecoder
{
public:
    ~VoiceDecoder();
    bool open(int sampleRate);  // 采样率不受支持时返回 false
    int sampleRate() const { return m_sampleRate; }
    QByteArray decode(const QByteArray &opus);

private:
    OpusDecoder *m_decoder = nullptr;
    int m_sampleRate = 0;
};
