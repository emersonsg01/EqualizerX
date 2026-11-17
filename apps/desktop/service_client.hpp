#pragma once

#include <QByteArray>
#include <QJSValue>
#include <QLocalSocket>
#include <QObject>
#include <QQmlEngine>
#include <QQmlPropertyMap>
#include <QQueue>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

// QML-facing client of EqualizerXService. Speaks the line protocol of
// eqx::ipc::LocalServer through QLocalSocket and uses the JSON variants of
// DEVICES / ROUTE STATUS / PARAMS for structured data.
//
// Parameters of the device being edited are exposed in `params`, keyed by the
// parameter path with dots replaced by underscores (eq.band3.gain -> eq_band3_gain),
// so QML can bind to them: `value: service.params.eq_band3_gain`.
class ServiceClient : public QObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString serviceVersion READ serviceVersion NOTIFY serviceVersionChanged)
    Q_PROPERTY(QString backend READ backend NOTIFY statusChanged)
    Q_PROPERTY(int uptimeSeconds READ uptimeSeconds NOTIFY statusChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(QVariantMap route READ route NOTIFY routeChanged)
    Q_PROPERTY(bool routeActive READ routeActive NOTIFY routeChanged)
    Q_PROPERTY(QObject* params READ params CONSTANT)
    Q_PROPERTY(QString paramsDevice READ paramsDevice NOTIFY paramsLoaded)

public:
    explicit ServiceClient(QObject* parent = nullptr);

    bool connected() const { return socket_.state() == QLocalSocket::ConnectedState; }
    QString serviceVersion() const { return serviceVersion_; }
    QString backend() const { return backend_; }
    int uptimeSeconds() const { return uptimeSeconds_; }
    QString lastError() const { return lastError_; }
    QVariantList devices() const { return devices_; }
    QVariantMap route() const { return route_; }
    bool routeActive() const { return route_.value(QStringLiteral("active")).toBool(); }
    QObject* params() { return &params_; }
    QString paramsDevice() const { return paramsDevice_; }

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void startRoute(const QString& source, const QStringList& outputs);
    Q_INVOKABLE void stopRoute();
    Q_INVOKABLE void loadParams(const QString& device);
    Q_INVOKABLE void setParam(const QString& device, const QString& path, double value);
    Q_INVOKABLE static QString paramKey(const QString& path);

    // Raw command for the diagnostics console; callback(responseText).
    Q_INVOKABLE void command(const QString& line, const QJSValue& callback);

    Q_INVOKABLE void startService();
    Q_INVOKABLE void shutdownService();
    Q_INVOKABLE QString logFilePath() const;

signals:
    void connectedChanged();
    void serviceVersionChanged();
    void statusChanged();
    void lastErrorChanged();
    void devicesChanged();
    void routeChanged();
    void paramsLoaded();
    // Emitted whenever a value in `params` changes (QQmlPropertyMap::valueChanged
    // only fires for changes made from QML).
    void paramChanged(const QString& path);
    // Result of startRoute/stopRoute: ok == false carries the service's message.
    void routeCommandFinished(bool ok, const QString& message);

private:
    using Callback = std::function<void(const QString&)>;
    struct Pending {
        QByteArray command;
        Callback callback;
    };

    void send(const QByteArray& command, Callback callback = {});
    void onReadyRead();
    void onConnected();
    void onDisconnected();
    void tick();
    void pollRoute();
    void setLastError(const QString& error);
    static QByteArray jsonPayload(const QString& response);

    QLocalSocket socket_;
    QTimer statusTimer_;
    QTimer meterTimer_;
    QByteArray buffer_;
    QQueue<Pending> pending_;
    bool routePollInFlight_ = false;
    bool autoStartTried_ = false;

    QString serviceVersion_;
    QString backend_;
    int uptimeSeconds_ = 0;
    QString lastError_;
    QVariantList devices_;
    QVariantMap route_;
    QQmlPropertyMap params_;
    QString paramsDevice_;
};
