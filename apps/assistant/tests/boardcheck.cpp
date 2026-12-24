// 真机检查：不经过界面，直接驱动同一套后端代码。用法见 README.md。
#include "audioio.h"
#include "boardio.h"
#include "opuscodec.h"
#include "peripheral.h"
#include "pinmap.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSslSocket>
#include <QTextStream>
#include <QThread>
#include <QTimer>

#include <cmath>

static QTextStream out(stdout);

// 录音只在内存里统计音量，不保存
static int checkMic(QCoreApplication &app, RealBoardIo &io)
{
    Peripherals::openAudioPaths(&io);
    SystemAudioIo audio;
    VoiceEncoder encoder;
    QElapsedTimer clock;
    int frames = 0, bytes = 0;
    qint64 encodeNs = 0;
    QObject::connect(&audio, &AudioIo::failed, [&](const QString &e) { out << "failed: " << e << Qt::endl; app.exit(1); });
    QObject::connect(&audio, &AudioIo::frameCaptured, [&](const QByteArray &pcm) {
        if (frames++ == 0)
            out << "first frame after " << clock.elapsed() << " ms" << Qt::endl;
        QElapsedTimer t;
        t.start();
        bytes += encoder.encode(pcm).size();
        encodeNs += t.nsecsElapsed();
        int peak = 0;
        const auto *s = reinterpret_cast<const qint16 *>(pcm.constData());
        for (int i = 0; i < pcm.size() / 2; ++i)
            peak = qMax(peak, std::abs(int(s[i])));
        if (frames % 5 == 0)
            out << "level " << QString::number(AudioIo::level(pcm), 'f', 2) << " peak " << peak << Qt::endl;
    });
    clock.start();
    audio.startCapture();
    QTimer::singleShot(3000, &app, [&] {
        audio.stopCapture();
        out << frames << " frames in 3 s, opus " << bytes << " bytes, encode " << encodeNs / qMax(1, frames) / 1000 << " us/frame" << Qt::endl;
        app.exit(frames > 40 ? 0 : 1);
    });
    return app.exec();
}

static int checkTone(QCoreApplication &app, RealBoardIo &io)
{
    Peripherals::openAudioPaths(&io);
    SystemAudioIo audio;
    QObject::connect(&audio, &AudioIo::failed, [&](const QString &e) { out << "failed: " << e << Qt::endl; app.exit(1); });
    QElapsedTimer clock;
    QObject::connect(&audio, &AudioIo::playbackFinished, [&] {
        out << "played 1000 ms tone in " << clock.elapsed() << " ms" << Qt::endl;
        app.exit(0);
    });
    QByteArray pcm(24000 * 2, '\0');
    auto *s = reinterpret_cast<qint16 *>(pcm.data());
    for (int i = 0; i < 24000; ++i)
        s[i] = qint16(3000 * std::sin(i * 2 * M_PI * 440 / 24000));
    clock.start();
    audio.startPlayback(24000);
    audio.play(pcm);
    audio.finishPlayback();
    QTimer::singleShot(5000, &app, [&] { out << "timeout" << Qt::endl; app.exit(1); });
    return app.exec();
}

// 对话的真实节奏：录一段、放一段，立刻再来，中间不停顿
static int checkTurns(QCoreApplication &app, RealBoardIo &io)
{
    Peripherals::openAudioPaths(&io);
    SystemAudioIo audio;
    int turn = 0, frames = 0;
    bool ok = true;
    const auto record = [&] {
        frames = 0;
        audio.startCapture();
        QTimer::singleShot(600, &app, [&] {
            audio.stopCapture();
            ok = ok && frames >= 7;
            out << "turn " << turn << ": " << frames << " frames, ";
            audio.startPlayback(24000);
            audio.play(QByteArray(24000, '\0'));  // 0.5 秒静音
            audio.finishPlayback();
        });
    };
    QObject::connect(&audio, &AudioIo::failed, [&](const QString &e) { out << "failed: " << e << Qt::endl; app.exit(1); });
    QObject::connect(&audio, &AudioIo::frameCaptured, [&] { ++frames; });
    QObject::connect(&audio, &AudioIo::playbackFinished, &app, [&] {
        out << "played" << Qt::endl;
        if (++turn == 5)
            app.exit(ok ? 0 : 1);
        else
            record();
    }, Qt::QueuedConnection);
    record();
    QTimer::singleShot(12000, &app, [&] { out << "timeout" << Qt::endl; app.exit(1); });
    return app.exec();
}

static bool call(BoardIo &io, const QString &id, const QJsonObject &arguments)
{
    const auto device = Peripherals::builtin(id, &io);
    QString error;
    const ToolResult r = device->open(&error) ? device->call(arguments) : ToolResult::failure(error);
    out << id << ": " << (r.ok ? "ok " : "FAILED ") << r.text << Qt::endl;
    return r.ok;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    out.setCodec("UTF-8");
    RealBoardIo io;
    const QString what = app.arguments().value(1);
    if (what == "ssl") {
        out << "ssl " << QSslSocket::supportsSsl() << " " << QSslSocket::sslLibraryVersionString() << Qt::endl;
        return QSslSocket::supportsSsl() ? 0 : 1;
    }
    if (what == "mic")
        return checkMic(app, io);
    if (what == "tone")
        return checkTone(app, io);
    if (what == "turns")
        return checkTurns(app, io);
    if (what == "led") {
        bool ok = true;
        for (const char *color : { "red", "green", "blue", "white", "off", "blink" }) {
            ok = call(io, "rgb_led", { { "color", color } }) && ok;
            QThread::msleep(600);
        }
        return ok ? 0 : 1;
    }
    if (what == "query")  // 只读
        return call(io, "volume", {}) && call(io, "brightness", {}) ? 0 : 1;
    out << "usage: assistant_boardcheck ssl|mic|tone|turns|led|query" << Qt::endl;
    return 2;
}
