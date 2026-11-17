#pragma once

#include <QIcon>
#include <QObject>
#include <QQmlEngine>
#include <QSystemTrayIcon>

#include <memory>

// Desktop integration exposed to QML as the `App` singleton: system tray, the
// tesseract icon and window requests coming from the tray menu.
class AppController : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(App)
    QML_SINGLETON

    Q_PROPERTY(bool trayAvailable READ trayAvailable CONSTANT)

public:
    explicit AppController(QObject* parent = nullptr);
    ~AppController() override;

    // The instance QML uses; created in main() before the engine loads.
    static AppController* instance();
    static AppController* create(QQmlEngine*, QJSEngine*);

    bool trayAvailable() const;

    // Tesseract icon drawn from its 4D projection (no image files needed).
    static QIcon tesseractIcon();

    // Writes the tesseract as a multi-size Windows .ico (PNG-compressed entries).
    static bool writeIcoFile(const QString& path);

    Q_INVOKABLE void notify(const QString& title, const QString& message);

signals:
    void showRequested();
    void miniRequested();
    void quitRequested(bool stopService);

private:
    std::unique_ptr<QSystemTrayIcon> tray_;
};
