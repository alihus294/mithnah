#include "remote/server/connection.h"

#include <QWebSocketProtocol>

#include "remote/server/protocol.h"

namespace mithnah::remote {

namespace {

constexpr int kSendBufferBytes = 128 * 1024;        // keep the kernel's share of a slow phone's queue small too
constexpr int kWsReadBufferBytes = 64 * 1024;       // several maximal messages; more stays in the kernel until we have read these
constexpr int kErrorDrainMs = 250;
/// The most a frame scan ever needs: a close frame's header (2 + 4) and payload (at most 125); any other header is at most 2 + 8 + 4.
constexpr int kMaxKeptHeader = 2 + 4 + 125;

}  // namespace

ClientScan scanClientFrame(const quint8* b, int avail, quint64 maxFrameBytes, int& head, quint64& length) {
    if (avail < 2) return ClientScan::NeedMore;
    const int opcode = b[0] & 0x0F;
    const bool fin = (b[0] & 0x80) != 0;
    const bool known = opcode <= 2 || (opcode >= 8 && opcode <= 10);
    if ((b[0] & 0x70) != 0 || !known || (b[1] & 0x80) == 0) return ClientScan::Lost;
    length = b[1] & 0x7F;
    const int lengthBytes = length == 126 ? 2 : (length == 127 ? 8 : 0);
    head = 2 + lengthBytes + 4;
    if (avail < head) return ClientScan::NeedMore;
    if (lengthBytes > 0) {
        length = 0;
        for (int k = 0; k < lengthBytes; ++k) length = (length << 8) | b[2 + k];
    }
    // QWebSocket refuses larger frames itself (setMaxAllowedIncomingFrameSize), so a phone in step never sends one.
    if (length > maxFrameBytes || (opcode >= 8 && (!fin || length > 125))) return ClientScan::Lost;
    if (opcode != 8) return ClientScan::Frame;
    if (static_cast<quint64>(avail) < static_cast<quint64>(head) + length) return ClientScan::NeedMore;  // the payload is still coming
    if (length == 1) return ClientScan::Lost;
    if (length >= 2) {
        const int code = ((b[head] ^ b[head - 4]) << 8) | (b[head + 1] ^ b[head - 3]);
        const bool valid = (code >= 1000 && code <= 1003) || (code >= 1007 && code <= 1011) || (code >= 3000 && code <= 4999);
        if (!valid) return ClientScan::Lost;
    }
    return ClientScan::Close;
}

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
        // In the close handshake the QWebSocket still takes the socket for open, and ~QWebSocket would write a second close frame (1001,
        // QWebSocketPrivate::closeGoingAway). Aborting first makes it Unconnected through stateChanged, which stays hooked.
        if (phase_ == Phase::Closing && socket_) socket_->abort();
        delete ws_.data();  // before the socket it writes to
    }
}

void Connection::stopTimers() {
    deadline_.stop();
    ping_.stop();
}

qint64 Connection::queuedBytes() const { return socket_ ? socket_->bytesToWrite() : 0; }

void Connection::onHeadReadable() {
    if (phase_ == Phase::Closing) {
        drainClosing();  // in the same turn as the data, so that no posted QWebSocket read finds any
        return;
    }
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
        inMessage_ = true;
        host_.connectionText(id_, text);
        inMessage_ = false;  // the object outlives the call: deletion is always deferred
    });
    connect(ws, &QWebSocket::binaryMessageReceived, this, [this](const QByteArray&) {
        if (closing_) return;
        if (phase_ == Phase::PreAuth) host_.connectionViolation(id_);  // before closing: that may already remove this connection
        inMessage_ = true;
        closeWith(close_code::kBinaryFrame);
        inMessage_ = false;
    });
    connect(ws, &QWebSocket::pong, this, [this] {
        if (!closing_) heard_ = true;
    });
    connect(ws, &QWebSocket::disconnected, this, &Connection::onDisconnected);
}

void Connection::onDeadline() {
    if (closing_) {  // the close handshake or the last bytes did not get through in time
        if (gone_) return;
        // Drain what has arrived, so that the abort is a FIN as far as possible: readAll() takes what Qt and one kernel read hold, and bytes
        // still in the kernel, or arriving now, make it a reset. Accepted: the close frame went out at least 2 s ago.
        if (phase_ == Phase::Closing && socket_ != nullptr) socket_->readAll();
        abortNow();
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
    if (ws_ == nullptr || socket_ == nullptr || socket_->state() != QAbstractSocket::ConnectedState) {
        if (socket_) socket_->abort();
        if (!gone_) onDisconnected();
        return;
    }
    // Where the client frames begin: right after a whole message when the host closes while handling one; otherwise only if QWebSocket
    // has not read part of a frame (it can have read a header and wait for the payload).
    const bool inSync = inMessage_ || !webSocketHoldsPartOfAFrame();
    unhookWebSocket();
    phase_ = Phase::Closing;
    closeInSync_ = inSync;
    // The close frame, after whatever is queued (session.closing, the error): FIN, opcode 8, unmasked (a server never masks), the code.
    const char frame[4] = {static_cast<char>(0x88), 2, static_cast<char>((closeCode >> 8) & 0xFF), static_cast<char>(closeCode & 0xFF)};
    socket_->write(frame, sizeof frame);
    socket_->flush();
    if (gone_) return;  // a write error ends the connection at once
    host_.connectionClosing(id_);
    if (gone_) return;  // the host may abort it to keep the number of closing connections bounded
    drainClosing();
}

void Connection::unhookWebSocket() {
    // Qt 5.15.2 (qwebsocket_p.cpp:599-600) feeds a QWebSocket from its socket through one connection only: readyRead ->
    // QWebSocketPrivate::processData, queued, with the QWebSocket itself as the receiver (QObjectPrivate::connect passes
    // receiverPrivate->q_ptr, qobject_p.h:487-488). Without it, nothing the phone sends is parsed, answered (pong, close echo) or turned into a
    // close by QWebSocket. The other socket connections (qwebsocket_p.cpp:581-595, 619) stay: they only pass state on, and two of them
    // must stay, destroyed (clears its socket pointer) and stateChanged (keeps its state true for ~QWebSocket).
    QObject::disconnect(socket_.data(), &QIODevice::readyRead, ws_.data(), nullptr);
    // A processData call already posted, or the one this close may run inside (its loop runs while bytesAvailable() > 0), reads nothing:
    // drainClosing() empties the socket now and in the same turn as every later readyRead. The frame parser, a child of the QWebSocket
    // (QWebSocketPrivate::init), reaches it through its own signals (qwebsocket_p.cpp:624-639), and its 5 s wait timer would end in
    // QWebSocketPrivate::close, which closes the socket (qwebsocketdataprocessor.cpp:89-92, 164-169, 350-355): cut those, stop the timer.
    const QObjectList parts = ws_->children();
    for (QObject* part : parts) QObject::disconnect(part, nullptr, ws_.data(), nullptr);
    const QList<QTimer*> timers = ws_->findChildren<QTimer*>();
    for (QTimer* t : timers) t->stop();
}

bool Connection::webSocketHoldsPartOfAFrame() const {
    // QWebSocket's frame parser starts its wait timer whenever it has read part of a frame and waits for the rest
    // (qwebsocketdataprocessor.cpp:164-169). A hint only: a readyRead stops it before the posted read takes the rest. skipClientFrames()
    // checks every header strictly, so a frame boundary guessed wrong ends in "out of sync" (wait for EOF or the linger), not in a
    // false close.
    const QList<QTimer*> timers = ws_->findChildren<QTimer*>();
    for (const QTimer* t : timers) {
        if (t->isActive()) return true;
    }
    return false;
}

void Connection::drainClosing() {
    if (gone_ || socket_ == nullptr) return;
    const QByteArray in = socket_->readAll();
    if (!in.isEmpty()) skipClientFrames(in);
    if (peerClosed_) finishClose();
}

void Connection::skipClientFrames(const QByteArray& data) {
    // RFC 6455 5.2, client to server: FIN, RSV = 0, opcode, MASK = 1, length (7, 16 or 64 bit), 4-byte mask, payload. The read is walked
    // with an index, never copied: only the tail of a header that is not complete yet is kept (closeHead_, at most kMaxKeptHeader bytes),
    // and payloads are skipped by count. A close frame (opcode 8) is the end. Anything a client may not send means the boundaries are
    // lost: from then on only EOF or the linger ends the wait.
    const char* const p = data.constData();
    const int n = data.size();
    int i = 0;
    while (closeInSync_ && !peerClosed_ && i < n) {
        if (closeSkip_ > 0) {
            const int k = static_cast<int>(qMin<quint64>(closeSkip_, static_cast<quint64>(n - i)));
            i += k;
            closeSkip_ -= static_cast<quint64>(k);
            continue;
        }
        int head = 0;
        quint64 length = 0;
        if (closeHead_.isEmpty()) {
            const ClientScan scan = scanClientFrame(reinterpret_cast<const quint8*>(p + i), n - i, limits_.maxMessageBytes, head, length);
            if (scan == ClientScan::NeedMore) {
                closeHead_ = QByteArray(p + i, n - i);  // shorter than kMaxKeptHeader: a scan needs no more than that
                return;
            }
            if (scan == ClientScan::Lost) {
                closeInSync_ = false;
                break;
            }
            if (scan == ClientScan::Close) {
                peerClosed_ = true;
                return;
            }
            i += head;
        } else {
            const int kept = closeHead_.size();
            const int take = qMin(n - i, kMaxKeptHeader - kept);
            closeHead_.append(p + i, take);
            const ClientScan scan =
                scanClientFrame(reinterpret_cast<const quint8*>(closeHead_.constData()), closeHead_.size(), limits_.maxMessageBytes, head, length);
            if (scan == ClientScan::NeedMore) {
                if (take == 0) {  // cannot happen: kMaxKeptHeader bytes always complete a scan; never spin
                    closeInSync_ = false;
                    break;
                }
                i += take;
                continue;
            }
            if (scan == ClientScan::Lost) {
                closeInSync_ = false;
                break;
            }
            if (scan == ClientScan::Close) {
                peerClosed_ = true;
                return;
            }
            closeHead_.clear();
            i += head - kept;  // the rest of the header came from this read (kept bytes were too few for a header, so head > kept)
        }
        closeSkip_ = length;
    }
    if (!closeInSync_) {
        closeHead_.clear();
        closeSkip_ = 0;
    }
}

void Connection::finishClose() {
    if (finishing_ || gone_ || socket_ == nullptr) return;
    finishing_ = true;
    socket_->disconnectFromHost();  // nothing is left unread, so the socket ends with a FIN once what is queued has gone out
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
