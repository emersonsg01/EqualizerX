// EqualizerX desktop UI. It is only a client of EqualizerXService: closing
// this window never stops audio processing.

#include "eqx/common/version.hpp"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QString>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);

    const auto qs = [](std::string_view s) {
        return QString::fromUtf8(s.data(), static_cast<qsizetype>(s.size()));
    };
    QGuiApplication::setApplicationName(qs(eqx::version::kProductName));
    QGuiApplication::setApplicationVersion(qs(eqx::version::kVersion));
    QGuiApplication::setOrganizationName(qs(eqx::version::kCompanyName));

    QQuickStyle::setStyle(QStringLiteral("Material"));

    QQmlApplicationEngine engine;
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("EqualizerX", "Main");

    return app.exec();
}
