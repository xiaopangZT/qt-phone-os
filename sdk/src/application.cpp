#include "phone/application.h"

#include "crashhandler.h"

#include <QDir>
#include <QQmlContext>

static void initSdkResources()
{
    Q_INIT_RESOURCE(phonesdk);
}

namespace Phone {

int &Application::prepareEnvironment(int &argc)
{
    // 软键盘在应用进程内（ADR 0008）。Qt Wayland 会打印 "not supported at client-side" 警告，但仍会加载并正常工作。
    if (qEnvironmentVariableIsEmpty("QT_IM_MODULE"))
        qputenv("QT_IM_MODULE", "qtvirtualkeyboard");
    // 在 GUI 线程渲染（ADR 0009）：threaded 渲染循环在窗口被 xdg close 关闭时，
    // 渲染线程会对已销毁的 wl_surface 调 eglMakeCurrent，Mali 驱动里 SIGSEGV。
    if (qEnvironmentVariableIsEmpty("QSG_RENDER_LOOP"))
        qputenv("QSG_RENDER_LOOP", "basic");
    initSdkResources();
    installCrashHandler();
    return argc;
}

Application::Application(int &argc, char **argv)
    : QGuiApplication(prepareEnvironment(argc), argv)
{
    if (!appId().isEmpty())
        setApplicationName(appId());
    m_engine.addImportPath(QStringLiteral("qrc:/phone/qml"));
    qRegisterMetaType<Phone::Reply *>();
    m_engine.rootContext()->setContextProperty(QStringLiteral("phoneApp"), this);
    m_engine.rootContext()->setContextProperty(QStringLiteral("phoneSystem"), &m_system);
    if (!dataDir().isEmpty())
        QDir().mkpath(dataDir());
}

QString Application::appId() const { return qEnvironmentVariable("PHONE_APP_ID"); }
QString Application::appDir() const
{
    const QString dir = qEnvironmentVariable("PHONE_APP_DIR");
    return dir.isEmpty() ? QDir::currentPath() : dir;
}
QString Application::dataDir() const { return qEnvironmentVariable("PHONE_APP_DATA"); }

int Application::run(const QUrl &mainQml)
{
    m_engine.load(mainQml);
    if (m_engine.rootObjects().isEmpty())
        return 1;
    const int code = exec();
    // 应用的 C++ 后端通常是 main() 里的局部变量，比引擎先销毁。界面要在那之前销毁，否则绑定会报 TypeError。
    qDeleteAll(m_engine.rootObjects());
    return code;
}

} // namespace Phone
