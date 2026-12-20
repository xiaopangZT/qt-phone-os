#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>
#include <memory>

namespace Phone {

// 一次系统服务调用的结果。finished(ok, error) 只发一次，之后对象自行 deleteLater。
// 服务不可用或超时也会以失败结束，不会卡住调用方。
class Reply : public QObject
{
    Q_OBJECT
    // 不叫 finished：QML 里同名属性会盖住 finished 信号
    Q_PROPERTY(bool done READ isFinished NOTIFY finished)
    Q_PROPERTY(bool ok READ ok NOTIFY finished)
    Q_PROPERTY(QString error READ error NOTIFY finished)

public:
    bool isFinished() const { return m_finished; }
    bool ok() const { return m_finished && m_error.isEmpty(); }
    QString error() const { return m_error; }

signals:
    void finished(bool ok, const QString &error);

private:
    friend class System;
    explicit Reply(QObject *parent) : QObject(parent) {}
    void finish(const QString &error);

    bool m_finished = false;
    QString m_error;
};

// 系统服务客户端（ADR 0004）。QML 中是单例 PhoneSystem（import Phone.Sdk 1.0）。
//
//   Phone::System sys;
//   connect(sys.showToast("你好"), &Phone::Reply::finished, [](bool ok, const QString &err) { ... });
class System : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ isAvailable NOTIFY availableChanged)
    Q_PROPERTY(int systemVersion READ systemVersion NOTIFY infoChanged)
    Q_PROPERTY(QString serverUrl READ serverUrl NOTIFY infoChanged)

public:
    static constexpr const char *DefaultUrl = "local:phone.system";
    static constexpr int DefaultTimeoutMs = 3000;

    // 连接 DefaultUrl，调用方身份取自环境变量 PHONE_APP_ID。
    explicit System(QObject *parent = nullptr);
    System(const QUrl &url, const QString &callerId, QObject *parent = nullptr);
    ~System() override;

    // 每次调用最多等多久（含等待连上服务）。
    void setTimeout(int ms);

    bool isAvailable() const;
    int systemVersion() const;
    QString serverUrl() const;

    Q_INVOKABLE Phone::Reply *requestHome();
    Q_INVOKABLE Phone::Reply *launchApp(const QString &appId);
    Q_INVOKABLE Phone::Reply *showToast(const QString &text);

signals:
    void availableChanged();
    void infoChanged();

private:
    struct Private;
    // fn 在连上服务后发起实际调用；返回值经 Reply 交给调用方。
    Reply *call(const std::function<void(Reply *)> &send);
    std::unique_ptr<Private> d;
};

} // namespace Phone
