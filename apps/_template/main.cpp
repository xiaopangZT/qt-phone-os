#include "notestore.h"

#include <phone/application.h>

#include <QQmlContext>

int main(int argc, char *argv[])
{
    // Phone::Application 负责输入法环境、QML 引擎、import Phone.Sdk 1.0，
    // 以及上下文属性 phoneApp（appId / appDir / dataDir）和 phoneSystem（系统服务）。
    Phone::Application app(argc, argv);

    // C++ 后端：在加载 QML 之前注册给 QML 使用。数据一律放在 dataDir 下，卸载时会一起删除。
    NoteStore notes(app.dataDir());
    app.engine().rootContext()->setContextProperty(QStringLiteral("noteStore"), &notes);

    return app.run(QUrl(QStringLiteral("qrc:/main.qml")));
}
