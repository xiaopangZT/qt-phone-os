#pragma once

#include "citylistmodel.h"
#include "citysearch.h"
#include "citystore.h"
#include "citytemperatures.h"
#include "currentweather.h"
#include "dailyforecast.h"
#include "qweatherclient.h"

#include <QDateTime>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <functional>
#include <tuple>

// 控制器的外部条件。测试时换成临时目录、假服务器和可以拨动的时钟。
struct WeatherConfig
{
    QString credentialsDir;  // ed25519-private.pem 和 qweather.txt 所在目录
    QString dataDir;         // 保存当前城市、历史城市和天气缓存；空：不保存
    QUrl apiUrl;             // 空：https://<凭据里的 host>
    std::function<QDateTime()> now = [] { return QDateTime::currentDateTime(); };
    QString mockScene;       // 不为空时用内置的模拟数据，不读凭据也不发请求，见 mockdata.h
    QVector<City> popularCities = City::popular();
    int requestTimeoutMs = 10 * 1000;
    int clockCheckMs = 5 * 1000;         // 等系统时间同步时，隔多久看一次
    int credentialsCheckMs = 30 * 1000;  // 凭据有问题时，隔多久看一次
    int searchDelayMs = 400;             // 输入停顿多久后联网搜索
    int switchWaitMs = 1500;             // 切换城市时，等多久还没有新数据就先显示缓存
    int tickMs = 30 * 1000;              // 隔多久看一次有没有到刷新时间、昼夜和日期有没有变

    // 正式运行的配置：凭据在 <系统根目录>/config/weather，由 tools/weather-key.sh 放好。
    // fakeServer 不为空时改用这个地址，并且只读 <dataDir>/test-credentials：真实私钥不能用在假服务器上。
    // 数据在 dataDir 里，更新应用时保留（ADR 0005）；用假服务器时在 <dataDir>/test-data。
    static WeatherConfig forApp(const QString &appDir, const QString &dataDir, const QString &fakeServer,
                                const QString &mockScene = QString());
};

// 界面用到的唯一 C++ 对象，也是唯一的测试接缝。构造后立即开始加载当前城市的天气。
class WeatherController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(Status status READ status NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool canRetry READ canRetry NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(bool hasWeather READ hasWeather NOTIFY changed)
    Q_PROPERTY(QAbstractItemModel *cities READ cities CONSTANT)
    Q_PROPERTY(QString searchMessage READ searchMessage NOTIFY searchMessageChanged)
    Q_PROPERTY(QStringList listAttributions READ listAttributions NOTIFY listAttributionsChanged)
    Q_PROPERTY(bool switching READ switching NOTIFY changed)
    Q_PROPERTY(QString cityName READ cityName NOTIFY changed)
    Q_PROPERTY(QString dateText READ dateText NOTIFY changed)
    Q_PROPERTY(QString updatedText READ updatedText NOTIFY changed)
    Q_PROPERTY(QString temperature READ temperature NOTIFY changed)
    Q_PROPERTY(QString condition READ condition NOTIFY changed)
    Q_PROPERTY(QString conditionIcon READ conditionIcon NOTIFY changed)
    Q_PROPERTY(QString windDirection READ windDirection NOTIFY changed)
    Q_PROPERTY(QString windScale READ windScale NOTIFY changed)
    Q_PROPERTY(QString humidity READ humidity NOTIFY changed)
    Q_PROPERTY(QString high READ high NOTIFY changed)
    Q_PROPERTY(QString low READ low NOTIFY changed)
    Q_PROPERTY(QString sunrise READ sunrise NOTIFY changed)
    Q_PROPERTY(QString sunset READ sunset NOTIFY changed)
    Q_PROPERTY(QVariantList forecast READ forecast NOTIFY changed)
    Q_PROPERTY(Background background READ background NOTIFY changed)
    Q_PROPERTY(QStringList attributions READ attributions NOTIFY changed)

public:
    enum Status {
        Loading,
        Ready,
        MissingCredentials,  // 定时检查，放好后自动恢复
        InvalidCredentials,  // 同上，改好后自动恢复
        WaitingForClock,     // 系统时间还没同步，定时检查，恢复后自动加载
        Failed,              // 请求失败。除了认证失败，都会定时重试；用户也可以手动重试
    };
    Q_ENUM(Status)

    enum Background { Clear, Cloudy, Rain, Snow, Haze, Night, WetNight };
    Q_ENUM(Background)

    explicit WeatherController(WeatherConfig config, QObject *parent = nullptr);

    Status status() const { return m_status; }
    QString message() const { return m_message; }  // 给用户看的说明，正常时为空
    bool canRetry() const { return m_status == Failed; }
    // 有缓存时也要显示的说明。断网这类会自己恢复的情况为空，界面照常显示缓存
    QString notice() const;

    bool hasWeather() const { return m_weather.isValid(); }
    // 历史城市和热门城市，搜索时是其中匹配的，再加上联网的结果。每行：cityId、name、region、section、current、removable、temperature、icon
    QAbstractItemModel *cities() const { return m_cityList; }
    QString searchMessage() const;  // 搜索的状态：正在搜索、没有找到、出错的原因；不用说明时为空
    QStringList listAttributions() const { return m_temperatures.attributions(); }  // 列表温度的来源标注
    // 选了新城市，界面上还是原来城市的天气。这时淡出，变回 false 时淡入
    bool switching() const { return m_city.id != m_shownCity.id; }
    QString cityName() const { return m_shownCity.name; }
    QString dateText() const;  // 城市当地日期，如“12月25日 周五”；系统时间不对时为空
    // 如“更新于 20:45”，不是今天更新的带上日期。数据没超过 1 小时、没有数据时为空；系统时间不对时总是显示
    QString updatedText() const;
    QString temperature() const { return m_weather.temperature; }
    QString condition() const { return m_weather.condition.text; }
    QString conditionIcon() const;
    QString windDirection() const { return m_weather.windDirection; }
    QString windScale() const { return m_weather.windScale; }
    QString humidity() const { return m_weather.humidity; }
    // 今天的。没有数据时是“--”
    QString high() const;
    QString low() const;
    QString sunrise() const;
    QString sunset() const;
    // 今天之后的 5 天，每项：weekday、date、dayText、dayIcon、nightText、nightIcon、low、high（显示的整数）、
    // lowValue、highValue（原始温度，用来取颜色）、barStart、barEnd（在 5 天整体温度范围里的位置，0–1）
    QVariantList forecast() const;
    Background background() const;
    QStringList attributions() const { return m_attributions; }  // 按原样显示（和风的要求）

    Q_INVOKABLE void retry();
    // 切换到列表里的城市，并记入历史城市
    Q_INVOKABLE void selectCity(const QString &cityId);
    // 从历史城市里删除。正在显示的城市删除后照常显示
    Q_INVOKABLE void removeCity(const QString &cityId);

    // 立即筛选列表，输入停顿后再联网搜索。空：恢复成全部历史和热门城市
    Q_INVOKABLE void setSearchText(const QString &text);
    // 界面上能看到列表的哪几行，只请求这些行的温度。面板关闭时传 -1、-1
    Q_INVOKABLE void setVisibleRows(int first, int last);

signals:
    void changed();
    void listAttributionsChanged();
    void searchMessageChanged();

private:
    void load();
    void startOver();  // 用户重试或换了城市：清掉之前的错误，重试间隔从最短的开始
    void fetch(const char *kind, const QUrlQuery &query, QWeatherClient::Result *result);
    void onFinished();
    void updateCityList();
    void addEnglishName();
    void updateVisibleCities();
    void showCache();  // 显示当前城市的缓存；没有缓存时清空
    bool show(const CityStore::Weather &weather);  // 数据不能用时返回 false，界面不变
    void fail(QWeatherClient::Result::Error error);
    QDateTime displayTime() const;     // 当前时间；系统时间不对时用数据的获取时间
    DailyForecast::Day today() const;  // 预报里城市当地的今天；没有时无效
    // 城市的当地日期，与设备的时区无关
    QDate localDate() const;
    QDate localDateAt(const QDateTime &time) const;
    int utcOffsetSecs() const;
    bool clockIsValid() const { return QWeatherClient::isClockSet(m_config.now()); }
    bool isNight() const;
    // 界面上随时间变化的内容：日期、昼夜、更新时间
    using TimeState = std::tuple<QDate, bool, QString>;
    TimeState timeState() const;
    void notifyChanged();
    void onTick();
    void setStatus(Status status, const QString &message = QString());

    WeatherConfig m_config;
    QWeatherClient m_client;
    CityStore m_store;
    RequestGate m_gate;
    CityTemperatures m_temperatures;
    CitySearch m_search;
    QString m_searchText;
    CityListModel *const m_cityList;
    QPair<int, int> m_visibleRows { -1, -1 };
    City m_city;       // 当前城市，即用户选中的
    City m_shownCity;  // 界面上的天气属于哪个城市；切换时，新数据到达前还是原来的
    QTimer m_recheck;
    QTimer m_switchWait;
    QDateTime m_lastLoad;  // 上一次开始请求的时间
    QDateTime m_nextLoad;  // 下一次自动请求的时间；无效：没有安排
    bool m_onlyManualRetry = false;  // 认证失败
    int m_failures = 0;  // 断网或服务器出错的连续次数，决定隔多久重试
    Status m_status = Loading;
    QString m_message;
    // 实时天气和每日预报同时请求，都成功才显示
    int m_pending = 0;
    int m_loadId = 0;  // 每次加载加 1，用来丢弃旧请求的响应
    QWeatherClient::Result m_currentResult;
    QWeatherClient::Result m_dailyResult;
    CurrentWeather m_weather;
    DailyForecast m_daily;
    QDateTime m_fetchedAt;  // 上面两份数据的获取时间
    QStringList m_attributions;
    QTimer m_tick;
    TimeState m_shownState;
};
