#include "service_client.hpp"

#include <QFile>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "eqx/ipc/endpoint.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>

#include <chrono>

namespace {

QString endpointName() {
    const auto name = eqx::ipc::kServiceEndpoint;
    return QString::fromUtf8(name.data(), static_cast<qsizetype>(name.size()));
}

QString serviceExecutablePath() {
#ifdef Q_OS_WIN
    const QString exe = QStringLiteral("TesseractEqualizerService.exe");
#else
    const QString exe = QStringLiteral("TesseractEqualizerService");
#endif
    return QDir(QCoreApplication::applicationDirPath()).filePath(exe);
}

bool isOk(const QString& response) { return response.startsWith(QStringLiteral("OK")); }

} // namespace

ServiceClient::ServiceClient(QObject* parent) : QObject(parent) {
    connect(&socket_, &QLocalSocket::connected, this, &ServiceClient::onConnected);
    connect(&socket_, &QLocalSocket::disconnected, this, &ServiceClient::onDisconnected);
    connect(&socket_, &QLocalSocket::readyRead, this, &ServiceClient::onReadyRead);
    connect(&socket_, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError e) {
        // First launch of the UI: bring the background service up automatically.
        if ((e == QLocalSocket::ServerNotFoundError || e == QLocalSocket::ConnectionRefusedError) &&
            !autoStartTried_) {
            autoStartTried_ = true;
            startService();
        }
    });

    statusTimer_.setInterval(1000);
    connect(&statusTimer_, &QTimer::timeout, this, &ServiceClient::tick);
    statusTimer_.start();

    meterTimer_.setInterval(80);
    connect(&meterTimer_, &QTimer::timeout, this, &ServiceClient::pollRoute);

    tick();
}

ServiceClient::~ServiceClient() {
    // Members are destroyed in reverse order: the socket outlives pending_ and
    // buffer_, and its destructor emits disconnected(). Cut the connections first
    // so onDisconnected() never runs on half-destroyed members.
    statusTimer_.stop();
    meterTimer_.stop();
    socket_.disconnect(this);
    socket_.abort();
}

QString ServiceClient::paramKey(const QString& path) {
    QString key = path;
    return key.replace(QLatin1Char('.'), QLatin1Char('_'));
}

QString ServiceClient::logFilePath() const {
    return QDir::toNativeSeparators(
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
        QStringLiteral("/logs/service.log"));
}

void ServiceClient::tick() {
    switch (socket_.state()) {
    case QLocalSocket::ConnectedState:
        send("STATUS", [this](const QString& r) {
            // RUNNING uptime_s=12 clients=1 backend=wasapi route=idle
            for (const QString& part : r.split(QLatin1Char(' '))) {
                if (part.startsWith(QStringLiteral("backend=")))
                    backend_ = part.mid(8);
                else if (part.startsWith(QStringLiteral("uptime_s=")))
                    uptimeSeconds_ = part.mid(9).toInt();
            }
            emit statusChanged();
        });
        break;
    case QLocalSocket::UnconnectedState:
        socket_.connectToServer(endpointName());
        break;
    default:
        break;
    }
}

void ServiceClient::onConnected() {
    setLastError({});
    emit connectedChanged();
    meterTimer_.start();
    send("VERSION", [this](const QString& r) {
        serviceVersion_ = r;
        emit serviceVersionChanged();
    });
    refreshDevices();
    refreshApps();
    tick();
}

void ServiceClient::onDisconnected() {
    pending_.clear();
    buffer_.clear();
    routePollInFlight_ = false;
    meterTimer_.stop();
    route_.clear();
    emit routeChanged();
    emit connectedChanged();
}

void ServiceClient::refreshDevices() {
    send("DEVICES JSON", [this](const QString& r) {
        if (!isOk(r))
            return setLastError(r);
        const auto doc = QJsonDocument::fromJson(jsonPayload(r));
        devices_ = doc.object().value(QStringLiteral("devices")).toArray().toVariantList();
        emit devicesChanged();
    });
}

void ServiceClient::refreshApps() {
    send("APPS JSON", [this](const QString& r) {
        if (!isOk(r))
            return setLastError(r);
        apps_ = QJsonDocument::fromJson(jsonPayload(r)).object().value(QStringLiteral("apps")).toArray().toVariantList();
        emit appsChanged();
    });
}

void ServiceClient::pollRoute() {
    if (routePollInFlight_ || !connected())
        return;
    routePollInFlight_ = true;
    send("ROUTE STATUS JSON", [this](const QString& r) {
        routePollInFlight_ = false;
        if (!isOk(r))
            return;
        route_ = QJsonDocument::fromJson(jsonPayload(r)).object().toVariantMap();
        emit routeChanged();
    });
}

void ServiceClient::startRoute(const QString& source, const QStringList& outputs) {
    if (outputs.isEmpty()) {
        emit routeCommandFinished(false, tr("Escolha pelo menos uma saída."));
        return;
    }
    const QByteArray line =
        QStringLiteral("ROUTE START %1 %2").arg(source, outputs.join(QLatin1Char(','))).toUtf8();
    send(line, [this](const QString& r) {
        const bool ok = isOk(r);
        emit routeCommandFinished(ok, ok ? QString() : r.mid(6));
        pollRoute();
    });
}

void ServiceClient::stopRoute() {
    send("ROUTE STOP", [this](const QString& r) {
        emit routeCommandFinished(isOk(r), isOk(r) ? QString() : r);
        pollRoute();
    });
}

void ServiceClient::loadParams(const QString& device) {
    if (device.isEmpty())
        return;
    send(QStringLiteral("PARAMS %1 JSON").arg(device).toUtf8(), [this, device](const QString& r) {
        if (!isOk(r))
            return setLastError(r);
        const auto params =
            QJsonDocument::fromJson(jsonPayload(r)).object().value(QStringLiteral("params")).toArray();
        for (const auto& item : params) {
            const auto p = item.toObject();
            params_.insert(paramKey(p.value(QStringLiteral("path")).toString()),
                           p.value(QStringLiteral("value")).toDouble());
        }
        paramsDevice_ = device;
        emit paramsLoaded();
    });
}

void ServiceClient::setParam(const QString& device, const QString& path, double value) {
    if (device == paramsDevice_) {
        params_.insert(paramKey(path), value);
        emit paramChanged(path);
    }
    send(QStringLiteral("SET %1 %2 %3").arg(device, path, QString::number(value, 'g', 6)).toUtf8(),
         [this](const QString& r) {
             if (!isOk(r))
                 setLastError(r);
         });
}

void ServiceClient::command(const QString& line, const QJSValue& callback) {
    QJSValue cb = callback;
    send(line.toUtf8(), [cb](const QString& r) mutable {
        if (cb.isCallable())
            cb.call({QJSValue(r)});
    });
}

double ServiceClient::millisecondsSince(const QString& steadyNs) const {
    bool ok = false;
    const qint64 then = steadyNs.toLongLong(&ok);
    if (!ok || then == 0)
        return -1.0;
    const qint64 now = std::chrono::duration_cast<std::chrono::nanoseconds>(
                           std::chrono::steady_clock::now().time_since_epoch())
                           .count();
    return static_cast<double>(now - then) / 1.0e6;
}

void ServiceClient::allowForeground() const {
#ifdef Q_OS_WIN
    AllowSetForegroundWindow(ASFW_ANY);
#endif
}

bool ServiceClient::writeBase64File(const QUrl& url, const QString& base64) const {
    QFile file(url.isLocalFile() ? url.toLocalFile() : url.toString());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(QByteArray::fromBase64(base64.toLatin1())) >= 0;
}

QString ServiceClient::readBase64File(const QUrl& url) const {
    QFile file(url.isLocalFile() ? url.toLocalFile() : url.toString());
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromLatin1(file.readAll().toBase64());
}

void ServiceClient::startService() {
    const QString program = serviceExecutablePath();
    const QString logFile = logFilePath();
    QDir().mkpath(QFileInfo(logFile).absolutePath());

    QProcess process;
    process.setProgram(program);
    process.setArguments({QStringLiteral("--log-file"), logFile});
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        constexpr unsigned long kCreateNewConsole = 0x00000010; // CREATE_NEW_CONSOLE
        constexpr unsigned long kCreateNoWindow = 0x08000000;   // CREATE_NO_WINDOW
        args->flags = (args->flags & ~kCreateNewConsole) | kCreateNoWindow;
    });
#endif
    if (!process.startDetached())
        setLastError(tr("Não foi possível iniciar %1").arg(QDir::toNativeSeparators(program)));
    else
        QTimer::singleShot(400, this, &ServiceClient::tick);
}

void ServiceClient::shutdownService() {
    if (connected())
        send("SHUTDOWN");
}

void ServiceClient::send(const QByteArray& command, Callback callback) {
    if (!connected())
        return;
    pending_.enqueue({command, std::move(callback)});
    socket_.write(command + '\n');
    socket_.flush();
}

void ServiceClient::onReadyRead() {
    buffer_.append(socket_.readAll());
    qsizetype newline = -1;
    while ((newline = buffer_.indexOf('\n')) >= 0) {
        QByteArray line = buffer_.left(newline);
        buffer_.remove(0, newline + 1);
        if (line.endsWith('\r'))
            line.chop(1);
        if (pending_.isEmpty())
            continue;
        Pending p = pending_.dequeue();
        if (p.callback)
            p.callback(QString::fromUtf8(line));
    }
}

QByteArray ServiceClient::jsonPayload(const QString& response) {
    return response.mid(3).toUtf8(); // strip "OK "
}

void ServiceClient::setLastError(const QString& error) {
    if (lastError_ != error) {
        lastError_ = error;
        emit lastErrorChanged();
    }
}
