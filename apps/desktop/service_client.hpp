#pragma once

#include <QByteArray>
#include <QLocalSocket>
#include <QObject>
#include <QQmlEngine>
#include <QQueue>
#include <QString>
#include <QTimer>

// QML-facing client of EqualizerXService. Speaks the same line protocol as
// eqx::ipc::LocalServer through QLocalSocket (named pipe / Unix socket).
class ServiceClient : public QObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString serviceVersion READ serviceVersion NOTIFY serviceVersionChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    explicit ServiceClient(QObject* parent = nullptr);

    bool connected() const { return socket_.state() == QLocalSocket::ConnectedState; }
    QString status() const { return status_; }
    QString serviceVersion() const { return serviceVersion_; }
    QString lastError() const { return lastError_; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void startService();
    Q_INVOKABLE void shutdownService();

signals:
    void connectedChanged();
    void statusChanged();
    void serviceVersionChanged();
    void lastErrorChanged();

private:
    void send(const QByteArray& command);
    void handleResponse(const QByteArray& command, const QString& response);
    void onReadyRead();
    void setStatus(const QString& status);
    void setLastError(const QString& error);

    QLocalSocket socket_;
    QTimer pollTimer_;
    QByteArray buffer_;
    QQueue<QByteArray> pending_;
    QString status_;
    QString serviceVersion_;
    QString lastError_;
};
