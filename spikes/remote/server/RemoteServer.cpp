#include "RemoteServer.h"

#include <QDateTime>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QWebSocket>
#include <cstdio>

namespace {
// Constant-time equality (length leak is acceptable; tokens have fixed length).
bool constantTimeEquals(const QByteArray &a, const QByteArray &b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (int i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}
}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Connection bookkeeping: everything that has not yet proven itself is "pending" and evictable (oldest first).

class Conn : public QObject {
    Q_OBJECT
public:
    explicit Conn(RemoteServer *srv) : QObject(srv), m_srv(srv) {}
    virtual void evict(const char *why) = 0;
    qint64 lastActivityMs = QDateTime::currentMSecsSinceEpoch();
protected:
    RemoteServer *m_srv;
};

void RemoteServer::registerPending(Conn *c) {
    m_pending.append(c);
    while (m_pending.size() > m_limits.maxPending) {
        Conn *victim = m_pending.takeFirst();
        ++m_stats.evictedPending;
        victim->evict("pending-cap");
    }
}

void RemoteServer::unregister(Conn *c) {
    m_pending.removeAll(c);
    m_clients.removeAll(c);
}

void RemoteServer::promote(Conn *c) {
    m_pending.removeAll(c);
    m_clients.append(c);
    while (m_clients.size() > m_limits.maxClients) {
        // evict the least recently active authenticated client (a ghost of a phone that went to sleep, typically)
        Conn *oldest = m_clients.first();
        for (Conn *x : qAsConst(m_clients))
            if (x->lastActivityMs < oldest->lastActivityMs) oldest = x;
        if (oldest == c) break;
        m_clients.removeAll(oldest);
        ++m_stats.evictedClients;
        oldest->evict("client-cap");
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// HTTP head handling

struct ParsedHead {
    QByteArray method, target, version;
    QHash<QByteArray, QByteArray> headers;  // lowercase names
};

class HttpConn : public Conn {
    Q_OBJECT
public:
    HttpConn(RemoteServer *srv, qintptr handle) : Conn(srv) {
        m_sock = new QTcpSocket(this);
        if (!m_sock->setSocketDescriptor(handle)) {
            m_sock->deleteLater();
            QTimer::singleShot(0, this, &QObject::deleteLater);
            m_dead = true;
            return;
        }
        m_sock->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        m_sock->setReadBufferSize(srv->m_limits.maxHeadBytes * 2);
        connect(m_sock, &QTcpSocket::readyRead, this, &HttpConn::onReadyRead);
        connect(m_sock, &QTcpSocket::disconnected, this, &HttpConn::finish);
        connect(m_sock, &QAbstractSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) { finish(); });
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this] {
            if (m_responded) { m_sock->abort(); return; }
            ++m_srv->m_stats.headTimeouts;
            m_sock->abort();
        });
        m_timer.start(srv->m_limits.headTimeoutMs);
        srv->registerPending(this);
    }

    void evict(const char *) override {
        if (m_dead) return;
        m_sock->abort();
    }

private slots:
    void onReadyRead() {
        if (m_handedOff || m_dead || !m_sock->isOpen()) return;
        if (m_responded) { m_sock->readAll(); return; }  // draining during the lingering close
        const int cap = m_srv->m_limits.maxHeadBytes;
        const QByteArray head = m_sock->peek(qMin<qint64>(m_sock->bytesAvailable(), cap + 4));
        const int end = head.indexOf("\r\n\r\n");
        if (end < 0) {
            if (head.size() > cap) {
                ++m_srv->m_stats.oversizeHeads;
                respond(431, "Request Header Fields Too Large", "text/plain", "431\n");
            }
            return;  // keep waiting; head timer bounds the wait
        }
        if (end + 4 > cap) {
            ++m_srv->m_stats.oversizeHeads;
            respond(431, "Request Header Fields Too Large", "text/plain", "431\n");
            return;
        }
        ParsedHead h;
        if (!parse(head.left(end), &h)) {
            respond(400, "Bad Request", "text/plain", "400\n");
            return;
        }
        route(h, end + 4);
    }

    void finish() {
        if (m_handedOff || m_dead) return;
        m_dead = true;
        m_srv->unregister(this);
        m_timer.stop();
        deleteLater();
    }

private:
    bool parse(const QByteArray &raw, ParsedHead *out) {
        if (raw.contains('\0')) return false;
        const QList<QByteArray> lines = raw.split('\n');
        if (lines.isEmpty() || lines.size() - 1 > m_srv->m_limits.maxHeaders) return false;
        for (int i = 0; i < lines.size(); ++i) {
            QByteArray ln = lines[i];
            if (!ln.endsWith('\r') && i + 1 < lines.size()) return false;  // bare LF
            if (ln.endsWith('\r')) ln.chop(1);
            if (i == 0) {
                const QList<QByteArray> p = ln.split(' ');
                if (p.size() != 3) return false;
                out->method = p[0]; out->target = p[1]; out->version = p[2];
                if (out->method.isEmpty() || out->target.isEmpty() || !out->target.startsWith('/')) return false;
                if (out->version != "HTTP/1.1" && out->version != "HTTP/1.0") return false;
                continue;
            }
            const int colon = ln.indexOf(':');
            if (colon <= 0 || ln[0] == ' ' || ln[0] == '\t') return false;  // also rejects obs-fold
            const QByteArray name = ln.left(colon).toLower();
            if (name.contains(' ') || name.contains('\t')) return false;
            const QByteArray val = ln.mid(colon + 1).trimmed();
            if (out->headers.contains(name) && (name == "host" || name == "content-length" || name == "origin" || name == "upgrade")) return false;
            out->headers.insert(name, out->headers.contains(name) ? out->headers.value(name) + ',' + val : val);
        }
        return out->headers.contains("host") || out->version == "HTTP/1.0";
    }

    void route(const ParsedHead &h, int headLen) {
        const QByteArray host = h.headers.value("host");
        if (!m_srv->hostOk(host)) { ++m_srv->m_stats.httpRejected; respond(403, "Forbidden", "text/plain", "bad host\n"); return; }
        const QByteArray origin = h.headers.value("origin");
        if (h.headers.contains("origin") && !m_srv->originOk(origin, host)) {
            ++m_srv->m_stats.httpRejected;
            respond(403, "Forbidden", "text/plain", "bad origin\n");
            return;
        }
        const QUrl url = QUrl::fromEncoded(h.target, QUrl::StrictMode);
        if (!url.isValid()) { respond(400, "Bad Request", "text/plain", "400\n"); return; }
        const QString path = url.path(QUrl::FullyDecoded);

        const QByteArray upgrade = h.headers.value("upgrade").toLower();
        if (!upgrade.isEmpty()) {
            if (upgrade != "websocket" || h.method != "GET" || !h.headers.value("connection").toLower().contains("upgrade")) {
                respond(400, "Bad Request", "text/plain", "bad upgrade\n");
                return;
            }
            if (path != QLatin1String("/ws")) { respond(404, "Not Found", "text/plain", "404\n"); return; }
            // RFC 6455 4.2.1: the key is 16 random bytes, base64 encoded; the only version we speak is 13.
            if (QByteArray::fromBase64(h.headers.value("sec-websocket-key"), QByteArray::Base64Encoding | QByteArray::AbortOnBase64DecodingErrors).size() != 16
                || h.headers.value("sec-websocket-version") != "13") {
                respond(400, "Bad Request", "text/plain", "bad websocket handshake\n", "Sec-WebSocket-Version: 13\r\n");
                return;
            }
            // Optional token in the query string: if present it must be right; if absent the first message must carry it.
            const QUrlQuery q(url);
            if (q.hasQueryItem("token") && !m_srv->tokenOk(q.queryItemValue("token", QUrl::FullyDecoded).toUtf8())) {
                ++m_srv->m_stats.authFailed;
                respond(401, "Unauthorized", "text/plain", "401\n");
                return;
            }
            handOff();
            return;
        }

        if (h.method != "GET" && h.method != "HEAD") { respond(405, "Method Not Allowed", "text/plain", "405\n", "Allow: GET, HEAD\r\n"); return; }
        if (h.headers.contains("content-length") && h.headers.value("content-length") != "0") { respond(413, "Payload Too Large", "text/plain", "413\n"); return; }
        if (h.headers.contains("transfer-encoding")) { respond(400, "Bad Request", "text/plain", "400\n"); return; }
        Q_UNUSED(headLen)
        if (path == QLatin1String("/") || path == QLatin1String("/index.html")) {
            QFile f(QStringLiteral(":/index.html"));
            if (!f.open(QIODevice::ReadOnly)) { respond(500, "Internal Server Error", "text/plain", "500\n"); return; }
            ++m_srv->m_stats.httpServed;
            respond(200, "OK", "text/html; charset=utf-8", f.readAll(), QByteArray(), h.method == "HEAD");
            return;
        }
        respond(404, "Not Found", "text/plain", "404\n");
    }

    void handOff() {
        m_handedOff = true;
        m_timer.stop();
        m_srv->m_pending.removeAll(this);
        m_sock->disconnect(this);
        m_sock->setReadBufferSize(0);
        m_sock->setParent(nullptr);
        ++m_srv->m_stats.upgraded;
        // The head is still in the socket buffer (we only peeked). QWebSocketServer reads it and writes the 101.
        m_srv->m_ws.handleConnection(m_sock);
        // If the handshake was not processed synchronously, make sure it is: readyRead is what the server listens to.
        if (m_sock->bytesAvailable() > 0) emit m_sock->readyRead();
        m_dead = true;
        deleteLater();
    }

    void respond(int code, const char *reason, const char *ctype, const QByteArray &body, const QByteArray &extra = QByteArray(), bool headOnly = false) {
        if (m_responded) return;
        m_responded = true;
        QByteArray r = "HTTP/1.1 " + QByteArray::number(code) + ' ' + reason + "\r\n";
        r += "Content-Type: " + QByteArray(ctype) + "\r\n";
        r += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
        r += "Cache-Control: no-store\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n";
        if (code == 200)
            r += "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self' ws: wss:; frame-ancestors 'none'; base-uri 'none'; form-action 'none'\r\n";
        r += extra + "\r\n";
        if (!headOnly) r += body;
        m_sock->write(r);
        m_timer.start(2000);  // a peer that never reads our response is cut off
        if (code >= 400) {
            // Lingering close: keep reading (and discarding) for a moment so unread request bytes do not turn our close into a
            // TCP RST that would destroy the error response in flight.
            m_sock->setReadBufferSize(0);
            m_sock->readAll();
            QTimer::singleShot(250, this, [this] { if (!m_dead) { m_sock->readAll(); m_sock->disconnectFromHost(); } });
        } else {
            m_sock->disconnectFromHost();
        }
    }

    QTcpSocket *m_sock = nullptr;
    QTimer m_timer;
    bool m_responded = false, m_handedOff = false, m_dead = false;
};

// ---------------------------------------------------------------------------------------------------------------------
// WebSocket client: must authenticate with the first text message (or have had a valid ?token= on the upgrade).

class WsClient : public Conn {
    Q_OBJECT
public:
    WsClient(RemoteServer *srv, QWebSocket *ws) : Conn(srv), m_ws(ws) {
        ws->setParent(this);
        ws->setMaxAllowedIncomingFrameSize(srv->m_limits.maxMessageBytes);
        ws->setMaxAllowedIncomingMessageSize(srv->m_limits.maxMessageBytes);
        m_authed = false;
        const QUrlQuery q(ws->requestUrl());
        const bool queryAuth = q.hasQueryItem("token") && srv->tokenOk(q.queryItemValue("token", QUrl::FullyDecoded).toUtf8());
        connect(ws, &QWebSocket::textMessageReceived, this, &WsClient::onText);
        connect(ws, &QWebSocket::binaryMessageReceived, this, [this](const QByteArray &) {
            ++m_srv->m_stats.badMessages;
            m_ws->close(QWebSocketProtocol::CloseCodeDatatypeNotSupported, QStringLiteral("text only"));
        });
        connect(ws, &QWebSocket::pong, this, [this] { m_gotTraffic = true; });
        connect(ws, &QWebSocket::disconnected, this, &WsClient::finish);
        m_authTimer.setSingleShot(true);
        connect(&m_authTimer, &QTimer::timeout, this, [this] {
            ++m_srv->m_stats.authTimeouts;
            m_ws->close(QWebSocketProtocol::CloseCodePolicyViolated, QStringLiteral("auth timeout"));
            m_ws->abort();
        });
        connect(&m_pingTimer, &QTimer::timeout, this, [this] {
            if (!m_gotTraffic) { ++m_srv->m_stats.pingTimeouts; m_ws->abort(); return; }
            m_gotTraffic = false;
            m_ws->ping();
        });
        srv->registerPending(this);
        if (queryAuth) authenticated(); else m_authTimer.start(srv->m_limits.authTimeoutMs);
    }

    void evict(const char *) override { m_ws->abort(); }

private slots:
    void onText(const QString &msg) {
        m_gotTraffic = true;
        lastActivityMs = QDateTime::currentMSecsSinceEpoch();
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(msg.toUtf8(), &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            if (!m_authed) { ++m_srv->m_stats.authFailed; m_authTimer.stop(); m_ws->close(QWebSocketProtocol::CloseCodePolicyViolated, QStringLiteral("unauthorized")); return; }
            bad("malformed json");
            return;
        }
        const QJsonObject o = doc.object();
        const QString type = o.value("type").toString();
        if (!m_authed) {
            if (type == QLatin1String("auth") && o.value("token").isString() && m_srv->tokenOk(o.value("token").toString().toUtf8())) {
                authenticated();
                return;
            }
            ++m_srv->m_stats.authFailed;
            m_authTimer.stop();
            m_ws->close(QWebSocketProtocol::CloseCodePolicyViolated, QStringLiteral("unauthorized"));
            return;
        }
        if (type == QLatin1String("echo")) {
            ++m_srv->m_stats.echoed;
            m_ws->sendTextMessage(msg);  // verbatim echo (already bounded by the 64 KiB message cap)
        } else if (type == QLatin1String("hello")) {
            m_ws->sendTextMessage(QStringLiteral("{\"type\":\"hello\",\"server\":\"mithnah-spike\"}"));
        } else {
            bad("unknown type");
        }
    }

    void finish() {
        if (m_done) return;
        m_done = true;
        m_srv->unregister(this);
        m_authTimer.stop();
        m_pingTimer.stop();
        deleteLater();
    }

private:
    void authenticated() {
        m_authed = true;
        m_authTimer.stop();
        ++m_srv->m_stats.authOk;
        m_gotTraffic = true;
        m_pingTimer.start(m_srv->m_limits.pingIntervalMs);
        m_srv->promote(this);
        m_ws->sendTextMessage(QStringLiteral("{\"type\":\"authed\"}"));
    }
    void bad(const char *why) {
        ++m_srv->m_stats.badMessages;
        m_ws->close(QWebSocketProtocol::CloseCodeProtocolError, QString::fromLatin1(why));
    }

    QWebSocket *m_ws;
    QTimer m_authTimer, m_pingTimer;
    bool m_authed = false, m_gotTraffic = true, m_done = false;
};

// ---------------------------------------------------------------------------------------------------------------------

RemoteServer::RemoteServer(const QByteArray &token, const QStringList &allowedHosts, const RemoteLimits &limits, QObject *parent)
    : QTcpServer(parent), m_token(token), m_limits(limits), m_ws(QStringLiteral("mithnah-spike"), QWebSocketServer::NonSecureMode, this) {
    for (const QString &h : allowedHosts) m_allowedHosts.insert(h.toLower());
    m_ws.setMaxPendingConnections(m_limits.maxPending);
    connect(&m_ws, &QWebSocketServer::newConnection, this, &RemoteServer::onWsConnection);
    setMaxPendingConnections(m_limits.maxPending);
}

void RemoteServer::shutdown() {
    close();
    m_ws.close();
    const QList<Conn *> all = findChildren<Conn *>(QString(), Qt::FindDirectChildrenOnly);
    m_pending.clear();
    m_clients.clear();
    for (Conn *c : all) delete c;
}

void RemoteServer::incomingConnection(qintptr handle) {
    ++m_stats.accepted;
    new HttpConn(this, handle);
}

void RemoteServer::onWsConnection() {
    while (QWebSocket *ws = m_ws.nextPendingConnection()) new WsClient(this, ws);
}

bool RemoteServer::tokenOk(const QByteArray &candidate) const {
    return !m_token.isEmpty() && constantTimeEquals(candidate, m_token);
}

// Host must be an IP literal, "localhost" or an explicitly allowed name (blocks DNS rebinding), and carry our port if it has one.
bool RemoteServer::hostOk(const QByteArray &hostHeader) const {
    QString h = QString::fromLatin1(hostHeader).trimmed().toLower();
    if (h.isEmpty()) return false;
    QString name = h, port;
    if (h.startsWith('[')) {
        const int rb = h.indexOf(']');
        if (rb < 0) return false;
        name = h.mid(1, rb - 1);
        port = h.mid(rb + 1);
        if (!port.isEmpty() && !port.startsWith(':')) return false;
    } else if (h.count(':') == 1) {
        name = h.section(':', 0, 0);
        port = h.section(':', 1);
        port.prepend(':');
    } else if (h.count(':') > 1) {
        return false;
    }
    if (!port.isEmpty()) {
        bool ok = false;
        const uint p = port.mid(1).toUInt(&ok);
        if (!ok || p != serverPort()) return false;
    }
    QHostAddress a;
    if (a.setAddress(name)) return true;
    return name == QLatin1String("localhost") || m_allowedHosts.contains(name);
}

// A browser sends Origin on WebSocket upgrades; accept only the page's own origin (no cross-site WebSocket hijacking).
// Non-browser clients send no Origin and are protected by the token alone.
bool RemoteServer::originOk(const QByteArray &origin, const QByteArray &hostHeader) const {
    return origin.toLower() == QByteArray("http://") + hostHeader.toLower();
}

QString RemoteServer::statsJson() const {
    const RemoteStats &s = m_stats;
    return QStringLiteral("{\"accepted\":%1,\"httpServed\":%2,\"httpRejected\":%3,\"headTimeouts\":%4,\"oversizeHeads\":%5,\"upgraded\":%6,"
                          "\"authOk\":%7,\"authFailed\":%8,\"authTimeouts\":%9,\"badMessages\":%10,\"evictedPending\":%11,\"evictedClients\":%12,"
                          "\"pingTimeouts\":%13,\"echoed\":%14,\"pendingNow\":%15,\"clientsNow\":%16}")
        .arg(s.accepted).arg(s.httpServed).arg(s.httpRejected).arg(s.headTimeouts).arg(s.oversizeHeads).arg(s.upgraded)
        .arg(s.authOk).arg(s.authFailed).arg(s.authTimeouts).arg(s.badMessages).arg(s.evictedPending).arg(s.evictedClients)
        .arg(s.pingTimeouts).arg(s.echoed).arg(m_pending.size()).arg(m_clients.size());
}

#include "RemoteServer.moc"
