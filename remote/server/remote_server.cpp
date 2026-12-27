#include "remote/server/remote_server.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QLoggingCategory>
#include <QMap>

#include <algorithm>
#include <limits>
#include <memory>

#include "common/clock.h"
#include "remote/server/wire.h"

Q_LOGGING_CATEGORY(lcRemote, "mithnah.remote")

namespace mithnah::remote {

namespace {

/// The monotonic clock of common::Clock, the one core/time runs a proposal's timers on (ruling 554): one zero for both, never the OS clock, which is
/// the thing a phone's proposal corrects.
std::function<qint64()> steadyClock() {
    return [] { return static_cast<qint64>(common::systemClock().monotonicMs()); };
}

RemoteOptions withDefaults(RemoteOptions o) {
    if (!o.addresses) o.addresses = localPrivateAddresses;
    if (!o.monotonicMs) o.monotonicMs = steadyClock();
    return o;
}

constexpr unsigned kAllTopics = 0x7;

}  // namespace

/// One listening socket and what its accept handling has to remember. Qt's accept loop (QTcpServerPrivate::readNotification, 5.15.2) runs
/// until no client is waiting or maxPendingConnections() (30) accepted ones have not been fetched, and emits newConnection directly from
/// inside the loop. Fetching them there would keep it running for as long as clients connect faster than one accept takes: no timer,
/// phone or paint would get a turn. So newConnection only posts acceptSome(): the loop stops at 30, the event loop goes on, and
/// nextPendingConnection() switches Qt's notifier on again.
struct RemoteServer::Listener final : QTcpServer {
    explicit Listener(QObject* parent) : QTcpServer(parent) { resume.setSingleShot(true); }

    bool acceptPosted = false;              ///< one acceptSome() is in the event queue
    quint64 arrived = 0;                    ///< connections Qt accepted, counted inside its loop (stats_.accepted follows later)
    std::optional<quint64> arrivedAtError;  ///< `arrived` at the last accept error
    QTimer resume;                          ///< one timer, so overlapping errors never add up to several retry chains
};

RemoteServer::RemoteServer(const RemoteDeps& deps, RemoteOptions options, QObject* parent)
    : QObject(parent), deps_(deps), options_(withDefaults(std::move(options))), assets_(WebAssets::embedded()), ipLimiter_(options_.limits),
      pairing_(deps.random, options_.limits) {
    connect(&addressTimer_, &QTimer::timeout, this, &RemoteServer::checkAddresses);
    pairingTimer_.setSingleShot(true);
    connect(&pairingTimer_, &QTimer::timeout, this, &RemoteServer::runPairingTick);
    timeProposalTimer_.setSingleShot(true);
    // Precise: on Windows Qt 5.15 rounds a coarse interval of 20 s or more to whole seconds, so the one-shot could fire at exactly 60 000 ms, inside the
    // inclusive minute (ruling 564). And the slot asks the age, as tick() does: a timer that fires early re-arms for what is left, it never expires early.
    timeProposalTimer_.setTimerType(Qt::PreciseTimer);
    connect(&timeProposalTimer_, &QTimer::timeout, this, &RemoteServer::onTimeProposalTimer);
    locationProposalTimer_.setSingleShot(true);
    connect(&locationProposalTimer_, &QTimer::timeout, this, &RemoteServer::expireLocationProposal);
    // Direct connections: the push bookkeeping and above all the revocation must happen in the same event-loop turn as the change.
    connect(&deps_.state, &appstate::AppState::changed, this, [this](int topic, qint64) { onTopicChanged(topic); }, Qt::DirectConnection);
    connect(&deps_.secrets, &DeviceStore::deviceRemoved, this, &RemoteServer::onDeviceRemoved, Qt::DirectConnection);
    connect(&deps_.config, &config::ConfigStore::changed, this, [this](const config::ConfigChange&) { refreshDashboard(); }, Qt::DirectConnection);
}

RemoteServer::~RemoteServer() {
    stop();
    // The connections are children, but they must go while this object is still whole.
    const QList<Connection*> left = findChildren<Connection*>(QString(), Qt::FindDirectChildrenOnly);
    connections_.clear();
    qDeleteAll(left);
}

// --- listening ------------------------------------------------------------------------------------------------------------------------------

QVector<QHostAddress> RemoteServer::wantedAddresses() const { return rankPrivateAddresses(options_.addresses()); }

QTcpServer* RemoteServer::listenOn(const QHostAddress& address, quint16 port, bool& inUse) {
    auto* listener = new Listener(this);
    if (!listener->listen(address, port)) {
        inUse = listener->serverError() == QAbstractSocket::AddressInUseError;
        delete listener;
        return nullptr;
    }
    connect(listener, &QTcpServer::newConnection, this, [this, listener] {
        ++listener->arrived;
        postAccept(listener);
    });
    connect(listener, &QTcpServer::acceptError, this, [this, listener] { acceptFailed(listener); });
    connect(&listener->resume, &QTimer::timeout, listener, [listener] {
        if (listener->isListening()) listener->resumeAccepting();
    });
    listeners_.insert(address, listener);
    return listener;
}

// Qt stops listening for good after one failed accept() (QTcpServer::pauseAccepting), for example when the process is out of handles
// for a moment: without this no phone could connect until the app restarts. The socket engine also keeps reporting that first error
// after every later connection it did accept, so an error that comes with a new connection is stale: go on at once. A real one waits
// a little, because the waiting connection would fail again in a tight loop. "New" is what Qt's loop accepted, not stats_.accepted:
// acceptSome() has not seen those connections yet.
void RemoteServer::acceptFailed(Listener* listener) {
    const bool stale = listener->arrivedAtError && *listener->arrivedAtError != listener->arrived;
    listener->arrivedAtError = listener->arrived;
    if (stale) {
        listener->resume.start(0);
        return;
    }
    if (stats_.acceptErrors++ % 100 == 0) {  // one line per ten seconds at most
        qCWarning(lcRemote).noquote().nospace() << "event=remote.accept result=failed error=" << static_cast<int>(listener->serverError())
                                                << " open=" << connections_.size() << " count=" << stats_.acceptErrors;
    }
    if (!listener->resume.isActive()) listener->resume.start(options_.limits.acceptRetryMs);
}

void RemoteServer::closeListeners() {
    for (QTcpServer* l : qAsConst(listeners_)) {
        l->close();
        l->deleteLater();
    }
    listeners_.clear();
    bound_.clear();
    allowedHosts_.clear();
}

common::Status RemoteServer::bindAll(const QVector<QHostAddress>& addresses) {
    const QHostAddress loopback(QHostAddress::LocalHost);
    for (int attempt = 0; attempt < options_.limits.portAttempts; ++attempt) {
        closeListeners();
        bool inUse = false;
        const int candidate = options_.port == 0 ? 0 : options_.port + attempt;
        if (candidate > 65535) break;
        const QTcpServer* first = listenOn(loopback, static_cast<quint16>(candidate), inUse);
        if (first == nullptr) continue;
        port_ = first->serverPort();
        bool portTaken = false;
        for (const QHostAddress& a : addresses) {
            inUse = false;
            if (listenOn(a, port_, inUse) != nullptr) bound_.append(a);
            else if (inUse) portTaken = true;  // the port must be the same everywhere; an address that vanished meanwhile is skipped
        }
        if (portTaken) continue;
        listenFailed_ = false;
        qCInfo(lcRemote).noquote().nospace() << "event=remote.listen result=ok port=" << port_ << " private_addresses=" << bound_.size();
        return common::Status();
    }
    closeListeners();
    // tried again at every address poll: one line for the whole time, or it would push everything else out of the log
    if (!listenFailed_) qCWarning(lcRemote) << "event=remote.listen result=failed";
    listenFailed_ = true;
    return common::Error{"remote.listen_failed", "no port could be bound"};
}

void RemoteServer::addressesChanged() {
    allowedHosts_.clear();
    const QByteArray port = ':' + QByteArray::number(port_);
    if (listening()) {
        allowedHosts_.insert("127.0.0.1" + port);
        allowedHosts_.insert("localhost" + port);
        for (const QHostAddress& a : qAsConst(bound_)) allowedHosts_.insert(a.toString().toLatin1() + port);
    }
    if (url() == lastUrl_) return;
    lastUrl_ = url();
    refreshDashboard();
    emit urlChanged();
}

common::Status RemoteServer::start() {
    if (running_) return common::Status();
    running_ = true;
    const common::Status bound = bindAll(wantedAddresses());
    addressesChanged();
    refreshDashboard();
    addressTimer_.start(options_.limits.addressPollMs);
    return bound;
}

void RemoteServer::stop() {
    if (!running_) return;
    running_ = false;
    addressTimer_.stop();
    pairingTimer_.stop();
    if (pairing_.isOpen()) {
        pairing_.close();
        emit pairingChanged();
    }
    if (pendingTime_) {
        deps_.time.discardProposal();
        endTimeProposal();
    }
    if (pendingLocation_) endLocationProposal(nullptr);   // the phones are about to hear session.closing
    closeListeners();
    lastUrl_.clear();
    const QList<ConnectionId> ids = connections_.keys();
    for (const ConnectionId id : ids) {
        Connection* c = find(id);
        if (c == nullptr) continue;
        if (c->phase() == Connection::Phase::Authed) closeSession(id, "server_shutdown", close_code::kShutdown);
        else c->abortNow();
    }
}

void RemoteServer::checkAddresses() {
    if (!running_) return;
    const QVector<QHostAddress> wanted = wantedAddresses();
    if (!listening()) {
        if (bindAll(wanted).ok()) addressesChanged();
        return;
    }
    if (wanted == bound_) return;
    const QVector<QHostAddress> before = bound_;
    for (const QHostAddress& a : before) {
        if (wanted.contains(a)) continue;
        if (QTcpServer* l = listeners_.take(a)) {
            l->close();
            l->deleteLater();
        }
        bound_.removeAll(a);
        const QList<ConnectionId> ids = connections_.keys();
        for (const ConnectionId id : ids) {
            Connection* c = find(id);
            if (c != nullptr && c->local() == a) c->abortNow();  // the address is gone: no close frame can arrive
        }
    }
    bool portTaken = false;
    for (const QHostAddress& a : wanted) {
        if (listeners_.contains(a)) continue;
        bool inUse = false;
        if (listenOn(a, port_, inUse) != nullptr) bound_.append(a);
        portTaken = portTaken || inUse;
    }
    bound_ = rankPrivateAddresses(bound_);
    // Another program holds our port on the only address phones can use: move everything to another port. Otherwise the address is
    // simply tried again at the next poll.
    if (portTaken && bound_.isEmpty()) (void)bindAll(wanted);
    addressesChanged();
}

QString RemoteServer::url() const { return urls().value(0); }

QStringList RemoteServer::urls() const {
    QStringList out;
    if (!listening()) return out;
    for (const QHostAddress& a : bound_) out << QStringLiteral("http://%1:%2/").arg(a.toString()).arg(port_);
    if (out.isEmpty()) out << QStringLiteral("http://127.0.0.1:%1/").arg(port_);
    return out;
}

void RemoteServer::postAccept(Listener* listener) {
    if (listener->acceptPosted) return;
    listener->acceptPosted = true;
    // The listener is the context: deleting it drops the event.
    QMetaObject::invokeMethod(listener, [this, listener] { acceptSome(listener); }, Qt::QueuedConnection);
}

void RemoteServer::acceptSome(Listener* listener) {
    listener->acceptPosted = false;
    if (!listener->isListening()) return;  // closed meanwhile: Qt has dropped what was pending
    for (int i = 0; i < options_.limits.maxAcceptsPerTurn; ++i) {
        QTcpSocket* socket = listener->nextPendingConnection();
        if (socket == nullptr) return;
        ++stats_.accepted;
        const QHostAddress ip = socket->peerAddress();
        int fromIp = 0;
        for (const Connection* c : qAsConst(connections_)) {
            if (!c->closing() && c->phase() != Connection::Phase::Authed && c->peer() == ip) ++fromIp;  // closing: no place (ruling 412)
        }
        if (fromIp >= options_.limits.maxPreAuthPerIp) {
            ++stats_.refusedPerIp;
            socket->abort();
            socket->deleteLater();
            continue;
        }
        const ConnectionId id = nextId_++;
        connections_.insert(id, new Connection(id, socket, *this, options_.limits, this));
        enforcePreAuthTotal();
    }
    // The rest must not depend on another client arriving. An event posted from a posted event runs in the next turn.
    if (listener->hasPendingConnections()) postAccept(listener);
}

void RemoteServer::enforcePreAuthTotal() {
    while (true) {
        QHash<QHostAddress, QVector<ConnectionId>> byIp;
        int total = 0;
        for (const Connection* c : qAsConst(connections_)) {
            if (c->closing() || c->phase() == Connection::Phase::Authed) continue;  // closing ones are bounded by maxClosing instead
            byIp[c->peer()].append(c->id());
            ++total;
        }
        if (total <= options_.limits.maxPreAuthTotal) return;
        ConnectionId victim = 0;
        int most = 0;
        for (const QVector<ConnectionId>& ids : qAsConst(byIp)) {
            const ConnectionId oldest = *std::min_element(ids.begin(), ids.end());
            if (ids.size() > most || (ids.size() == most && oldest < victim)) {
                most = ids.size();
                victim = oldest;
            }
        }
        ++stats_.evictedPreAuth;
        connections_.value(victim)->abortNow();  // removes itself from the table (connectionGone)
    }
}

// --- ConnectionHost -------------------------------------------------------------------------------------------------------------------------

Connection* RemoteServer::find(ConnectionId id) const {
    Connection* c = connections_.value(id, nullptr);
    return c == nullptr || c->closing() ? nullptr : c;
}

HttpDecision RemoteServer::connectionHead(ConnectionId, const std::optional<HttpHead>& head, bool trailingBytes) {
    HttpDecision d;
    if (head) {
        d = routeRequest(*head, allowedHosts_, assets_, trailingBytes);
    } else {
        d.status = 400;
        d.response = errorResponse(400);
    }
    if (d.upgrade) ++stats_.upgrades;
    else ++stats_.httpResponses;
    return d;
}

void RemoteServer::connectionText(ConnectionId id, const QString& text) {
    const Connection* c = find(id);
    if (c == nullptr) return;
    if (c->phase() == Connection::Phase::PreAuth) preAuthText(id, text);
    else if (c->phase() == Connection::Phase::Authed) authedText(id, text);
}

void RemoteServer::connectionAuthTimeout(ConnectionId id) {
    if (find(id) == nullptr) return;
    ++stats_.authTimeouts;
    refuseAuth(id, ErrorCode::AuthRequired, QString(), ErrorExtras(), close_code::kAuth, Counted::Yes);
}

void RemoteServer::connectionViolation(ConnectionId id) { countFailure(id); }

void RemoteServer::connectionWritable(ConnectionId id) {
    if (holdPushes_ == 0) flushPushes(id);
}

void RemoteServer::connectionClosing(ConnectionId id) {
    // Ruling 412: a connection in its close handshake holds no pre-auth or authenticated place, so a peer that provokes closes and never
    // answers could pile them up. At most maxClosing linger. Ruling 452, the eviction rule of README 7.3 (as for pre-auth): abort the
    // oldest closing connection of the address holding the most; between addresses holding as many, the one with the oldest goes.
    // "Oldest" is the order of entering Closing (closingOrder_), so a flooding host evicts its own connections, not a revoked phone's.
    closingOrder_.append(id);
    while (closingOrder_.size() > options_.limits.maxClosing) {
        QHash<QHostAddress, int> perIp;
        for (const ConnectionId cid : qAsConst(closingOrder_)) {
            if (const Connection* c = connections_.value(cid, nullptr)) ++perIp[c->peer()];
        }
        int most = 0;
        for (const int n : qAsConst(perIp)) most = qMax(most, n);
        int victim = 0;  // the first in order whose address holds the most: the oldest of those addresses' oldest
        for (int i = 0; i < closingOrder_.size(); ++i) {
            const Connection* c = connections_.value(closingOrder_.at(i), nullptr);
            if (c == nullptr || perIp.value(c->peer()) == most) {
                victim = i;
                break;
            }
        }
        const ConnectionId oldest = closingOrder_.takeAt(victim);
        if (Connection* c = connections_.value(oldest, nullptr)) {
            ++stats_.abortedClosing;
            c->abortNow();  // connectionGone follows at once
        }
    }
}

void RemoteServer::connectionGone(ConnectionId id) {
    closingOrder_.removeOne(id);
    if (Connection* c = connections_.take(id)) c->deleteLater();
}

// --- sending --------------------------------------------------------------------------------------------------------------------------------

void RemoteServer::send(ConnectionId id, const char* type, const QJsonObject& payload, const QString& re) {
    Connection* c = find(id);
    if (c == nullptr) return;
    QJsonObject o;
    o.insert(QStringLiteral("v"), kProtocolVersion);
    o.insert(QStringLiteral("type"), QString::fromLatin1(type));
    o.insert(QStringLiteral("id"), QStringLiteral("s%1").arg(nextMessageId_++));
    if (!re.isEmpty()) o.insert(QStringLiteral("re"), re);
    o.insert(QStringLiteral("payload"), payload);
    const QByteArray bytes = QJsonDocument(o).toJson(QJsonDocument::Compact);
    if (options_.checkOutgoing) {
        if (const auto where = checkServerMessage(bytes)) {
            ++stats_.outgoingInvalid;
            qCCritical(lcRemote).noquote().nospace() << "event=remote.outgoing_invalid type=" << type << " at=" << *where;
        }
    }
    c->sendText(QString::fromUtf8(bytes));
}

void RemoteServer::sendError(ConnectionId id, ErrorCode code, const QString& re, const ErrorExtras& x) {
    QJsonObject p;
    p.insert(QStringLiteral("code"), QString::fromLatin1(codeName(code)));
    p.insert(QStringLiteral("messageAr"), x.reason ? messageAr(*x.reason) : messageAr(code));
    if (const char* reason = x.reason ? reasonName(*x.reason) : nullptr) p.insert(QStringLiteral("reason"), QLatin1String(reason));
    if (x.retryAfterSec) p.insert(QStringLiteral("retryAfterSec"), *x.retryAfterSec);
    if (x.attemptsLeft) p.insert(QStringLiteral("attemptsLeft"), *x.attemptsLeft);
    if (x.distanceKm) p.insert(QStringLiteral("distanceKm"), *x.distanceKm);
    if (x.currentRev) p.insert(QStringLiteral("currentRev"), *x.currentRev);
    if (!x.field.isEmpty()) p.insert(QStringLiteral("field"), x.field);
    send(id, "error", p, re);
}

void RemoteServer::sendSnapshot(ConnectionId id, const QString& re) {
    Connection* c = find(id);
    if (c == nullptr) return;
    c->session.dirtyTopics = 0;  // the snapshot carries every topic as of now
    const appstate::AppSnapshot s = deps_.state.snapshot();
    QJsonObject p;
    p.insert(QStringLiteral("epoch"), s.epoch);
    p.insert(QStringLiteral("rev"), s.rev);
    p.insert(QStringLiteral("dashboard"), dashboard());
    p.insert(QStringLiteral("slideshow"), slideshowJson(deps_.state.slideshow(), deps_.wall.fontPercent()));
    p.insert(QStringLiteral("tracker"), trackerJson(s.tracker));
    send(id, "state.snapshot", p, re);
}

void RemoteServer::closeSession(ConnectionId id, const char* reason, int closeCode) {
    QJsonObject p;
    p.insert(QStringLiteral("reason"), QString::fromLatin1(reason));
    send(id, "session.closing", p);
    if (Connection* c = find(id)) c->closeWith(closeCode);
}

void RemoteServer::onTopicChanged(int topic) {
    for (Connection* c : qAsConst(connections_)) {
        if (!c->closing() && c->phase() == Connection::Phase::Authed) c->session.dirtyTopics |= (1u << topic) & kAllTopics;
    }
    if (holdPushes_ == 0) flushPushes();
}

void RemoteServer::flushPushes() {
    const QList<ConnectionId> ids = connections_.keys();  // a send can end a connection and change the table
    for (const ConnectionId id : ids) flushPushes(id);
}

void RemoteServer::flushPushes(ConnectionId id) {
    for (int t = 0; t < 3; ++t) {
        Connection* c = find(id);
        if (c == nullptr || c->phase() != Connection::Phase::Authed || !c->canPush()) return;  // what is left goes out on connectionWritable
        if ((c->session.dirtyTopics & (1u << t)) == 0) continue;
        c->session.dirtyTopics &= ~(1u << t);
        // The newest state, with the rev of that topic's last change: an older unsent version was never queued, so it is replaced.
        const auto topic = static_cast<appstate::Topic>(t);
        const char* type = "state.dashboard";
        QJsonObject body;
        if (topic == appstate::Topic::Dashboard) {
            body = dashboard();
        } else if (topic == appstate::Topic::Slideshow) {
            type = "state.slideshow";
            body = slideshowJson(deps_.state.slideshow(), deps_.wall.fontPercent());
        } else {
            type = "state.tracker";
            body = trackerJson(deps_.state.tracker().snapshot());
        }
        QJsonObject p;
        p.insert(QStringLiteral("epoch"), deps_.state.epoch());
        p.insert(QStringLiteral("rev"), deps_.state.topicRev(topic));
        p.insert(QString::fromLatin1(appstate::topicName(topic)), body);
        send(id, type, p);
    }
}

QJsonObject RemoteServer::dashboard() const {
    QJsonObject d = deps_.wall.dashboard();
    QJsonObject connection;
    const QString address = url();
    connection.insert(QStringLiteral("url"), address.isEmpty() ? QStringLiteral("http://127.0.0.1:%1/").arg(port_) : address);
    d.insert(QStringLiteral("connection"), connection);
    return d;
}

void RemoteServer::refreshDashboard() {
    QJsonObject d = dashboard();
    d.remove(QStringLiteral("serverTimeUtcMs"));  // moves by itself; not a change
    QByteArray bytes = QJsonDocument(d).toJson(QJsonDocument::Compact);
    bytes += QByteArray::number(clockChanges_);
    (void)deps_.state.dashboardChanged(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256));
}

QSet<QString> RemoteServer::connectedDevices() const {
    QSet<QString> out;
    for (const Connection* c : connections_) {
        if (!c->closing() && c->phase() == Connection::Phase::Authed) out.insert(c->deviceId());
    }
    return out;
}

// --- pairing ----------------------------------------------------------------------------------------------------------------------------------

void RemoteServer::schedulePairingTick() {
    const qint64 due = pairing_.nextTickInMs(now());
    if (due < 0) pairingTimer_.stop();
    else pairingTimer_.start(static_cast<int>(qMin<qint64>(due + 1, std::numeric_limits<int>::max())));
}

void RemoteServer::runPairingTick() {
    const bool changed = pairing_.tick(now());
    schedulePairingTick();
    if (changed) emit pairingChanged();
}

bool RemoteServer::openPairing() {
    const bool open = pairing_.open(now());
    schedulePairingTick();
    emit pairingChanged();
    return open;
}

void RemoteServer::closePairing() {
    if (!pairing_.isOpen()) return;
    pairing_.close();
    schedulePairingTick();
    emit pairingChanged();
}

PairingView RemoteServer::pairing() const { return pairing_.view(now()); }

QString RemoteServer::pairingUrl() const {
    const PairingView v = pairing();
    return v.open && listening() ? url() + QStringLiteral("#p=") + v.token : QString();
}

// --- auth (README 3.3, "pre-auth evaluation order"; step numbers below are that list's) -----------------------------------------------------

void RemoteServer::countFailure(ConnectionId id) {
    const Connection* c = connections_.value(id, nullptr);  // also while closing: the failure is the reason it closes
    if (c == nullptr) return;
    ++stats_.authFailures;
    if (ipLimiter_.failure(c->peer(), now())) {
        ++stats_.ipBackoffs;
        qCInfo(lcRemote) << "event=remote.auth_backoff";
    }
}

void RemoteServer::refuseAuth(ConnectionId id, ErrorCode code, const QString& re, const ErrorExtras& extras, int closeCode, Counted counted) {
    if (counted == Counted::Yes) countFailure(id);
    sendError(id, code, re, extras);
    if (Connection* c = find(id)) c->closeWith(closeCode);
}

void RemoteServer::preAuthText(ConnectionId id, const QString& text) {
    const Connection* c = find(id);  // step 1 (closing) was checked by the caller; step 2 (size) is QWebSocket's
    if (c == nullptr) return;
    // 3
    const qint64 blocked = ipLimiter_.blockedForMs(c->peer(), now());
    if (blocked > 0) {
        ErrorExtras x;
        x.retryAfterSec = secondsCeil(blocked);
        refuseAuth(id, ErrorCode::RateLimited, QString(), x, close_code::kAuth, Counted::No);
        return;
    }
    // 4, 5
    const ClientFrame frame = parseClientFrame(text);
    if (frame.refused) {
        refuseAuth(id, *frame.refused, frame.id, ErrorExtras(), close_code::kBadMessage, Counted::Yes);
        return;
    }
    // 6: every other type, known, reserved or unknown, gets the same answer, and its payload is never looked at
    if (classifyType(frame.type) != TypeClass::Auth) {
        refuseAuth(id, ErrorCode::AuthRequired, frame.id, ErrorExtras(), close_code::kAuth, Counted::Yes);
        return;
    }
    // 7
    if (const auto field = checkClientPayload(frame.type, frame.payload)) {
        ErrorExtras x;
        x.field = *field;
        refuseAuth(id, ErrorCode::InvalidPayload, frame.id, x, close_code::kBadMessage, Counted::Yes);
        return;
    }
    // 8, 9
    if (frame.type == QLatin1String("auth.pair")) authPair(id, frame);
    else authResume(id, frame);
}

void RemoteServer::storeFailure(ConnectionId id, const common::Error& error, const QString& re) {
    // secrets.json is locked, unreadable or full: closed, with "try again shortly" (phase 4-6 ruling 7). The phone did nothing wrong.
    ErrorExtras x;
    const std::int64_t due = deps_.secrets.retryDueInMs();
    x.retryAfterSec = secondsCeil(due > 0 ? due : 1000);
    qCWarning(lcRemote).noquote().nospace() << "event=remote.auth result=store_error code=" << QString::fromStdString(error.code);
    refuseAuth(id, ErrorCode::Busy, re, x, close_code::kAuth, Counted::No);
}

RemoteServer::Room RemoteServer::findRoom(const QString& deviceId, const QString& leaving) const {
    QMap<QString, QVector<ConnectionId>> byDevice;  // ids ascending = oldest accepted first
    int total = 0;
    for (const Connection* c : connections_) {
        if (c->closing() || c->phase() != Connection::Phase::Authed) continue;
        if (!leaving.isEmpty() && c->deviceId() == leaving) continue;
        byDevice[c->deviceId()].append(c->id());
        ++total;
    }
    for (QVector<ConnectionId>& ids : byDevice) std::sort(ids.begin(), ids.end());
    Room room;
    const QVector<ConnectionId> own = deviceId.isEmpty() ? QVector<ConnectionId>() : byDevice.value(deviceId);
    if (own.size() >= options_.limits.maxAuthedPerDevice) {
        room.available = true;
        room.closeFirst = own.first();
        room.replaced = true;
        return room;
    }
    if (total < options_.limits.maxAuthed) {
        room.available = true;
        return room;
    }
    // Full (ruling 12): the oldest idle connection of the device holding the most. A tie goes to the device whose oldest idle
    // connection was accepted first. Devices holding fewer are never looked at.
    int most = 0;
    for (const QVector<ConnectionId>& ids : qAsConst(byDevice)) most = qMax(most, ids.size());
    qint64 soonest = std::numeric_limits<qint64>::max();
    for (const QVector<ConnectionId>& ids : qAsConst(byDevice)) {
        if (ids.size() != most) continue;
        for (const ConnectionId id : ids) {
            const qint64 untilIdle = options_.limits.idleMs - (now() - connections_.value(id)->session.lastMessageMs);
            soonest = qMin(soonest, untilIdle);
            if (untilIdle <= 0 && (room.closeFirst == 0 || id < room.closeFirst)) room.closeFirst = id;
        }
    }
    room.available = room.closeFirst != 0;
    room.retryInMs = qMax<qint64>(soonest, 1);
    return room;
}

void RemoteServer::authPair(ConnectionId id, const ClientFrame& frame) {
    runPairingTick();
    const QString method = frame.payload.value(QStringLiteral("method")).toString();
    // 8a
    if (!pairing_.isOpen()) {
        ErrorExtras x;
        x.reason = ErrorReason::PairingClosed;   // no code or picture is on the wall: the text must not say "scan the one now shown" (UX-C3)
        refuseAuth(id, ErrorCode::PairExpired, frame.id, x, close_code::kAuth, Counted::Yes);
        return;
    }
    // 8b, before any secret is compared: the store can be used. Whom this pairing would evict is only looked up here; nothing happens to
    // that device unless every later step succeeds (a wrong code must not cost another phone its pairing).
    const QSet<QString> connected = connectedDevices();
    const common::Result<std::optional<security::DeviceInfo>> leaving = deps_.secrets.evictionCandidate(connected);
    if (!leaving.ok()) {
        storeFailure(id, leaving.error(), frame.id);
        return;
    }
    if (method == QLatin1String("code")) {
        // 8c
        const qint64 blocked = pairing_.codeBlockedForMs(now());
        if (blocked > 0) {
            ErrorExtras x;
            x.retryAfterSec = secondsCeil(blocked);
            refuseAuth(id, ErrorCode::RateLimited, frame.id, x, close_code::kAuth, Counted::No);
            return;
        }
        // 8d
        const Pairing::CodeResult result = pairing_.tryCode(frame.payload.value(QStringLiteral("code")).toString(), now());
        if (result != Pairing::CodeResult::Match) {
            ErrorExtras x;
            if (result == Pairing::CodeResult::Wrong) {
                x.attemptsLeft = pairing_.attemptsLeft();
                x.reason = ErrorReason::WrongCode;   // the screen IS open: the text says to type the code now shown, and that it changes (UX-C4)
            }
            const qint64 tripped = pairing_.codeBlockedForMs(now());
            if (tripped > 0) x.retryAfterSec = secondsCeil(tripped);
            schedulePairingTick();
            refuseAuth(id, result == Pairing::CodeResult::Wrong ? ErrorCode::AuthFailed : ErrorCode::PairCodeLocked, frame.id, x,
                       close_code::kAuth, Counted::Yes);
            emit pairingChanged();
            return;
        }
    } else if (!pairing_.tokenMatches(frame.payload.value(QStringLiteral("pairToken")).toString(), now())) {
        refuseAuth(id, ErrorCode::PairExpired, frame.id, ErrorExtras(), close_code::kAuth, Counted::Yes);
        return;
    }
    // 8e: nothing is consumed and no device is created unless there is room
    const Room room = findRoom(QString(), leaving.value() ? leaving.value()->id : QString());
    if (!room.available) {
        ++stats_.serverFull;
        ErrorExtras x;
        x.retryAfterSec = secondsCeil(room.retryInMs);
        refuseAuth(id, ErrorCode::ServerFull, frame.id, x, close_code::kServerFull, Counted::No);
        return;
    }
    // 8f and 9. The record is written first: if the disk refuses, the secrets stay valid and the operator simply tries again. All of
    // this happens in one event-loop turn, so nobody can use the secrets in between.
    const common::Result<NewDevice> added = deps_.secrets.addDevice(frame.payload.value(QStringLiteral("deviceName")).toString(), connected);
    if (!added.ok()) {
        storeFailure(id, added.error(), frame.id);
        return;
    }
    pairing_.consume(now());
    schedulePairingTick();
    if (room.closeFirst != 0 && find(room.closeFirst) != nullptr) {
        ++stats_.evictedAuthed;
        closeSession(room.closeFirst, "evicted", close_code::kReplaced);
    }
    qCInfo(lcRemote).noquote().nospace() << "event=remote.paired id=" << added.value().info.id;
    completeAuth(id, frame.id, "auth.paired", added.value().info, added.value().token);
    emit pairingChanged();
    if (const auto& evicted = added.value().evicted) emit deviceEvicted(evicted->id, evicted->name);
    emit devicePaired(added.value().info.id, added.value().info.name);
}

void RemoteServer::authResume(ConnectionId id, const ClientFrame& frame) {
    const common::Result<security::DeviceInfo> device = deps_.secrets.resumeDevice(frame.payload.value(QStringLiteral("deviceToken")).toString());
    if (!device.ok()) {
        if (device.error().code == kErrUnknownDeviceToken) {
            refuseAuth(id, ErrorCode::AuthFailed, frame.id, ErrorExtras(), close_code::kAuth, Counted::Yes);
        } else {
            storeFailure(id, device.error(), frame.id);
        }
        return;
    }
    const Room room = findRoom(device.value().id);
    if (!room.available) {
        ++stats_.serverFull;
        ErrorExtras x;
        x.retryAfterSec = secondsCeil(room.retryInMs);
        refuseAuth(id, ErrorCode::ServerFull, frame.id, x, close_code::kServerFull, Counted::No);
        return;
    }
    if (room.closeFirst != 0) {
        ++(room.replaced ? stats_.replacedAuthed : stats_.evictedAuthed);
        closeSession(room.closeFirst, room.replaced ? "replaced" : "evicted", close_code::kReplaced);
    }
    completeAuth(id, frame.id, "auth.ok", device.value(), QString());
}

void RemoteServer::completeAuth(ConnectionId id, const QString& re, const char* type, const security::DeviceInfo& device, const QString& token) {
    Connection* c = find(id);
    if (c == nullptr) return;  // the phone left meanwhile; its record stays and can be removed in settings
    ++stats_.authOk;
    ipLimiter_.success(c->peer());
    c->becomeAuthed(device.id);
    c->session.lastMessageMs = now();
    QJsonObject p;
    p.insert(QStringLiteral("deviceId"), device.id);
    p.insert(QStringLiteral("deviceName"), device.name);
    if (!token.isEmpty()) p.insert(QStringLiteral("deviceToken"), token);
    p.insert(QStringLiteral("epoch"), deps_.state.epoch());
    send(id, type, p, re);
    sendSnapshot(id, QString());
}

void RemoteServer::closeDevice(const QString& deviceId, const char* reason) {
    const QList<ConnectionId> ids = connections_.keys();
    for (const ConnectionId id : ids) {
        const Connection* c = find(id);
        if (c != nullptr && c->phase() == Connection::Phase::Authed && c->deviceId() == deviceId) closeSession(id, reason, close_code::kRevoked);
    }
}

void RemoteServer::onDeviceRemoved(const QString& deviceId) {
    if (pendingLocation_ && pendingLocation_->deviceId == deviceId) endLocationProposal(nullptr);   // nobody left to answer it for
    locationQuietUntil_.remove(deviceId);
    locationChain_.remove(deviceId);
    if (deviceId == forgetting_) return;  // cmdDeviceForget sends its ack first, then closes them (same turn)
    closeDevice(deviceId, "revoked");
}

// --- time confirmation (README 4.3) ---------------------------------------------------------------------------------------------------------

std::optional<TimeProposalView> RemoteServer::timeProposal() const {
    if (!pendingTime_) return std::nullopt;
    TimeProposalView v;
    v.id = pendingTime_->id;
    v.deviceId = pendingTime_->deviceId;
    v.deviceName = pendingTime_->deviceName;
    v.proposedUtc = common::plusMs(pendingTime_->phoneUtc, now() - pendingTime_->receivedMs);
    v.offsetMs = pendingTime_->offsetMs;
    v.ackOnly = pendingTime_->ackOnly;
    v.expiresInMs = qMax<qint64>(0, options_.limits.timeConfirmMs - (now() - pendingTime_->askedMs));
    return v;
}

void RemoteServer::onTimeProposalTimer() {
    if (!pendingTime_) return;
    const qint64 age = now() - pendingTime_->askedMs;
    if (age > options_.limits.timeConfirmMs) expireTimeProposal();
    else timeProposalTimer_.start(static_cast<int>(options_.limits.timeConfirmMs - age + 1));   // fired early: the minute is not over, look again at its end
}

void RemoteServer::endTimeProposal() {
    timeProposalTimer_.stop();
    pendingTime_.reset();
    emit timeProposalChanged();
}

void RemoteServer::expireTimeProposal() {
    if (!pendingTime_) return;
    deps_.time.discardProposal();
    endTimeProposal();
}

common::Status RemoteServer::confirmTimeProposal(quint64 id) {
    if (timeProposalOver()) {   // before the timer said so: core/time counts from the latest proposal, the question's minute from the first (ruling 728)
        expireTimeProposal();
        return common::Status::failure("time.proposal_expired", "the minute of the first proposal is over");
    }
    const common::Status applied = deps_.time.confirmProposal(id);
    if (!applied.ok()) {
        // "no pending": the question was answered elsewhere (the operator confirmed the clock in the settings), so nothing is left to ask (ruling 727)
        if (applied.error().code == "time.proposal_expired" || applied.error().code == "time.no_pending_proposal") endTimeProposal();
        return applied;
    }
    // An ackOnly proposal moved nothing (the operator said the time shown is right), so it is not `time.confirmed`: the log must never say the clock was
    // set by a phone when it was not (ruling 545). Both change the dashboard (the warning ends), hence the same fingerprint step.
    const bool ackOnly = pendingTime_ && pendingTime_->ackOnly;
    qCInfo(lcRemote).noquote().nospace() << (ackOnly ? "event=time.acknowledged device=" : "event=time.confirmed device=") << (pendingTime_ ? pendingTime_->deviceId : QString())
                                         << " offset_ms=" << (pendingTime_ ? pendingTime_->offsetMs : 0);
    ++clockChanges_;
    endTimeProposal();
    refreshDashboard();
    return applied;
}

void RemoteServer::declineTimeProposal(quint64 id) {
    if (!pendingTime_ || pendingTime_->id != id) return;
    expireTimeProposal();
}

// --- location confirmation (README 4.4, phase 7 rulings 193 and 200-202) ----------------------------------------------------------------------

std::optional<LocationProposalView> RemoteServer::locationProposal() const {
    if (!pendingLocation_) return std::nullopt;
    LocationProposalView v;
    v.id = pendingLocation_->id;
    v.deviceId = pendingLocation_->deviceId;
    v.deviceName = pendingLocation_->deviceName;
    v.lat = pendingLocation_->lat;
    v.lng = pendingLocation_->lng;
    v.nameAr = pendingLocation_->name;
    v.zone = pendingLocation_->zone;
    v.expiresInMs = qMax<qint64>(0, options_.limits.locationConfirmMs - (now() - pendingLocation_->receivedMs));
    return v;
}

void RemoteServer::endLocationProposal(const char* outcome, const char* code) {
    if (!pendingLocation_) return;
    const QString deviceId = pendingLocation_->deviceId;
    locationProposalTimer_.stop();
    pendingLocation_.reset();
    if (outcome != nullptr) {
        const QByteArray o(outcome);
        if (o == "declined") locationQuietUntil_.insert(deviceId, now() + options_.limits.locationQuietMs);
        if (o == "expired") {   // the whole chain: phones taking turns cannot bring the question straight back (CR-2d)
            locationChain_.insert(deviceId);
            for (const QString& d : qAsConst(locationChain_)) locationQuietUntil_.insert(d, now() + options_.limits.locationQuietMs);
        }
        QJsonObject p;
        p.insert(QStringLiteral("outcome"), QLatin1String(outcome));
        if (code != nullptr) p.insert(QStringLiteral("code"), QLatin1String(code));
        const QList<ConnectionId> ids = connections_.keys();
        for (const ConnectionId id : ids) {
            const Connection* c = find(id);
            if (c != nullptr && c->phase() == Connection::Phase::Authed && c->deviceId() == deviceId) send(id, "location.decided", p, QString());
        }
        qCInfo(lcRemote).noquote().nospace() << "event=location.decided device=" << deviceId << " outcome=" << outcome;
    }
    if (outcome == nullptr || QByteArray(outcome) != "replaced") locationChain_.clear();
    emit locationProposalChanged();
}

void RemoteServer::expireLocationProposal() { endLocationProposal("expired"); }

common::Result<bool> RemoteServer::confirmLocationProposal(quint64 id) {
    if (pendingLocation_ && now() - pendingLocation_->receivedMs >= options_.limits.locationConfirmMs) expireLocationProposal();
    if (!pendingLocation_ || pendingLocation_->id != id) return false;
    const PendingLocation p = *pendingLocation_;
    ++holdPushes_;   // the outcome first, then the dashboard it caused (as a direct reply goes before its pushes, S14)
    const common::Result<config::ConfigChange> changed = deps_.config.update(locationEdit(p.lat, p.lng, p.name, p.zone), config::Origin::Phone);
    if (changed.ok()) {
        endLocationProposal("confirmed");
    } else {
        const std::string& e = changed.error().code;
        const bool later = e == storage::kErrTransient || e == config::kErrUnavailable || e == config::kErrReadOnly || e == config::kErrNotLoaded;
        endLocationProposal("failed", codeName(later ? ErrorCode::Busy : ErrorCode::Internal));
    }
    --holdPushes_;
    if (holdPushes_ == 0) flushPushes();
    if (!changed.ok()) return changed.error();
    return true;
}

void RemoteServer::declineLocationProposal(quint64 id) {
    if (!pendingLocation_ || pendingLocation_->id != id) return;
    endLocationProposal("declined");
}

void RemoteServer::failLocationProposal(quint64 id) {
    if (!pendingLocation_ || pendingLocation_->id != id) return;
    endLocationProposal("failed", codeName(ErrorCode::Busy));
}

void RemoteServer::tick() {
    runPairingTick();
    if (timeProposalOver()) expireTimeProposal();
    if (pendingLocation_ && now() - pendingLocation_->receivedMs >= options_.limits.locationConfirmMs) expireLocationProposal();
}

}  // namespace mithnah::remote
