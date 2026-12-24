#pragma once

#include "backend.h"
#include "mcpserver.h"
#include "opuscodec.h"
#include "otaclient.h"
#include "xiaozhiclient.h"

#include <memory>

class AppSettings;
class AudioIo;

// 真实后端：把录音、编解码、小智协议和 MCP 串成对话流程。
class VoiceBackend : public Backend
{
    Q_OBJECT

public:
    VoiceBackend(AppSettings *settings, ToolProvider *tools, std::unique_ptr<AudioIo> audio, const QString &version, QObject *parent = nullptr);
    ~VoiceBackend() override;

    void start();              // 查询服务器并提前连接
    void refreshTools();       // 工具列表变了：空闲时重连，让服务器重新获取
    OtaClient &ota() { return m_ota; }
    void setReplyTimeout(int ms) { m_replyTimeout.setInterval(ms); }

protected:
    QString blockReason() const override;
    void doStart(State previous) override;
    void doStop() override;
    void doCancel() override;

private:
    void ensureConnected();
    void queryServer();
    void flush();
    void ignoreCurrentTurn();
    void failTurn(const QString &error);
    void finishTurn();
    void resetPlaybackState();
    void onFrame(const QByteArray &pcm);
    void onReady(int sampleRate);
    void onClosed(const QString &reason, bool wasReady);

    AppSettings *m_settings;
    std::unique_ptr<AudioIo> m_audio;
    OtaClient m_ota;
    XiaozhiClient m_client;
    McpServer m_mcp;
    VoiceEncoder m_encoder;
    VoiceDecoder m_decoder;
    QString m_version;

    QUrl m_url;       // 查询到的服务器地址；为空表示要先查询
    QString m_token;  // 只放在内存里
    QTimer m_retry;
    int m_retryCount = 0;
    QTimer m_replyTimeout;

    QVector<QByteArray> m_queue;  // 还没发出去的 Opus 帧
    bool m_listenSent = false;    // 这一轮已经发过 listen start
    bool m_stopPending = false;   // 已松手，等连接就绪后发 listen stop
    bool m_ignore = false;        // 忽略上一轮（被取消或打断）的结果
    bool m_draining = false;      // 服务器已说完，正在放剩余的声音
    bool m_nextSegment = false;   // 放剩余声音时服务器又开始说下一段，声音先存在 m_held
    bool m_nextSegmentDone = false;
    QByteArray m_held;
    bool m_refreshPending = false;
};
