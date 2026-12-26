// SDK 的应用窗口：
// - 没有弹出的软键盘一直在窗口下方。窗口创建时高度还是 0，以前键盘会从屏幕顶部滑下去，每个应用启动时都闪一下。
// - 退出时界面先于 C++ 后端销毁。以前反过来，每个用到后端的绑定都会报 TypeError。
#include <phone/application.h>

#include <QInputMethod>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

class TestAppWindow : public QObject
{
    Q_OBJECT

    Phone::Application &m_app;
    QQuickWindow *m_window = nullptr;
    QQuickItem *m_keyboard = nullptr;

    // 接下来 ms 毫秒里键盘露出来的最大高度
    qreal exposedDuring(int ms)
    {
        qreal exposed = 0;
        QTimer sampler;
        connect(&sampler, &QTimer::timeout, this, [&] { exposed = qMax(exposed, m_window->height() - m_keyboard->y()); });
        sampler.start(5);
        QTest::qWait(ms);
        return exposed;
    }

public:
    explicit TestAppWindow(Phone::Application &app) : m_app(app) {}

private slots:
    void initTestCase()
    {
        m_app.engine().loadData("import QtQuick 2.15\nimport Phone.Sdk 1.0\nAppWindow { TextInput { objectName: \"input\" } }");
        if (m_app.engine().rootObjects().isEmpty())
            QSKIP("AppWindow cannot be loaded: virtual keyboard QML modules are missing");
        m_window = qobject_cast<QQuickWindow *>(m_app.engine().rootObjects().first());
        QVERIFY(m_window);
        for (QQuickItem *item : m_window->contentItem()->childItems()) {
            if (QByteArray(item->metaObject()->className()).startsWith("InputPanel"))
                m_keyboard = item;
        }
        QVERIFY(m_keyboard);
    }

    void keyboardStaysHiddenDuringStartup()
    {
        QCOMPARE(exposedDuring(400), 0.0);
        QVERIFY(m_keyboard->height() > 0);
    }

    void keyboardStaysHiddenWhenWindowGrows()
    {
        m_window->setHeight(600);
        QTest::qWait(300);
        m_window->setHeight(1240);
        QCOMPARE(exposedDuring(400), 0.0);
    }

    void keyboardShowsAboveGestureBar()
    {
        auto *input = m_window->findChild<QQuickItem *>("input");
        QVERIFY(input);
        m_window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_window));
        input->forceActiveFocus();
        QGuiApplication::inputMethod()->show();
        const int bottomInset = m_window->property("bottomInset").toInt();
        QTRY_COMPARE(m_keyboard->y(), m_window->height() - m_keyboard->height() - bottomInset);
        QGuiApplication::inputMethod()->hide();
        QTRY_COMPARE(m_keyboard->y(), qreal(m_window->height()));
    }

    // 放在最后：run() 返回时窗口已经销毁
    void uiIsDestroyedBeforeBackend()
    {
        QTemporaryDir dir;
        QFile qml(dir.filePath("main.qml"));
        QVERIFY(qml.open(QIODevice::WriteOnly));
        qml.write("import Phone.Sdk 1.0\nAppWindow { property int value: backend.interval }");
        qml.close();

        QSignalSpy warnings(&m_app.engine(), &QQmlEngine::warnings);
        {
            QTimer backend;  // 和各应用的 main() 一样：后端是局部变量，比引擎先销毁
            m_app.engine().rootContext()->setContextProperty("backend", &backend);
            QTimer::singleShot(100, &m_app, &QCoreApplication::quit);
            QCOMPARE(m_app.run(QUrl::fromLocalFile(qml.fileName())), 0);
        }
        QCOMPARE(warnings.count(), 0);
    }
};

int main(int argc, char *argv[])
{
    qputenv("QT_IM_MODULE", "qtvirtualkeyboard");
    qputenv("QT_QUICK_BACKEND", "software");  // offscreen 平台没有 OpenGL
    Phone::Application app(argc, argv);
    TestAppWindow test(app);
    return QTest::qExec(&test, argc, argv);
}

#include "tst_appwindow.moc"
