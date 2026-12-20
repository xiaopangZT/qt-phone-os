#include <phone/application.h>

int main(int argc, char *argv[])
{
    Phone::Application app(argc, argv);
    return app.run(QUrl(QStringLiteral("qrc:/main.qml")));
}
