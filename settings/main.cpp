#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>

int main(int argc, char *argv[]) {
    // Outside GNOME and KDE, Qt only follows the desktop's dark or light preference through the portal theme.
    if(qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME"))
        qputenv("QT_QPA_PLATFORMTHEME", "xdgdesktopportal");

    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName("Angland");
    QGuiApplication::setApplicationName("Angland Settings");
    QGuiApplication::setDesktopFileName("angland-settings");
    QQuickStyle::setStyle("Basic");

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    // `angland-settings calendars` opens that page.
    if(const QStringList arguments{QGuiApplication::arguments()}; arguments.size() > 1)
        engine.setInitialProperties({{"startPage", arguments.at(1)}});
    engine.loadFromModule("AnglandSettings", "Main");
    return app.exec();
}
