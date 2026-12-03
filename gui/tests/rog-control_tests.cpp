#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>

#include "daemon_client.h"
#include "theme.h"

class RogControlTests : public QObject {
    Q_OBJECT

private slots:
    void testThemeParsesColorsToml() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile f(dir.path() + "/colors.toml");
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream out(&f);
        out << "background = \"#101218\"\n";
        out << "foreground = \"#F0F4F8\"\n";
        out << "accent = \"#00FFD0\"\n";
        f.close();

        Theme theme(dir.path());
        QCOMPARE(theme.background(), QColor("#101218"));
        QCOMPARE(theme.foreground(), QColor("#F0F4F8"));
        QCOMPARE(theme.accent(), QColor("#00FFD0"));
    }

    void testThemeFallsBackWhenMissing() {
        Theme theme("/nonexistent/omarchy/theme/dir");
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
    }

    void testQmlLoadsOffscreen() {
        QQuickStyle::setStyle("Material");
        Theme theme("/nonexistent/omarchy/theme/dir");
        DaemonClient daemon("/tmp/rog-control-nonexistent-test.sock");

        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("daemon", &daemon);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
    }
};

QTEST_MAIN(RogControlTests)
#include "rog-control_tests.moc"
