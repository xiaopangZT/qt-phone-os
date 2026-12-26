#pragma once

#include "city.h"
#include "requestgate.h"

#include <QTimer>
#include <QVector>

#include <functional>

// 联网搜索城市。输入停顿一下才发请求；输入改变后，旧关键字的结果作废。
class CitySearch
{
public:
    using Error = QWeatherClient::Result::Error;
    using Clock = std::function<QDateTime()>;

    CitySearch(QWeatherClient &client, Clock now, int delayMs, std::function<void()> changed);

    void setText(const QString &text);  // 少于 2 个字母或 1 个汉字时不联网
    const QVector<City> &results() const { return m_results; }  // 国内城市在前
    bool isSearching() const { return m_state == Searching; }
    bool isFinished() const { return m_state == Finished; }
    Error error() const { return m_error; }  // 没有找到城市不算出错

    // 查英文名（国内城市是拼音）。查不到时不回调
    void findEnglishName(const City &city, const std::function<void(const QString &)> &done);

    // 主界面请求的结果也通知这里，见 RequestGate
    void onError(Error error) { m_gate.onError(error, m_now()); }
    void resume() { m_gate.resume(); }

private:
    enum State { Idle, Searching, Finished };

    void search();
    void finish(Error error, const QVector<City> &results = {});

    QWeatherClient &m_client;
    const Clock m_now;
    const std::function<void()> m_changed;
    QTimer m_pause;
    QString m_text;
    int m_searchId = 0;  // 输入每变一次加 1，用来丢弃旧结果
    State m_state = Idle;
    Error m_error = Error::None;
    QVector<City> m_results;
    RequestGate m_gate;
};
