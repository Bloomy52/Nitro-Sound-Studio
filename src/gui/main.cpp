// Nitro Sound Studio's window: Studio.qml over a StudioController.
#include <QApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlError>
#include <QSettings>
#include <QTimer>

#include <cstdio>
#include <cstring>

#include "StudioController.h"

#ifdef Q_OS_MACOS
void installMacMediaControls(StudioController &studio);
#endif

int main(int argc, char **argv)
{
    // --smoke-test loads the window and quits (CI and packaging); --null-device plays in real time without sound.
    bool smoke = false, nullDevice = false;
    QString open;
    for (int i = 1; i < argc; ++i) {
        smoke = smoke || !std::strcmp(argv[i], "--smoke-test");
        nullDevice = nullDevice || !std::strcmp(argv[i], "--null-device");
        if (!std::strcmp(argv[i], "--open") && i + 1 < argc) open = QString::fromLocal8Bit(argv[++i]);
    }
    qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");
    QApplication app(argc, argv);
    app.setOrganizationName("Nitro Sound Studio");
    app.setApplicationName("Nitro Sound Studio");
    const QIcon icon(QStringLiteral(":/icons/ds-studio.png"));
    app.setWindowIcon(icon);
    if (smoke && icon.pixmap(32, 32).isNull()) {
        std::fputs("Nitro Sound Studio icon failed to load\n", stderr);
        return 1;
    }

    QSettings settings;
    StudioController studio(&settings, nullDevice || smoke);
#ifdef Q_OS_MACOS
    if (!nullDevice && !smoke) installMacMediaControls(studio);
#endif
    QQmlApplicationEngine engine;
    int qmlWarnings = 0;
    QObject::connect(&engine, &QQmlEngine::warnings, [&qmlWarnings](const QList<QQmlError> &list) {
        for (const QQmlError &e : list) std::fprintf(stderr, "%s\n", qPrintable(e.toString()));
        qmlWarnings += static_cast<int>(list.size());
    });
    engine.rootContext()->setContextProperty("studio", &studio);
    engine.loadFromModule("DSStudio", "Studio");
    if (engine.rootObjects().isEmpty()) {
        std::fprintf(stderr, "Studio.qml failed to load\n");
        return 1;
    }
    if (!open.isEmpty()) studio.openArchive(open);
    if (smoke) {
        // Let the first frames' bindings run: a binding error is a warning, not a load failure.
        QTimer::singleShot(400, &app, &QCoreApplication::quit);
        app.exec();
        if (qmlWarnings) {
            std::fprintf(stderr, "smoke test: %d QML warnings\n", qmlWarnings);
            return 1;
        }
        std::puts("Nitro Sound Studio smoke test passed");
        return 0;
    }
    return app.exec();
}
