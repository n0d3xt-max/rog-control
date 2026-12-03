#include "daemon_client.h"

#include <QJsonDocument>
#include <QJsonParseError>
#include <cstdlib>
#include <unistd.h>

namespace {

QString resolveSocketPath(const QString &overridePath) {
    if (!overridePath.isEmpty()) return overridePath;
    if (const char *env = std::getenv("ROG_CONTROL_SOCKET"); env && *env) {
        return QString::fromUtf8(env);
    }
    if (const char *xdg = std::getenv("XDG_RUNTIME_DIR"); xdg && *xdg) {
        return QString::fromUtf8(xdg) + "/rog-control.sock";
    }
    return QString("/tmp/rog-control-%1.sock").arg(getuid());
}

} // namespace

DaemonClient::DaemonClient(const QString &socketPath, QObject *parent)
    : QObject(parent), m_socketPath(resolveSocketPath(socketPath)) {
    connect(&m_socket, &QLocalSocket::connected, this, &DaemonClient::onConnected);
    connect(&m_socket, &QLocalSocket::disconnected, this, &DaemonClient::onDisconnected);
    connect(&m_socket, &QLocalSocket::readyRead, this, &DaemonClient::onReadyRead);
    connect(&m_socket, &QLocalSocket::errorOccurred, this, [this]() {
        m_connected = false;
        m_error = QString("Cannot connect to rogd (%1). Start with: systemctl --user start rogd")
                      .arg(m_socketPath);
        emit stateChanged();
        if (!m_reconnectTimer.isActive()) m_reconnectTimer.start();
    });

    m_reconnectTimer.setInterval(2000);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &DaemonClient::reconnect);

    reconnect();
}

void DaemonClient::reconnect() {
    if (m_socket.state() == QLocalSocket::ConnectedState ||
        m_socket.state() == QLocalSocket::ConnectingState) {
        return;
    }
    m_socket.connectToServer(m_socketPath);
}

void DaemonClient::onConnected() {
    m_reconnectTimer.stop();
    m_connected = true;
    m_error.clear();
    call("daemon.subscribe", {{"topics", QVariantList{"devices", "clavis", "chakram", "laptop", "aura"}}});
    refreshAll();
    emit stateChanged();
}

void DaemonClient::onDisconnected() {
    m_connected = false;
    m_error = "Disconnected from rogd — retrying...";
    emit stateChanged();
    m_reconnectTimer.start();
}

void DaemonClient::refreshAll() {
    call("daemon.status");
}

void DaemonClient::call(const QString &method, const QVariantMap &params) {
    if (m_socket.state() != QLocalSocket::ConnectedState) return;
    QJsonObject req;
    req["jsonrpc"] = "2.0";
    req["id"] = m_nextId++;
    req["method"] = method;
    req["params"] = QJsonObject::fromVariantMap(params);

    QByteArray wire = QJsonDocument(req).toJson(QJsonDocument::Compact) + "\n";
    m_socket.write(wire);
    m_socket.flush();
}

void DaemonClient::onReadyRead() {
    m_rxBuf.append(m_socket.readAll());
    while (true) {
        int nl = m_rxBuf.indexOf('\n');
        if (nl < 0) break;
        QByteArray line = m_rxBuf.left(nl);
        m_rxBuf.remove(0, nl + 1);
        if (line.trimmed().isEmpty()) continue;

        QJsonParseError err{};
        QJsonDocument doc = QJsonDocument::fromJson(line, &err);
        if (err.error == QJsonParseError::NoError && doc.isObject()) {
            handleMessage(doc.object());
        }
    }
}

void DaemonClient::applyFullStatus(const QJsonObject &res) {
    if (res.contains("aura") && res["aura"].isObject()) {
        m_aura = res["aura"].toObject().toVariantMap();
    }
    if (res.contains("modules") && res["modules"].isObject()) {
        QJsonObject mods = res["modules"].toObject();
        if (mods.contains("clavis")) m_clavis = mods["clavis"].toObject().toVariantMap();
        if (mods.contains("chakram")) m_chakram = mods["chakram"].toObject().toVariantMap();
        if (mods.contains("laptop")) m_laptop = mods["laptop"].toObject().toVariantMap();
    }
}

void DaemonClient::handleMessage(const QJsonObject &obj) {
    // Push notification from rogd
    if (obj.contains("method") && obj["method"].isString()) {
        QString m = obj["method"].toString();
        QJsonObject p = obj["params"].toObject();
        if (m == "event.devices") applyFullStatus(p);
        else if (m == "event.clavis") m_clavis = p.toVariantMap();
        else if (m == "event.chakram") m_chakram = p.toVariantMap();
        else if (m == "event.laptop") m_laptop = p.toVariantMap();
        else if (m == "event.aura") m_aura = p.toVariantMap();
        emit stateChanged();
        return;
    }

    // RPC response
    if (obj.contains("error") && obj["error"].isObject()) {
        m_error = obj["error"].toObject().value("message").toString();
        emit stateChanged();
        return;
    }

    if (obj.contains("result") && obj["result"].isObject()) {
        QJsonObject res = obj["result"].toObject();
        m_error.clear();
        if (res.contains("modules")) {
            applyFullStatus(res);
        } else if (res.contains("bridgeRunning")) {
            m_clavis = res.toVariantMap();
        } else if (res.contains("maxPollingHz")) {
            m_chakram = res.toVariantMap();
        } else if (res.contains("cpuFanRpm")) {
            m_laptop = res.toVariantMap();
        } else if (res.contains("synced") && res.contains("color")) {
            m_aura = res.toVariantMap();
        }
        emit stateChanged();
    }
}
