// One TCP connection of the remote server, from accept to close (README 3.3). It does the I/O only: read the request head, write one
// HTTP response or hand over to the WebSocket handshake, deliver text messages, ping, close. Every decision (routing, auth, commands)
// is the server's, reached through ConnectionHost with this connection's id.
//
// Lifetime rules (README S1, S2; the fix for the Phase 0 use-after-free):
//   - the server owns every Connection (QObject child + its table by id) and destroys it only with deleteLater(), after `gone`;
//   - nobody keeps a raw Connection* across an event or a callback: the server looks the id up again each time;
//   - `closing_` goes one way, is set BEFORE close()/abort(), and every handler returns at once when it is set; `gone_` is the one
//     teardown step and runs once, whatever combination of close, abort, error and disconnect arrives;
//   - after any call into the host or the socket a handler must assume the connection is closing (but the object is still there, since
//     deletion is always deferred).
//
// The WebSocket handshake is done by a private QWebSocketServer per connection, so the resulting QWebSocket can belong to no other
// connection and the pair dies together.
#pragma once

#include <QElapsedTimer>
#include <QHostAddress>
#include <QObject>
#include <QPointer>
#include <QTcpSocket>
#include <QTimer>
#include <QWebSocket>
#include <QWebSocketServer>

#include <optional>

#include "remote/server/http_head.h"
#include "remote/server/limiters.h"
#include "remote/server/limits.h"

namespace mithnah::remote {

using ConnectionId = quint64;

class ConnectionHost {
public:
    virtual ~ConnectionHost() = default;
    /// nullopt head: it could not be parsed.
    virtual HttpDecision connectionHead(ConnectionId id, const std::optional<HttpHead>& head, bool trailingBytes) = 0;
    virtual void connectionText(ConnectionId id, const QString& text) = 0;
    /// The auth time ran out on an upgraded, unauthenticated connection. The host answers and closes.
    virtual void connectionAuthTimeout(ConnectionId id) = 0;
    /// The peer broke the WebSocket protocol or a size limit before auth; the connection is already closing.
    virtual void connectionViolation(ConnectionId id) = 0;
    /// Everything up to the low watermark has been sent: coalesced pushes may go out.
    virtual void connectionWritable(ConnectionId id) = 0;
    /// Last call for this id. The host removes it from its table and schedules the deletion.
    virtual void connectionGone(ConnectionId id) = 0;
};

class Connection final : public QObject {
    Q_OBJECT
public:
    enum class Phase { Head, Served, Handshake, PreAuth, Authed };

    /// Takes the socket over. `host` outlives the connection.
    Connection(ConnectionId id, QTcpSocket* socket, ConnectionHost& host, const RemoteLimits& limits, QObject* parent);
    ~Connection() override;

    ConnectionId id() const { return id_; }
    Phase phase() const { return phase_; }
    bool closing() const { return closing_; }
    const QHostAddress& peer() const { return peer_; }
    const QHostAddress& local() const { return local_; }

    /// Sends one text frame. Nothing happens when closing. Aborts the connection when more than maxQueuedBytes are unsent (S6).
    void sendText(const QString& text);
    bool canPush() const { return !closing_ && queuedBytes() <= limits_.pushWatermarkBytes; }
    /// Terminal: sends the close frame and lets the socket drain for at most closeLingerMs.
    void closeWith(int closeCode);
    /// Terminal, at once, without a close frame.
    void abortNow();

    /// PreAuth -> Authed: stops the auth timer, starts the pings.
    void becomeAuthed(const QString& deviceId);
    const QString& deviceId() const { return deviceId_; }

    // --- per-connection state the server keeps here (it dies with the connection) ----------------------------------------------------
    struct Session {
        explicit Session(const RemoteLimits& l)
            : all(l.allRatePerSec, l.allBurst), search(l.searchRatePerSec, l.searchBurst), settings(l.settingsRatePerSec, l.settingsBurst),
              timeSync(l.timeSyncRatePerSec, l.timeSyncBurst), refused(10000, l.maxRefusedPer10Sec + 1), bad(60000, l.maxBadPerMinute) {}
        TokenBucket all, search, settings, timeSync;
        EventWindow refused, bad;
        qint64 lastMessageMs = 0;   ///< for "idle" (monotonic)
        unsigned dirtyTopics = 0;   ///< bit per appstate::Topic: changed since it was last sent to this phone
    };
    Session session;

private:
    void onHeadReadable();
    void onWebSocket();
    void onDeadline();
    void onPing();
    void onBytesWritten();
    void onDisconnected();
    void respond(const QByteArray& response, bool isError);
    void startHandshake();
    void stopTimers();
    void checkQueue();
    qint64 queuedBytes() const;

    const ConnectionId id_;
    ConnectionHost& host_;
    const RemoteLimits limits_;
    QPointer<QTcpSocket> socket_;
    QPointer<QWebSocketServer> handshaker_;
    QPointer<QWebSocket> ws_;
    QHostAddress peer_;
    QHostAddress local_;
    QElapsedTimer sinceAccept_;
    QTimer deadline_;   ///< head, then response, then auth; after closing: the linger limit
    QTimer ping_;
    QString deviceId_;
    Phase phase_ = Phase::Head;
    bool closing_ = false;
    bool gone_ = false;
    bool heard_ = true;  ///< a message or a pong since the last ping tick
    bool tookBytes_ = false;  ///< the socket passed some of our bytes on since the last ping tick
    int silentIntervals_ = 0;
};

}  // namespace mithnah::remote
