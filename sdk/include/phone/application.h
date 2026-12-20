#pragma once

#include "phone/system.h"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QUrl>

namespace Phone {

// 应用入口。负责：输入法环境、QML 引擎、SDK 组件（import Phone.Sdk 1.0）、
// 以及暴露给 QML 的上下文属性 phoneApp（appId / appDir / dataDir）和
// phoneSystem（系统服务客户端 Phone::System，C++ 中用 system()）。
//
//   int main(int argc, char *argv[]) {
//       Phone::Application app(argc, argv);
//       return app.run(QUrl(QStringLiteral("qrc:/main.qml")));
//   }
class Application : public QGuiApplication
{
    Q_OBJECT
    Q_PROPERTY(QString appId READ appId CONSTANT)
    Q_PROPERTY(QString appDir READ appDir CONSTANT)
    Q_PROPERTY(QString dataDir READ dataDir CONSTANT)

public:
    Application(int &argc, char **argv);

    QString appId() const;
    QString appDir() const;
    QString dataDir() const;

    QQmlApplicationEngine &engine() { return m_engine; }
    System &system() { return m_system; }

    // 加载主 QML 并进入事件循环；加载失败返回 1。
    int run(const QUrl &mainQml);

private:
    static int &prepareEnvironment(int &argc);

    System m_system;
    QQmlApplicationEngine m_engine;
};

} // namespace Phone
