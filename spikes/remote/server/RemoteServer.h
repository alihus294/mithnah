// Spike 0c: HTTP page + token-checked WebSocket on ONE TCP port.
//
// QTcpServer accepts the connection, we PEEK the request head (bytes stay in the socket buffer), serve the fixed embedded
// page for GET /, and hand Upgrade requests to QWebSocketServer::handleConnection(QTcpSocket*) (public since Qt 5.9),
// which then reads the same buffered head and performs the RFC 6455 handshake itself.
#pragma once

#include <QByteArray>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QTcpServer>
#include <QWebSocketServer>

class QWebSocket;
class Conn;

struct RemoteLimits {
    int maxHeadBytes = 8192;        // request line + headers
    int maxHeaders = 64;
    int headTimeoutMs = 5000;       // whole head must arrive within this (slowloris / half-open)
    int authTimeoutMs = 5000;       // a WebSocket must authenticate within this
    int maxPending = 16;            // connections that have not finished head / auth; oldest is evicted beyond this
    int maxClients = 8;             // authenticated sockets; least recently active is evicted beyond this
    quint64 maxMessageBytes = 64 * 1024;
    int pingIntervalMs = 15000;     // no frame or pong for two intervals => dropped (half-open authenticated peer)
};

struct RemoteStats {
    quint64 accepted = 0, httpServed = 0, httpRejected = 0, headTimeouts = 0, oversizeHeads = 0;
    quint64 upgraded = 0, authOk = 0, authFailed = 0, authTimeouts = 0, badMessages = 0;
    quint64 evictedPending = 0, evictedClients = 0, pingTimeouts = 0, echoed = 0;
};

class RemoteServer : public QTcpServer {
    Q_OBJECT
public:
    RemoteServer(const QByteArray &token, const QStringList &allowedHosts, const RemoteLimits &limits, QObject *parent = nullptr);
    const RemoteStats &stats() const { return m_stats; }
    QString statsJson() const;
    void shutdown();   // stop listening and tear down every connection (deterministic exit, LeakSanitizer-clean)

protected:
    void incomingConnection(qintptr handle) override;

private:
    friend class Conn;
    friend class HttpConn;
    friend class WsClient;

    bool tokenOk(const QByteArray &candidate) const;
    bool hostOk(const QByteArray &hostHeader) const;
    bool originOk(const QByteArray &origin, const QByteArray &hostHeader) const;
    void registerPending(Conn *c);
    void unregister(Conn *c);
    void promote(Conn *c);
    void onWsConnection();

    QByteArray m_token;
    QSet<QString> m_allowedHosts;
    RemoteLimits m_limits;
    RemoteStats m_stats;
    QWebSocketServer m_ws;
    QList<Conn *> m_pending;   // oldest first
    QList<Conn *> m_clients;   // authenticated, oldest activity first
};
