#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include "streamcontroller.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);

    // QSettings 的存储位置：HKCU\Software\RTSP\RTSPController
    QCoreApplication::setOrganizationName("RTSP");
    QCoreApplication::setApplicationName("RTSPController");

    QQmlApplicationEngine engine;

    StreamController streamController;
    engine.rootContext()->setContextProperty("streamController", &streamController);

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);
    engine.loadFromModule("RTSP", "Main");

    return QGuiApplication::exec();
}
