#include "voicebackend.h"

#include "appsettings.h"
#include "audioio.h"

#include <QDebug>

VoiceBackend::VoiceBackend(AppSettings *settings, ToolProvider *tools, std::unique_ptr<AudioIo> audio, const QString &version, QObject *parent)
    : Backend(parent)
    , m_settings(settings)
    , m_audio(std::move(audio))
    , m_mcp(tools, QStringLiteral("taishanpi-rk3566"), version)
    , m_version(version)
{
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &VoiceBackend::queryServer);
    m_replyTimeout.setSingleShot(true);
    m_replyTimeout.setInterval(20000);
    connect(&m_replyTimeout, &QTimer::timeout, this, [this] {
        if (state() == Recognizing)
            failTurn(QStringLiteral("服务器没有响应，请重试"));
        else if (state() == Replying)
            finishTurn();
    });

    connect(m_audio.get(), &AudioIo::frameCaptured, this, &VoiceBackend::onFrame);
    connect(m_audio.get(), &AudioIo::playbackFinished, this, [this] {
        if (state() != Replying || !m_nextSegment) {
            finishTurn();
            return;
        }
        const bool done = m_nextSegmentDone;
        const QByteArray held = m_held;
        resetPlaybackState();
        m_audio->startPlayback(m_decoder.sampleRate());
        m_audio->play(held);
        m_draining = done;
        if (done)
            m_audio->finishPlayback();
    });
    connect(m_audio.get(), &AudioIo::failed, this, &VoiceBackend::failTurn);

    connect(settings, &AppSettings::otaUrlChanged, this, [this] {
        if (state() != Idle && state() != Error)
            failTurn(QStringLiteral("服务器地址已更改"));
        m_client.close();
        m_url.clear();
        m_retryCount = 0;
        queryServer();
    });
    connect(&m_ota, &OtaClient::ready, this, [this](const QUrl &url, const QString &token) {
        m_url = url;
        m_token = token;
        m_retryCount = 0;
        ensureConnected();
    });
    connect(&m_ota, &OtaClient::activationRequired, this, [this](const QString &code) {
        setService(QStringLiteral("待绑定"), code);
        if (state() == Recording || state() == Recognizing) {
            failTurn(QStringLiteral("请先绑定设备"));
        }
    });
    connect(&m_ota, &OtaClient::failed, this, [this](const QString &error) {
        setService(QStringLiteral("离线"));
        m_retry.start(qMin(60, 5 << qMin(m_retryCount++, 4)) * 1000);  // 5、10、20…60 秒
        if (state() == Recording || state() == Recognizing)
            failTurn(error);
    });

    connect(&m_client, &XiaozhiClient::ready, this, &VoiceBackend::onReady);
    connect(&m_client, &XiaozhiClient::closed, this, &VoiceBackend::onClosed);
    connect(&m_client, &XiaozhiClient::mcpReceived, this, [this](const QJsonObject &payload) {
        if (m_replyTimeout.isActive())
            m_replyTimeout.start();
        m_mcp.handle(payload, [this](const QJsonObject &reply) { m_client.sendMcp(reply); });
    });
    connect(&m_client, &XiaozhiClient::sttReceived, this, [this](const QString &text) {
        if (m_ignore || state() != Recognizing)
            return;
        m_replyTimeout.start();
        messages()->append(QStringLiteral("user"), text);
    });
    connect(&m_client, &XiaozhiClient::ttsStarted, this, [this] {
        if (m_ignore)
            return;
        if (state() == Replying && m_draining) {  // 上一段还没放完又来一段：先存着，放完接着放
            m_nextSegment = true;
            m_replyTimeout.start();
        } else if (state() == Recognizing) {
            m_replyTimeout.start();
            messages()->beginReply();
            setState(Replying);
            m_audio->startPlayback(m_decoder.sampleRate());
        }
    });
    connect(&m_client, &XiaozhiClient::sentenceReceived, this, [this](const QString &text) {
        if (state() != Replying)
            return;
        m_replyTimeout.start();
        messages()->appendSentence(text);
    });
    connect(&m_client, &XiaozhiClient::audioReceived, this, [this](const QByteArray &opus) {
        if (state() != Replying || (m_draining && !m_nextSegment))
            return;
        m_replyTimeout.start();
        const QByteArray pcm = m_decoder.decode(opus);
        if (m_nextSegment)
            m_held += pcm;
        else
            m_audio->play(pcm);
    });
    connect(&m_client, &XiaozhiClient::ttsStopped, this, [this] {
        if (state() != Replying)
            return;
        m_replyTimeout.stop();
        if (m_nextSegment) {
            m_nextSegmentDone = true;
        } else if (!m_draining) {
            m_draining = true;
            m_audio->finishPlayback();
        }
    });
    connect(&m_client, &XiaozhiClient::alertReceived, this, [this](const QString &message) {
        if (state() != Recording)
            failTurn(message.isEmpty() ? QStringLiteral("服务器出错") : message);
    });
    // 本轮结束后再处理推迟的重连
    connect(this, &Backend::stateChanged, this, [this] {
        if (m_refreshPending && (state() == Idle || state() == Error))
            QMetaObject::invokeMethod(this, &VoiceBackend::refreshTools, Qt::QueuedConnection);
    });
}

VoiceBackend::~VoiceBackend()
{
    m_client.disconnect(this);
    m_audio->disconnect(this);
}

void VoiceBackend::start()
{
    if (m_settings->deviceId().isEmpty()) {
        setService(QStringLiteral("离线"));
        setError(QStringLiteral("读不到网卡地址，无法注册设备"));
        return;
    }
    queryServer();
}

void VoiceBackend::queryServer()
{
    m_retry.stop();
    setService(QStringLiteral("连接中"));
    m_ota.start({ QUrl(m_settings->otaUrl()), m_settings->deviceId(), m_settings->clientId(), m_version });
}

void VoiceBackend::ensureConnected()
{
    if (m_client.status() != XiaozhiClient::Closed)
        return;
    if (m_url.isEmpty()) {
        if (!m_ota.isRunning())
            queryServer();
        return;
    }
    setService(QStringLiteral("连接中"));
    m_client.open(m_url, m_token, m_settings->deviceId(), m_settings->clientId());
}

void VoiceBackend::refreshTools()
{
    if (m_client.status() == XiaozhiClient::Closed) {
        m_refreshPending = false;
        return;
    }
    m_refreshPending = state() != Idle && state() != Error;
    if (m_refreshPending)
        return;
    m_client.close();
    ensureConnected();
}

QString VoiceBackend::blockReason() const
{
    if (m_settings->deviceId().isEmpty())
        return QStringLiteral("读不到网卡地址，无法注册设备");
    return activationCode().isEmpty() ? QString() : QStringLiteral("请先绑定设备");
}

// 从现在起到下一次 listen start，服务器发来的都属于作废的一轮。
// 工具调用也要拒绝，否则用户取消了，灯还是会亮。
void VoiceBackend::ignoreCurrentTurn()
{
    m_ignore = true;
    m_mcp.setBlocked(QStringLiteral("用户取消了这次操作"));
}

void VoiceBackend::doStart(State previous)
{
    if (previous == Recognizing || previous == Replying) {
        m_client.sendAbort();
        ignoreCurrentTurn();
    }
    m_audio->stopPlayback();
    m_replyTimeout.stop();
    resetPlaybackState();
    m_queue.clear();
    m_listenSent = false;
    m_stopPending = false;
    m_encoder.reset();
    ensureConnected();
    if (state() == Recording)
        m_audio->startCapture();
}

void VoiceBackend::doStop()
{
    m_audio->stopCapture();
    m_stopPending = true;
    m_replyTimeout.start();
    ensureConnected();
    flush();
}

void VoiceBackend::doCancel()
{
    m_audio->stopCapture();
    m_queue.clear();
    m_stopPending = false;
    if (m_listenSent) {
        m_client.sendAbort();
        ignoreCurrentTurn();
    }
}

void VoiceBackend::onFrame(const QByteArray &pcm)
{
    if (state() != Recording)
        return;
    setAudioLevel(AudioIo::level(pcm));
    const QByteArray opus = m_encoder.encode(pcm);
    if (!opus.isEmpty())
        m_queue << opus;
    // 前 0.5 秒留在本地：太短的录音不会上传任何内容
    if (recordedFor() >= MinRecordingMs)
        flush();
}

void VoiceBackend::flush()
{
    if (m_client.status() != XiaozhiClient::Ready)
        return;
    if (!m_listenSent) {
        m_client.sendListenStart();
        m_listenSent = true;
        m_ignore = false;
        m_mcp.setBlocked(QString());
    }
    for (const QByteArray &frame : qAsConst(m_queue))
        m_client.sendAudio(frame);
    m_queue.clear();
    if (m_stopPending) {
        m_stopPending = false;
        m_client.sendListenStop();
    }
}

void VoiceBackend::onReady(int sampleRate)
{
    if (!m_decoder.open(sampleRate)) {
        m_client.close();
        setService(QStringLiteral("离线"));
        failTurn(QStringLiteral("不支持服务器的音频格式"));
        return;
    }
    setService(QStringLiteral("已就绪"));
    if ((state() == Recording && recordedFor() >= MinRecordingMs) || m_stopPending)
        flush();
}

void VoiceBackend::onClosed(const QString &reason, bool wasReady)
{
    qInfo().noquote() << "connection closed:" << reason;
    if (!wasReady) {
        // 地址或 token 可能已失效，下次重新查询
        m_url.clear();
        setService(QStringLiteral("离线"));
        m_retry.start(qMin(60, 5 << qMin(m_retryCount++, 4)) * 1000);
    }
    const bool untouched = state() == Recording && !m_listenSent;
    if (wasReady && untouched) {
        ensureConnected();  // 还没上传过内容，换一条连接继续
        return;
    }
    if (state() == Recording || state() == Recognizing || (state() == Replying && !m_draining))
        failTurn(reason);
    // 空闲时服务器会主动断开，这是正常的，下次按下时再连
}

void VoiceBackend::failTurn(const QString &error)
{
    qWarning().noquote() << "turn failed:" << error;
    const bool midTurn = state() == Recording || state() == Recognizing || state() == Replying;
    m_audio->stopCapture();
    m_audio->stopPlayback();
    m_replyTimeout.stop();
    m_queue.clear();
    m_stopPending = false;
    resetPlaybackState();
    if (midTurn) {
        m_client.sendAbort();
        ignoreCurrentTurn();
    }
    setError(error);
}

void VoiceBackend::resetPlaybackState()
{
    m_draining = m_nextSegment = m_nextSegmentDone = false;
    m_held.clear();
}

void VoiceBackend::finishTurn()
{
    if (state() != Replying)
        return;
    m_replyTimeout.stop();
    m_audio->stopPlayback();
    resetPlaybackState();
    setState(Idle);
}
