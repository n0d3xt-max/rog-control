#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class DaemonClient : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool daemonConnected READ daemonConnected NOTIFY stateChanged)
    Q_PROPERTY(QString daemonError READ daemonError NOTIFY stateChanged)

    // Cross-device Aura Sync
    Q_PROPERTY(QVariantMap aura READ aura NOTIFY stateChanged)

    // Device state maps (directly bindable in QML)
    Q_PROPERTY(QVariantMap clavis READ clavis NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap chakram READ chakram NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap laptop READ laptop NOTIFY stateChanged)

public:
    explicit DaemonClient(const QString &socketPath = QString(), QObject *parent = nullptr);

    bool daemonConnected() const { return m_connected; }
    QString daemonError() const { return m_error; }
    QVariantMap aura() const { return m_aura; }
    QVariantMap clavis() const { return m_clavis; }
    QVariantMap chakram() const { return m_chakram; }
    QVariantMap laptop() const { return m_laptop; }

    Q_INVOKABLE void reconnect();
    Q_INVOKABLE void refreshAll();
    Q_INVOKABLE void call(const QString &method, const QVariantMap &params = QVariantMap());

signals:
    void stateChanged();

private:
    void onConnected();
    void onDisconnected();
    void onReadyRead();
    void handleMessage(const QJsonObject &obj);
    void applyFullStatus(const QJsonObject &res);

    QString m_socketPath;
    QLocalSocket m_socket;
    QTimer m_reconnectTimer;
    QByteArray m_rxBuf;
    int m_nextId = 1;

    bool m_connected = false;
    QString m_error;
    QVariantMap m_aura;
    QVariantMap m_clavis;
    QVariantMap m_chakram;
    QVariantMap m_laptop;
};
