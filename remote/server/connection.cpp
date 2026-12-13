#include "remote/server/connection.h"

#include <QWebSocketProtocol>

#include "remote/server/protocol.h"

namespace mithnah::remote {

namespace {

constexpr int kSendBufferBytes = 128 * 1024;        // keep the kernel's share of a slow phone's queue small too
constexpr int kWsReadBufferBytes = 64 * 1024;       // several maximal messages; more stays in the kernel until we have read these
constexpr int kErrorDrainMs = 250;

}  // namespace

Connection::Connection(ConnectionId id, QTcpSocket* socket, ConnectionHost& host, const RemoteLimits& limits, QObject* parent)
    : QObject(parent), session(limits), id_(id), host_(host), limits_(limits), socket_(socket), peer_(socket->peerAddress()), local_(socket->localAddress()) {
    socket->setParent(this);
    socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    socket->setSocketOption(QAbstractSocket::SendBufferSizeSocketOption, kSendBufferBytes);
    socket->setReadBufferSize(limits.maxHeadBytes * 2);
    sinceAccept_.start();
    deadline_.setSingleShot(true);
    connect(&deadline_, &QTimer::timeout, this, &Connection::onDeadline);
    connect(&ping_, &QTimer::timeout, this, &Connection::onPing);
    connect(socket, &QTcpSocket::readyRead, this, &Connection::onHeadReadable);
    connect(socket, &QTcpSocket::bytesWritten, this, &Connection::onBytesWritten);
    connect(socket, &QTcpSocket::disconnected, this, &Connection::onDisconnected);
    deadline_.start(limits.headTimeoutMs);
    // Data or a disconnect may have arrived before the signals were connected; look once from the event loop, when the server has
    // finished registering this connection. Only if nothing has happened yet: where the request was read before this turn (Windows), the
    // answer is on its way and the socket is closing, which must not be taken for a phone that left.
    QTimer::singleShot(0, this, [this] {
        if (closing_ || phase_ != Phase::Head) return;
        if (socket_ == nullptr || socket_->state() != QAbstractSocket::ConnectedState) onDisconnected();
        else if (socket_->bytesAvailable() > 0) onHeadReadable();
    });
}

Connection::~Connection() {
    closing_ = true;
    gone_ = true;
    stopTimers();
    if (socket_) socket_->disconnect(this);
    if (ws_) {
        ws_->disconnect(this);
        delete ws_.data();  // before the socket it writes to
    }
}

void Connection::stopTimers() {
    deadline_.stop();
    ping_.stop();
}

qint64 Connection::queuedBytes() const { return socket_ ? socket_->bytesToWrite() : 0; }

void Connection::onHeadReadable() {
    if (closing_ || socket_ == nullptr) return;
    if (phase_ == Phase::Served) {
        socket_->readAll();  // drained and ignored, so that our close is not turned into a reset
        return;
    }
    if (phase_ == Phase::Handshake || phase_ == Phase::PreAuth || phase_ == Phase::Authed) {
        checkQueue();  // pings are answered inside QWebSocket: a peer that only pings and never reads is caught here
        return;
    }
    const int cap = limits_.maxHeadBytes;
    const QByteArray seen = socket_->peek(cap + 1);
    const int end = seen.indexOf("\r\n\r\n");
    if (end < 0 || end + 4 > cap) {
        if (end >= 0 || seen.size() > cap) respond(errorResponse(431), true);
        return;  // else: wait for the rest, bounded by the deadline
    }
    const bool trailing = socket_->bytesAvailable() > end + 4;
    const std::optional<HttpHead> head = parseHttpHead(seen.left(end), limits_.maxHeaderLines);
    const HttpDecision decision = host_.connectionHead(id_, head, trailing);
    if (closing_) return;
    if (decision.upgrade) startHandshake();
    else respond(decision.response, decision.status >= 400);
}

void Connection::respond(const QByteArray& response, bool isError) {
    phase_ = Phase::Served;
    deadline_.start(limits_.servedTimeoutMs);
    socket_->readAll();
    socket_->write(response);
    if (!isError) {
        socket_->disconnectFromHost();  // closes after everything is written
        return;
    }
    // An error may answer a request whose rest is still arriving; closing with unread bytes would reset the connection and destroy the
    // answer in flight. Keep discarding for a moment, then close.
    QTimer::singleShot(kErrorDrainMs, this, [this] {
        if (closing_ || socket_ == nullptr) return;
        socket_->readAll();
        socket_->disconnectFromHost();
    });
}

void Connection::startHandshake() {
    phase_ = Phase::Handshake;
    socket_->setReadBufferSize(kWsReadBufferBytes);
    deadline_.start(static_cast<int>(qMax<qint64>(1, limits_.authTimeoutMs - sinceAccept_.elapsed())));
    handshaker_ = new QWebSocketServer(QStringLiteral("mithnah"), QWebSocketServer::NonSecureMode, this);
    connect(handshaker_, &QWebSocketServer::newConnection, this, &Connection::onWebSocket);
    // The head was only peeked at: QWebSocketServer reads it from the socket and writes the 101.
    handshaker_->handleConnection(socket_);
}

void Connection::onWebSocket() {
    if (handshaker_ == nullptr) return;
    QWebSocket* ws = handshaker_->nextPendingConnection();
    if (ws == nullptr) return;
    if (closing_ || ws_ != nullptr) {
        ws->deleteLater();
        return;
    }
    ws->setParent(this);
    ws_ = ws;
    phase_ = Phase::PreAuth;
    ws->setMaxAllowedIncomingFrameSize(limits_.maxMessageBytes);
    ws->setMaxAllowedIncomingMessageSize(limits_.maxMessageBytes);
    connect(ws, &QWebSocket::textMessageReceived, this, [this](const QString& text) {
        if (closing_) return;
        heard_ = true;
        host_.connectionText(id_, text);
    });
    connect(ws, &QWebSocket::binaryMessageReceived, this, [this](const QByteArray&) {
        if (closing_) return;
        if (phase_ == Phase::PreAuth) host_.connectionViolation(id_);  // before closing: that may already remove this connection
        closeWith(close_code::kBinaryFrame);
    });
    connect(ws, &QWebSocket::pong, this, [this] {
        if (!closing_) heard_ = true;
    });
    connect(ws, &QWebSocket::disconnected, this, &Connection::onDisconnected);
}

void Connection::onDeadline() {
    if (closing_) {  // the close handshake or the last bytes did not get through in time
        if (!gone_) abortNow();
        return;
    }
    if (phase_ == Phase::PreAuth) host_.connectionAuthTimeout(id_);
    else if (phase_ != Phase::Authed) abortNow();
}

void Connection::onPing() {
    if (closing_ || ws_ == nullptr) return;
    // Answering is not enough while our bytes wait: a phone that sends pongs but never reads would keep its place for ever, as long as
    // the queue stays below the limit.
    const bool takes = tookBytes_ || queuedBytes() == 0;
    silentIntervals_ = heard_ && takes ? 0 : silentIntervals_ + 1;
    if (silentIntervals_ >= 2) {
        abortNow();
        return;
    }
    heard_ = false;
    tookBytes_ = false;
    ws_->ping();
    checkQueue();
}

void Connection::onBytesWritten() {
    tookBytes_ = true;
    if (closing_ || phase_ != Phase::Authed) return;
    if (canPush()) host_.connectionWritable(id_);
}

void Connection::onDisconnected() {
    if (gone_) return;
    // QWebSocket closes by itself on a frame it refuses (too large, bad UTF-8, broken framing); before auth that is a failed attempt.
    const int code = ws_ ? static_cast<int>(ws_->closeCode()) : 0;
    const bool violation = !closing_ && phase_ == Phase::PreAuth &&
                           (code == QWebSocketProtocol::CloseCodeTooMuchData || code == QWebSocketProtocol::CloseCodeWrongDatatype ||
                            code == QWebSocketProtocol::CloseCodeProtocolError);
    closing_ = true;
    gone_ = true;
    stopTimers();
    if (violation) host_.connectionViolation(id_);
    host_.connectionGone(id_);
}

void Connection::checkQueue() {
    if (!closing_ && queuedBytes() > limits_.maxQueuedBytes) abortNow();
}

void Connection::sendText(const QString& text) {
    if (closing_ || ws_ == nullptr) return;
    ws_->sendTextMessage(text);
    checkQueue();
}

void Connection::closeWith(int closeCode) {
    if (closing_) return;
    closing_ = true;
    ping_.stop();
    deadline_.start(limits_.closeLingerMs);
    if (ws_) ws_->close(static_cast<QWebSocketProtocol::CloseCode>(closeCode));
    else if (socket_) socket_->abort();
    if (!gone_ && (socket_ == nullptr || socket_->state() == QAbstractSocket::UnconnectedState)) onDisconnected();
}

void Connection::abortNow() {
    if (gone_) return;
    closing_ = true;
    stopTimers();
    if (socket_) socket_->abort();  // may already run onDisconnected()
    if (!gone_) onDisconnected();
}

void Connection::becomeAuthed(const QString& deviceId) {
    if (closing_ || phase_ != Phase::PreAuth) return;
    phase_ = Phase::Authed;
    deviceId_ = deviceId;
    deadline_.stop();
    heard_ = true;
    silentIntervals_ = 0;
    ping_.start(limits_.pingIntervalMs);
}

}  // namespace mithnah::remote
