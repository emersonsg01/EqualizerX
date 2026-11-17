#include "service_client.hpp"

#include "eqx/ipc/endpoint.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QProcess>
#include <QStandardPaths>

namespace {

QString endpointName() {
    const auto name = eqx::ipc::kServiceEndpoint;
    return QString::fromUtf8(name.data(), static_cast<qsizetype>(name.size()));
}

QString serviceExecutablePath() {
#ifdef Q_OS_WIN
    const QString exe = QStringLiteral("EqualizerXService.exe");
#else
    const QString exe = QStringLiteral("EqualizerXService");
#endif
    return QDir(QCoreApplication::applicationDirPath()).filePath(exe);
}

} // namespace

ServiceClient::ServiceClient(QObject* parent) : QObject(parent) {
    connect(&socket_, &QLocalSocket::connected, this, [this] {
        setLastError({});
        emit connectedChanged();
        send("VERSION");
        send("STATUS");
    });
    connect(&socket_, &QLocalSocket::disconnected, this, [this] {
        pending_.clear();
        buffer_.clear();
        setStatus({});
        emit connectedChanged();
    });
    connect(&socket_, &QLocalSocket::readyRead, this, &ServiceClient::onReadyRead);

    pollTimer_.setInterval(1000);
    connect(&pollTimer_, &QTimer::timeout, this, &ServiceClient::refresh);
    pollTimer_.start();

    refresh();
}

void ServiceClient::refresh() {
    switch (socket_.state()) {
    case QLocalSocket::ConnectedState:
        if (pending_.isEmpty())
            send("STATUS");
        break;
    case QLocalSocket::UnconnectedState:
        socket_.connectToServer(endpointName());
        break;
    default:
        break; // connecting / closing: wait for the next tick
    }
}

void ServiceClient::startService() {
    const QString program = serviceExecutablePath();
    const QString logDir =
        QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/logs";
    QDir().mkpath(logDir);

    QProcess process;
    process.setProgram(program);
    process.setArguments({QStringLiteral("--log-file"), logDir + "/service.log"});
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        constexpr unsigned long kCreateNewConsole = 0x00000010; // CREATE_NEW_CONSOLE
        constexpr unsigned long kCreateNoWindow = 0x08000000;   // CREATE_NO_WINDOW
        args->flags = (args->flags & ~kCreateNewConsole) | kCreateNoWindow;
    });
#endif
    if (!process.startDetached())
        setLastError(tr("Nao foi possivel iniciar %1").arg(QDir::toNativeSeparators(program)));
    else
        QTimer::singleShot(300, this, &ServiceClient::refresh);
}

void ServiceClient::shutdownService() {
    if (connected())
        send("SHUTDOWN");
}

void ServiceClient::send(const QByteArray& command) {
    pending_.enqueue(command);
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
        const QByteArray command = pending_.isEmpty() ? QByteArray() : pending_.dequeue();
        handleResponse(command, QString::fromUtf8(line));
    }
}

void ServiceClient::handleResponse(const QByteArray& command, const QString& response) {
    if (response.startsWith(QStringLiteral("ERROR"))) {
        setLastError(response);
        return;
    }
    if (command == "VERSION") {
        if (serviceVersion_ != response) {
            serviceVersion_ = response;
            emit serviceVersionChanged();
        }
    } else if (command == "STATUS") {
        setStatus(response);
    }
}

void ServiceClient::setStatus(const QString& status) {
    if (status_ != status) {
        status_ = status;
        emit statusChanged();
    }
}

void ServiceClient::setLastError(const QString& error) {
    if (lastError_ != error) {
        lastError_ = error;
        emit lastErrorChanged();
    }
}
