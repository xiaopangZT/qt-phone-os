#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

class BootRestore;
struct pa_context;
struct pa_threaded_mainloop;

// 系统音量：PulseAudio 默认输出的音量（libpulse 异步接口，回调在它自己的线程，转回主线程处理）。
// 音量要自己保存：PulseAudio 的存档按 machine-id 命名，而板子每次开机都会生成新的 machine-id。
// 声卡的 "Playback Path" 为 OFF 时不会出声，调音量时把它切到喇叭。
class AudioControl : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ isAvailable NOTIFY changed)
    Q_PROPERTY(int percent READ percent WRITE setPercent NOTIFY changed)
    Q_PROPERTY(QString reason READ reason NOTIFY changed)

public:
    explicit AudioControl(BootRestore *restore, QObject *parent = nullptr);
    ~AudioControl() override;

    bool isAvailable() const { return m_available; }
    int percent() const { return m_percent; }
    QString reason() const { return m_available ? QString() : m_reason; }
    void setPercent(int percent);
    Q_INVOKABLE void save();  // 松手时调用：记下来供开机恢复

    // "Playback Path" 为 OFF 时切到 SPK。返回切换后的值；没有这个控件返回空。
    static QString ensureSpeakerPath();

signals:
    void changed();

private:
    void open();
    void close();
    void query();
    void send();
    void fail(const QString &reason);
    void onSink(const QString &name, int channels, int percent, bool muted);

    BootRestore *m_restore;
    pa_threaded_mainloop *m_loop = nullptr;
    pa_context *m_context = nullptr;
    QTimer m_retry;
    bool m_available = false;
    bool m_muted = false;
    // 拖动时音量变化很密，而服务端处理一次可能要几十毫秒。同一时间只发一条，完成后再发最新值，
    // 否则命令会排队，应用退出时最后几条就丢了。发送期间忽略服务端回报的旧值。
    bool m_sending = false;
    int m_sentPercent = -1;
    bool m_pathChecked = false;
    int m_channels = 2;
    int m_percent = 0;
    QString m_sink;
    QString m_reason = QStringLiteral("正在连接声音服务…");
};
