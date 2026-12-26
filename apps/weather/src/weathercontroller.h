#pragma once

#include "currentweather.h"
#include "qweatherclient.h"

#include <QDateTime>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <functional>

// 控制器的外部条件。测试时换成临时目录、假服务器和可以拨动的时钟。
struct WeatherConfig
{
    QString credentialsDir;  // ed25519-private.pem 和 qweather.txt 所在目录
    QUrl apiUrl;             // 空：https://<凭据里的 host>
    std::function<QDateTime()> now = [] { return QDateTime::currentDateTime(); };
    int requestTimeoutMs = 10 * 1000;
    int clockCheckMs = 5 * 1000;         // 等系统时间同步时，隔多久看一次
    int credentialsCheckMs = 30 * 1000;  // 凭据有问题时，隔多久看一次

    // 正式运行的配置：凭据在 <系统根目录>/config/weather，由 tools/weather-key.sh 放好。
    // fakeServer 不为空时改用这个地址，并且只读 <dataDir>/test-credentials：真实私钥不能用在假服务器上。
    static WeatherConfig forApp(const QString &appDir, const QString &dataDir, const QString &fakeServer);
};

// 界面用到的唯一 C++ 对象，也是唯一的测试接缝。构造后立即开始加载当前城市的天气。
class WeatherController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(Status status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool canRetry READ canRetry NOTIFY changed)
    Q_PROPERTY(bool hasWeather READ hasWeather NOTIFY changed)
    Q_PROPERTY(QString cityName READ cityName NOTIFY changed)
    Q_PROPERTY(QString dateText READ dateText NOTIFY changed)
    Q_PROPERTY(QString temperature READ temperature NOTIFY changed)
    Q_PROPERTY(QString condition READ condition NOTIFY changed)
    Q_PROPERTY(QString conditionIcon READ conditionIcon NOTIFY changed)
    Q_PROPERTY(QString windDirection READ windDirection NOTIFY changed)
    Q_PROPERTY(QString windScale READ windScale NOTIFY changed)
    Q_PROPERTY(QString humidity READ humidity NOTIFY changed)
    Q_PROPERTY(QStringList attributions READ attributions NOTIFY changed)

public:
    enum Status {
        Loading,
        Ready,
        MissingCredentials,  // 定时检查，放好后自动恢复
        InvalidCredentials,  // 同上，改好后自动恢复
        WaitingForClock,     // 系统时间还没同步，定时检查，恢复后自动加载
        Failed,              // 请求失败，等用户重试
    };
    Q_ENUM(Status)

    explicit WeatherController(WeatherConfig config, QObject *parent = nullptr);

    Status status() const { return m_status; }
    QString message() const { return m_message; }  // 给用户看的说明，正常时为空
    bool canRetry() const { return m_status == Failed; }

    bool hasWeather() const { return m_weather.isValid(); }
    QString cityName() const;
    QString dateText() const;  // 城市当地日期，如“12月25日 周五”；系统时间不对时为空
    QString temperature() const { return m_weather.temperature; }
    QString condition() const { return m_weather.condition; }
    QString conditionIcon() const { return m_weather.icon; }
    QString windDirection() const { return m_weather.windDirection; }
    QString windScale() const { return m_weather.windScale; }
    QString humidity() const { return m_weather.humidity; }
    QStringList attributions() const { return m_weather.attributions; }  // 按原样显示（和风的要求）

    Q_INVOKABLE void retry();

signals:
    void changed();

private:
    void load();
    void onFinished(const QWeatherClient::Result &result);
    void setStatus(Status status, const QString &message = QString());

    WeatherConfig m_config;
    QWeatherClient m_client;
    QTimer m_recheck;
    Status m_status = Loading;
    QString m_message;
    CurrentWeather m_weather;
};
