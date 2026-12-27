// The phone remote's server (work order 5A): one port for the embedded page and the WebSocket, pairing, device auth, command dispatch
// and state pushes, exactly as remote/protocol/README.md says. QtCore + QtNetwork + QtWebSockets; main thread only.
//
// The app (Phase 7) builds it next to AppState, SecretsStore, ConfigStore, LibraryIndex and TimeSource, gives it a WallBridge, calls
// start(), and connects its signals to the pairing screen and the time-confirmation panel. After anything that may change the
// dashboard (the minute tick, the next prayer, a clock warning) it calls refreshDashboard(); config changes and the server's own
// address are followed automatically.
//
// Revisions, epoch and the slideshow/tracker rules live in AppState; the server never keeps its own copy of the state. A command runs
// with pushes held back, its direct reply goes out, then the pushes it caused (S14).
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTcpServer>
#include <QTimer>
#include <QVector>

#include <functional>
#include <optional>

#include "appstate/app_state.h"
#include "common/result.h"
#include "config/config_store.h"
#include "content/library_index.h"
#include "remote/server/address_watch.h"
#include "remote/server/city_directory.h"
#include "remote/server/connection.h"
#include "remote/server/device_store.h"
#include "remote/server/limits.h"
#include "remote/server/pairing.h"
#include "remote/server/protocol.h"
#include "remote/server/wall_bridge.h"
#include "time/time_source.h"

namespace mithnah::remote {

/// What the server works on. Everything outlives the server.
struct RemoteDeps {
    appstate::AppState& state;
    DeviceStore& secrets;   ///< the paired devices only (ruling 143): never the PIN
    config::ConfigStore& config;
    const content::LibraryIndex& library;
    const CityDirectory& cities;
    time::TimeSource& time;
    WallBridge& wall;
    security::RandomSource& random;
};

struct RemoteOptions {
    quint16 port = 3100;                  ///< 0: any free port (tests)
    RemoteLimits limits;
    AddressProvider addresses;            ///< default: localPrivateAddresses
    std::function<qint64()> monotonicMs;  ///< default: common::systemClock().monotonicMs(), the clock core/time's timers use
    /// Tests: every outgoing frame is checked against the schema; a violation is reported through qCritical and counted.
    bool checkOutgoing = false;
};

/// Counters for tests and the diagnostics page. No secret, no address.
struct RemoteStats {
    quint64 accepted = 0, acceptErrors = 0, refusedPerIp = 0, evictedPreAuth = 0, httpResponses = 0, upgrades = 0;
    quint64 authOk = 0, authFailures = 0, authTimeouts = 0, ipBackoffs = 0;
    quint64 evictedAuthed = 0, replacedAuthed = 0, serverFull = 0, abortedClosing = 0;
    quint64 commandsRun = 0, refusedMessages = 0, outgoingInvalid = 0;
};

/// The time-confirmation panel (README 4.3).
struct TimeProposalView {
    quint64 id = 0;
    QString deviceId;
    QString deviceName;
    common::UtcMs proposedUtc;   ///< the phone's time, running on since the message arrived
    qint64 offsetMs = 0;         ///< phone minus wall when it arrived
    qint64 expiresInMs = 0;      ///< a proposal that replaced a pending one has what was left of the first one's 60 s (ruling 728)
    /// The phone agrees (within 2 minutes) with a wall time that is in Doubt (ruling 545, README 4.3): confirming this proposal moves no clock, it only
    /// says that the time shown is right. The panel must ask that question, not "set the phone's time"; its sentence is Phase 3's.
    bool ackOnly = false;
};

/// The location-confirmation prompt (README 4.4, phase 7 ruling 193): typed coordinates from a phone wait for a key press at the wall.
struct LocationProposalView {
    quint64 id = 0;
    QString deviceId;
    QString deviceName;
    double lat = 0;
    double lng = 0;
    QString nameAr;   ///< what will be saved as the location's name (the phone's, or the nearest city's within 50 km, or empty)
    QString zone;     ///< the time zone that will be saved (the nearest bundled city's)
    qint64 expiresInMs = 0;
};

class RemoteServer final : public QObject, private ConnectionHost {
    Q_OBJECT
public:
    RemoteServer(const RemoteDeps& deps, RemoteOptions options, QObject* parent = nullptr);
    ~RemoteServer() override;

    /// Binds loopback and every private address to one port (the first free one from `port` on, portAttempts tries). Error
    /// "remote.listen_failed": no port worked; the address watch keeps trying.
    common::Status start();
    /// Tells every phone (`session.closing`, 1001), closes everything and stops listening. Also called by the destructor.
    void stop();
    bool listening() const { return !listeners_.isEmpty(); }
    quint16 port() const { return port_; }
    /// http://<best private address>:<port>/ ; loopback when the PC has no private address. Empty before start().
    QString url() const;
    /// One per private address, best first.
    QStringList urls() const;

    // --- pairing screen (the wall gates opening it with the settings PIN, not the server) ------------------------------------------------
    bool openPairing();
    void closePairing();
    PairingView pairing() const;
    /// The QR content: url() + "#p=" + token; empty while closed. Never log it.
    QString pairingUrl() const;

    // --- time-confirmation panel ----------------------------------------------------------------------------------------------------------
    std::optional<TimeProposalView> timeProposal() const;
    /// A key press at the wall. Errors: those of TimeSource::confirmProposal; "time.proposal_expired" also past the first proposal's 60 s.
    common::Status confirmTimeProposal(quint64 id);
    void declineTimeProposal(quint64 id);

    // --- location-confirmation prompt (README 4.4) -------------------------------------------------------------------------------------------
    std::optional<LocationProposalView> locationProposal() const;
    /// The key press at the wall that keeps the point: true when it was saved, false when nothing with this id is pending any more (it
    /// expired or was replaced; nothing changes). Errors: those of ConfigStore::update. Saved or failed, the prompt is over and the
    /// proposing phone is told (`location.decided`).
    common::Result<bool> confirmLocationProposal(quint64 id);
    void declineLocationProposal(quint64 id);
    /// The wall could not show the question (another prompt held its place): the proposing phone hears `failed` with `busy`, nothing changes.
    void failLocationProposal(quint64 id);

    // --- state ---------------------------------------------------------------------------------------------------------------------------------
    /// Rebuilds the dashboard and, when it differs from the last one, gives it a revision and pushes it.
    void refreshDashboard();
    /// The full $defs/Dashboard as sent to phones.
    QJsonObject dashboard() const;

    /// Devices with an open connection now (the settings list).
    QSet<QString> connectedDevices() const;
    const RemoteStats& stats() const { return stats_; }
    /// Every connection the server still owns, in any phase (tests: it must return to what it was).
    int openConnections() const { return connections_.size(); }
    /// The names in the dispatch table (a test compares them with $defs/ClientType).
    static QStringList dispatchedTypes();
    /// Runs the time-driven work now (address watch excluded). Tests with a fake monotonic clock call it after advancing.
    void tick();
    /// The slot of the time proposal's one-shot timer: past the minute it expires the proposal, before that it re-arms for what is left. Public so a test can
    /// fire it at a moment of its choosing (a real timer cannot be made to fire early or late on demand).
    void onTimeProposalTimer();
    /// Milliseconds the time proposal's timer has left; -1 when it is not running (tests).
    int timeProposalTimerRemainingMs() const { return timeProposalTimer_.remainingTime(); }
    /// Re-reads the addresses now instead of at the next poll.
    void checkAddresses();

signals:
    void urlChanged();
    /// The pairing view changed (opened, rotated, code try used up, closed).
    void pairingChanged();
    void devicePaired(const QString& deviceId, const QString& deviceName);
    /// The device limit was reached: pairing the new one removed this one, the least recently used. The wall has to say so. Comes just
    /// before devicePaired of the same pairing; the removed phone's connections are already closing (`revoked`).
    void deviceEvicted(const QString& deviceId, const QString& deviceName);
    /// Show, replace or (when timeProposal() is empty) hide the panel.
    void timeProposalChanged();
    /// A phone command was carried out (its direct reply was a success). `type` is the protocol type, e.g. "slideshow.next".
    void commandApplied(const QString& type);
    /// Show, replace or (when locationProposal() is empty) hide the location prompt.
    void locationProposalChanged();

private:
    // ConnectionHost
    HttpDecision connectionHead(ConnectionId id, const std::optional<HttpHead>& head, bool trailingBytes) override;
    void connectionText(ConnectionId id, const QString& text) override;
    void connectionAuthTimeout(ConnectionId id) override;
    void connectionViolation(ConnectionId id) override;
    void connectionWritable(ConnectionId id) override;
    void connectionClosing(ConnectionId id) override;
    void connectionGone(ConnectionId id) override;

    // listening
    common::Status bindAll(const QVector<QHostAddress>& addresses);
    /// nullptr on failure; `inUse` says whether another program holds the port.
    QTcpServer* listenOn(const QHostAddress& address, quint16 port, bool& inUse);
    void closeListeners();
    void addressesChanged();
    struct Listener;
    /// acceptSome() in the next event-loop turn; nothing when it is already posted.
    void postAccept(Listener* listener);
    /// Takes at most maxAcceptsPerTurn waiting connections and posts itself again while more wait.
    void acceptSome(Listener* listener);
    void acceptFailed(Listener* listener);
    void enforcePreAuthTotal();
    QVector<QHostAddress> wantedAddresses() const;

    // sending
    struct ErrorExtras {
        std::optional<int> retryAfterSec;
        std::optional<int> attemptsLeft;
        std::optional<double> distanceKm;
        std::optional<qint64> currentRev;
        QString field;
        std::optional<ErrorReason> reason;   ///< a fixed catalogue text instead of the code's (ruling 134)
    };
    Connection* find(ConnectionId id) const;  ///< nullptr when unknown or closing
    void send(ConnectionId id, const char* type, const QJsonObject& payload, const QString& re = QString());
    void sendError(ConnectionId id, ErrorCode code, const QString& re, const ErrorExtras& extras);
    void sendError(ConnectionId id, ErrorCode code, const QString& re = QString()) { sendError(id, code, re, ErrorExtras()); }
    void sendSnapshot(ConnectionId id, const QString& re);
    void closeSession(ConnectionId id, const char* reason, int closeCode);
    void onTopicChanged(int topic);
    void flushPushes();
    void flushPushes(ConnectionId id);

    // auth
    enum class Counted { Yes, No };
    void preAuthText(ConnectionId id, const QString& text);
    void refuseAuth(ConnectionId id, ErrorCode code, const QString& re, const ErrorExtras& extras, int closeCode, Counted counted);
    /// One pre-auth failure of the connection's address (also for a connection that is already closing).
    void countFailure(ConnectionId id);
    void closeDevice(const QString& deviceId, const char* reason);
    void authPair(ConnectionId id, const ClientFrame& frame);
    void authResume(ConnectionId id, const ClientFrame& frame);
    void completeAuth(ConnectionId id, const QString& re, const char* type, const security::DeviceInfo& device, const QString& token);
    struct Room {
        bool available = false;
        ConnectionId closeFirst = 0;   ///< 0: nothing has to go
        bool replaced = false;         ///< closeFirst is this device's own oldest connection
        qint64 retryInMs = 0;
    };
    /// `leaving`: a device whose connections are about to be closed and do not count (empty: none).
    Room findRoom(const QString& deviceId, const QString& leaving = QString()) const;
    void storeFailure(ConnectionId id, const common::Error& error, const QString& re);
    void onDeviceRemoved(const QString& deviceId);
    void schedulePairingTick();
    void runPairingTick();

    // commands (commands.cpp)
    struct Reply {
        bool ok = true;
        // success
        const char* type = "ack";
        QJsonObject payload;
        // refusal
        ErrorCode code = ErrorCode::Internal;
        ErrorExtras extras;
        bool sent = false;  ///< the handler replied by itself
    };
    struct Command {
        ConnectionId id = 0;
        QString messageId;
        QString deviceId;
        QJsonObject payload;
    };
    using Handler = Reply (RemoteServer::*)(const Command&);
    enum class Rate { None, Search, Settings, TimeSync };
    struct Entry {
        const char* type;
        Handler handler;
        Rate rate;
        bool mutating;  ///< `busy` while the wall does not accept remote changes
    };
    static const QVector<Entry>& table();
    void authedText(ConnectionId id, const QString& text);
    /// Counts a refused message; true when the connection was closed for abuse.
    bool countRefused(ConnectionId id, bool badMessage);
    static Reply refusal(ErrorCode code, const ErrorExtras& extras = ErrorExtras());
    static Reply ofResult(const appstate::CommandResult& r);
    Reply changeConfig(const char* field, const std::function<void(config::Config&)>& edit);
    Reply moveLocation(const Command& c, double lat, double lng, const QString& name, const QString& zone, const char* field);
    /// The 50 km question of README 4.1: a refusal while the point is far and the phone has not said confirmFar, else ok.
    Reply farCheck(const Command& c, double lat, double lng) const;
    std::function<void(config::Config&)> locationEdit(double lat, double lng, const QString& name, const QString& zone) const;
    QString deviceName(const QString& deviceId) const;

    Reply cmdStateGet(const Command& c);
    Reply cmdSlideNext(const Command& c);
    Reply cmdSlidePrev(const Command& c);
    Reply cmdSlideFirst(const Command& c);
    Reply cmdSlideLast(const Command& c);
    Reply cmdSlideGoto(const Command& c);
    Reply cmdSlideBlank(const Command& c);
    Reply cmdSlideClose(const Command& c);
    Reply cmdSlideFont(const Command& c);
    Reply cmdLibraryBrowse(const Command& c);
    Reply cmdLibrarySearch(const Command& c);
    Reply cmdLibraryOpen(const Command& c);
    Reply cmdTrackerOpen(const Command& c);
    Reply cmdTrackerClose(const Command& c);
    Reply cmdTrackerNext(const Command& c);
    Reply cmdTrackerPrev(const Command& c);
    Reply cmdTrackerReset(const Command& c);
    Reply cmdTrackerSetRakahs(const Command& c);
    Reply cmdTrackerSelectPrayer(const Command& c);
    Reply cmdTrackerSetImam(const Command& c);
    Reply cmdAnnouncement(const Command& c);
    Reply cmdHijriCorrection(const Command& c);
    Reply cmdSearchCities(const Command& c);
    Reply cmdSetCity(const Command& c);
    Reply cmdSetCoords(const Command& c);
    Reply cmdTimeSync(const Command& c);
    Reply cmdDeviceForget(const Command& c);

    void endTimeProposal();
    void expireTimeProposal();
    /// Ends the pending location (if any) and tells the device that sent it: `outcome` is a README 4.4 value; `code` an ErrorCode name.
    void endLocationProposal(const char* outcome, const char* code = nullptr);
    void expireLocationProposal();
    qint64 now() const { return options_.monotonicMs(); }

    RemoteDeps deps_;
    RemoteOptions options_;
    WebAssets assets_;
    RemoteStats stats_;

    bool running_ = false;
    quint16 port_ = 0;
    QHash<QHostAddress, QTcpServer*> listeners_;
    QVector<QHostAddress> bound_;       ///< private addresses in use, best first
    QSet<QByteArray> allowedHosts_;
    bool listenFailed_ = false;    ///< logged; no port has been bound since
    QString lastUrl_;
    QTimer addressTimer_;

    QHash<ConnectionId, Connection*> connections_;
    QVector<ConnectionId> closingOrder_;  ///< the connections in their close handshake, oldest first (at most limits.maxClosing)
    ConnectionId nextId_ = 1;
    quint64 nextMessageId_ = 1;
    int holdPushes_ = 0;

    IpLimiter ipLimiter_;
    Pairing pairing_;
    QTimer pairingTimer_;
    QString forgetting_;               ///< the device whose own device.forget is running

    struct PendingTime {
        quint64 id = 0;
        QString deviceId;
        QString deviceName;
        common::UtcMs phoneUtc;
        qint64 offsetMs = 0;
        qint64 receivedMs = 0;  ///< when this proposal arrived: the phone's time runs on from here
        qint64 askedMs = 0;     ///< when the first proposal of the chain arrived: the question's 60 s count from here (ruling 728)
        bool ackOnly = false;   ///< from core/time: the phone agreed with a time in Doubt (ruling 545)
    };
    std::optional<PendingTime> pendingTime_;
    /// Past its 60 s: valid through the minute inclusive, the same rule as core/time (ruling 564).
    bool timeProposalOver() const { return pendingTime_ && now() - pendingTime_->askedMs > options_.limits.timeConfirmMs; }
    QTimer timeProposalTimer_;
    struct PendingLocation {
        quint64 id = 0;
        QString deviceId;
        QString deviceName;
        double lat = 0;
        double lng = 0;
        QString name;
        QString zone;
        qint64 receivedMs = 0;
    };
    std::optional<PendingLocation> pendingLocation_;
    quint64 nextLocationId_ = 1;
    QHash<QString, qint64> locationQuietUntil_;   ///< device -> monotonic ms until which its coordinates are `suppressed`
    QSet<QString> locationChain_;                 ///< every device that proposed since the pending chain began (all go quiet at its expiry)
    QTimer locationProposalTimer_;
    int clockChanges_ = 0;             ///< part of the dashboard fingerprint: a confirmed time must reach the phones
};

}  // namespace mithnah::remote
