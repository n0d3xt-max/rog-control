// rog-control — Native C++/Qt Quick Omarchy control suite for ASUS ROG hardware.

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QUrl>

#include "daemon_client.h"
#include "theme.h"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("rog-control");
    app.setApplicationVersion("0.1.0");
    app.setDesktopFileName("rog-control");
    app.setWindowIcon(QIcon::fromTheme("rog-control"));

    QQuickStyle::setStyle("Material");

    Theme theme;
    DaemonClient daemon;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("daemon", &daemon);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty()) return 1;

    return app.exec();
}
