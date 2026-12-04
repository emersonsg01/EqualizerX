// Tesseract Equalizer desktop UI. It is only a client of TesseractEqualizerService: closing
// this window (or quitting the UI) never stops audio processing.
//
// Developer options:
//   --page <n>          open on page n
//   --mini              also open the floating window
//   --screenshot <png>  save a screenshot of the main window and quit
//                       (the floating window, if open, goes to <png>-mini.png)
//   --delay <ms>        when to take the screenshot (default 4000)
//   --background        start in the tray only (used by "start with the system")
//   --export-icon <f>   write the tesseract icon (.ico multi-size, or .png 256 px) and exit

#include "app_controller.hpp"

#include "eqx/common/version.hpp"

#include <QApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QString>
#include <QTimer>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);

    const auto qs = [](std::string_view s) {
        return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size()));
    };
    QApplication::setApplicationName(qs(eqx::version::kProductName));
    QApplication::setApplicationVersion(qs(eqx::version::kVersion));
    QApplication::setOrganizationName(qs(eqx::version::kCompanyName));
    QApplication::setWindowIcon(AppController::tesseractIcon());
    // The tray keeps the UI process alive when the window is hidden.
    QApplication::setQuitOnLastWindowClosed(false);

    int initialPage = 0;
    bool openMini = false;
    QString screenshot;
    int screenshotDelayMs = 4000;
    bool startHidden = false;
    const QStringList args = QApplication::arguments();
    for (int i = 1; i < args.size(); ++i) {
        if (args[i] == QLatin1String("--page") && i + 1 < args.size())
            initialPage = args[++i].toInt();
        else if (args[i] == QLatin1String("--mini"))
            openMini = true;
        else if (args[i] == QLatin1String("--screenshot") && i + 1 < args.size())
            screenshot = args[++i];
        else if (args[i] == QLatin1String("--delay") && i + 1 < args.size())
            screenshotDelayMs = args[++i].toInt();
        else if (args[i] == QLatin1String("--background"))
            startHidden = true;
        else if (args[i] == QLatin1String("--export-icon") && i + 1 < args.size()) {
            const QString path = args[++i];
            if (path.endsWith(QLatin1String(".png"), Qt::CaseInsensitive))
                return AppController::tesseractIcon().pixmap(256, 256).save(path) ? 0 : 1;
            return AppController::writeIcoFile(path) ? 0 : 1;
        }
    }

    AppController controller;
    if (!controller.trayAvailable())
        QApplication::setQuitOnLastWindowClosed(true);

    QQuickStyle::setStyle(QStringLiteral("Material"));

    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("initialPage"), initialPage},
                                 {QStringLiteral("startMini"), openMini},
                                 {QStringLiteral("startHidden"),
                                  startHidden && controller.trayAvailable()}});
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("EqualizerX", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;

    if (!screenshot.isEmpty()) {
        QTimer::singleShot(screenshotDelayMs, &app, [&engine, screenshot] {
            if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first()))
                window->grabWindow().save(screenshot);
            if (auto* mini = engine.rootObjects().first()->findChild<QQuickWindow*>(
                    QStringLiteral("miniWindow"));
                mini && mini->isVisible()) {
                QString path = screenshot;
                path.insert(path.lastIndexOf(QLatin1Char('.')), QStringLiteral("-mini"));
                mini->grabWindow().save(path);
            }
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
