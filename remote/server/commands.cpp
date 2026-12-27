// Everything an authenticated phone may ask for (README 4.1, 4.3, 5) behind one dispatch table, and the post-auth evaluation order of
// README 3.3. A type that is not in table() has no code path to anything (S11); the table is compared with $defs/ClientType in tests.
#include "remote/server/remote_server.h"

#include <QJsonArray>
#include <QLoggingCategory>

#include <cmath>

#include "errors/catalogue.h"
#include "remote/protocol/time_sync_reply.h"
#include "remote/server/wire.h"

Q_DECLARE_LOGGING_CATEGORY(lcRemote)

namespace mithnah::remote {

namespace {

constexpr double kFarKm = 50.0;  // README 4.1: farther needs confirmFar
constexpr int kCityListRetrySec = 2;  // plan 3 of 1.0.2: the list is read in the background, about a second on a weak PC

enum class CityList { Usable, Loading, Failed };

/// Whether the city list can answer now. While it loads, the load is started if nobody has (warm) and the caller answers Busy with
/// retryAfterSec; after its one failed read the caller answers Internal. The wall's thread never reads the list itself.
CityList cityListState(const CityDirectory& cities) {
    if (cities.ready()) return CityList::Usable;
    if (cities.failed()) return CityList::Failed;
    cities.warm();
    return CityList::Loading;
}

std::optional<qint64> ifRevOf(const QJsonObject& p) {
    const QJsonValue v = p.value(QStringLiteral("ifRev"));
    if (!v.isDouble()) return std::nullopt;
    return static_cast<qint64>(v.toDouble());  // the schema bounds it to 0..2^53-1, exact in a double
}

/// The payload passed the schema: an integer member within int range.
int intOf(const QJsonObject& p, const char* name) { return static_cast<int>(p.value(QLatin1String(name)).toDouble()); }

}  // namespace

const QVector<RemoteServer::Entry>& RemoteServer::table() {
    using S = RemoteServer;
    static const QVector<Entry> kTable = {
        {"state.get", &S::cmdStateGet, Rate::None, false},
        {"slideshow.next", &S::cmdSlideNext, Rate::None, true},
        {"slideshow.prev", &S::cmdSlidePrev, Rate::None, true},
        {"slideshow.first", &S::cmdSlideFirst, Rate::None, true},
        {"slideshow.last", &S::cmdSlideLast, Rate::None, true},
        {"slideshow.goto", &S::cmdSlideGoto, Rate::None, true},
        {"slideshow.blank", &S::cmdSlideBlank, Rate::None, true},
        {"slideshow.close", &S::cmdSlideClose, Rate::None, true},
        {"slideshow.font", &S::cmdSlideFont, Rate::None, true},
        {"library.browse", &S::cmdLibraryBrowse, Rate::None, false},
        {"library.search", &S::cmdLibrarySearch, Rate::Search, false},
        {"library.open", &S::cmdLibraryOpen, Rate::None, true},
        {"tracker.open", &S::cmdTrackerOpen, Rate::None, true},
        {"tracker.close", &S::cmdTrackerClose, Rate::None, true},
        {"tracker.next", &S::cmdTrackerNext, Rate::None, true},
        {"tracker.prev", &S::cmdTrackerPrev, Rate::None, true},
        {"tracker.reset", &S::cmdTrackerReset, Rate::None, true},
        {"tracker.setRakahs", &S::cmdTrackerSetRakahs, Rate::None, true},
        {"tracker.selectPrayer", &S::cmdTrackerSelectPrayer, Rate::None, true},
        {"tracker.setImam", &S::cmdTrackerSetImam, Rate::Settings, true},
        {"announcement.set", &S::cmdAnnouncement, Rate::Settings, true},
        {"hijri.correction.set", &S::cmdHijriCorrection, Rate::Settings, true},
        {"location.searchCities", &S::cmdSearchCities, Rate::Search, false},
        {"location.setCity", &S::cmdSetCity, Rate::Settings, true},
        {"location.setCoords", &S::cmdSetCoords, Rate::Settings, true},
        {"time.sync", &S::cmdTimeSync, Rate::TimeSync, true},
        // Not "mutating": a phone can always log itself out, whatever the wall is doing.
        {"device.forget", &S::cmdDeviceForget, Rate::None, false},
    };
    return kTable;
}

QStringList RemoteServer::dispatchedTypes() {
    QStringList out;
    for (const Entry& e : table()) out << QString::fromLatin1(e.type);
    return out;
}

bool RemoteServer::countRefused(ConnectionId id, bool badMessage) {
    Connection* c = find(id);
    if (c == nullptr) return true;
    ++stats_.refusedMessages;
    const bool abuse = c->session.refused.add(now()) > options_.limits.maxRefusedPer10Sec;
    const bool bad = badMessage && c->session.bad.add(now()) >= options_.limits.maxBadPerMinute;
    if (!abuse && !bad) return false;
    c->closeWith(bad ? close_code::kBadMessage : close_code::kRateAbuse);
    return true;
}

void RemoteServer::authedText(ConnectionId id, const QString& text) {
    Connection* c = find(id);  // 1
    if (c == nullptr) return;
    const qint64 t = now();
    c->session.lastMessageMs = t;
    // 2: the device must still be paired at this very moment
    const QString deviceId = c->deviceId();
    QString deviceName;
    const QVector<security::DeviceInfo> devices = deps_.secrets.devices();
    for (const security::DeviceInfo& d : devices) {
        if (d.id == deviceId) deviceName = d.name;
    }
    if (deviceName.isEmpty()) {
        sendError(id, ErrorCode::TokenRevoked);
        if (Connection* again = find(id)) again->closeWith(close_code::kRevoked);
        return;
    }
    // 3
    if (!c->session.all.take(t)) {
        ErrorExtras x;
        x.retryAfterSec = c->session.all.retryAfterSec();
        sendError(id, ErrorCode::RateLimited, QString(), x);
        (void)countRefused(id, false);
        return;
    }
    // 4, 5
    const ClientFrame frame = parseClientFrame(text);
    if (frame.refused) {
        sendError(id, *frame.refused, frame.id);
        if (*frame.refused != ErrorCode::UnsupportedVersion) {
            (void)countRefused(id, true);
        } else if (Connection* again = find(id)) {
            again->closeWith(close_code::kBadMessage);
        }
        return;
    }
    // 6
    const TypeClass kind = classifyType(frame.type);
    if (kind == TypeClass::Auth) {
        sendError(id, ErrorCode::AlreadyAuthenticated, frame.id);
        return;
    }
    if (kind == TypeClass::WallOnly) {
        sendError(id, ErrorCode::WallOnly, frame.id);
        return;
    }
    const Entry* entry = nullptr;
    for (const Entry& e : table()) {
        if (frame.type == QLatin1String(e.type)) entry = &e;
    }
    if (kind == TypeClass::Unknown || entry == nullptr) {
        sendError(id, ErrorCode::UnknownType, frame.id);
        (void)countRefused(id, true);
        return;
    }
    // 7
    TokenBucket* bucket = nullptr;
    if (entry->rate == Rate::Search) bucket = &c->session.search;
    if (entry->rate == Rate::Settings) bucket = &c->session.settings;
    if (entry->rate == Rate::TimeSync) bucket = &c->session.timeSync;
    if (bucket != nullptr && !bucket->take(t)) {
        ErrorExtras x;
        x.retryAfterSec = bucket->retryAfterSec();
        sendError(id, ErrorCode::RateLimited, frame.id, x);
        (void)countRefused(id, false);
        return;
    }
    // 8
    if (const auto field = checkClientPayload(frame.type, frame.payload)) {
        ErrorExtras x;
        x.field = *field;
        sendError(id, ErrorCode::InvalidPayload, frame.id, x);
        (void)countRefused(id, true);
        return;
    }
    // 9
    if (entry->mutating && deps_.wall.restarting()) {
        ErrorExtras x;
        x.reason = ErrorReason::Restarting;
        sendError(id, ErrorCode::Busy, frame.id, x);
        return;
    }
    if (entry->mutating && !deps_.wall.acceptsRemoteChanges()) {
        sendError(id, ErrorCode::Busy, frame.id);
        return;
    }
    // 10-13: pushes wait until the direct reply is out (S14)
    ++stats_.commandsRun;
    ++holdPushes_;
    const Command command{id, frame.id, deviceId, frame.payload};
    const Reply reply = (this->*entry->handler)(command);
    if (!reply.sent) {
        if (reply.ok) send(id, reply.type, reply.payload, frame.id);
        else sendError(id, reply.code, frame.id, reply.extras);
    }
    if (reply.ok) emit commandApplied(QString::fromLatin1(entry->type));
    --holdPushes_;
    if (holdPushes_ == 0) flushPushes();
}

RemoteServer::Reply RemoteServer::refusal(ErrorCode code, const ErrorExtras& extras) {
    Reply r;
    r.ok = false;
    r.code = code;
    r.extras = extras;
    return r;
}

RemoteServer::Reply RemoteServer::ofResult(const appstate::CommandResult& r) {
    switch (r.outcome) {
        case appstate::Outcome::Applied:
        case appstate::Outcome::NoChange: {
            Reply ok;
            if (r.applied()) ok.payload.insert(QStringLiteral("rev"), r.rev);  // `rev` is the change this command caused; a no-op has none
            return ok;
        }
        case appstate::Outcome::NoDeck: return refusal(ErrorCode::NoDeck);
        case appstate::Outcome::TrackerClosed: return refusal(ErrorCode::TrackerClosed);
        case appstate::Outcome::Conflict: {
            ErrorExtras x;
            x.currentRev = r.currentRev;
            return refusal(ErrorCode::Conflict, x);
        }
        case appstate::Outcome::Rejected: break;
    }
    qCWarning(lcRemote).noquote().nospace() << "event=remote.command result=rejected code=" << QString::fromStdString(r.errorCode)
                                            << " support=" << errors::describe(r.errorCode).supportNumber;
    return refusal(ErrorCode::Internal);
}

// --- state, slideshow, tracker ------------------------------------------------------------------------------------------------------------------

RemoteServer::Reply RemoteServer::cmdStateGet(const Command& c) {
    sendSnapshot(c.id, c.messageId);
    Reply r;
    r.sent = true;
    return r;
}

RemoteServer::Reply RemoteServer::cmdSlideNext(const Command& c) { return ofResult(deps_.state.slideshowNext(ifRevOf(c.payload))); }
RemoteServer::Reply RemoteServer::cmdSlidePrev(const Command& c) { return ofResult(deps_.state.slideshowPrev(ifRevOf(c.payload))); }
RemoteServer::Reply RemoteServer::cmdSlideFirst(const Command& c) { return ofResult(deps_.state.slideshowFirst(ifRevOf(c.payload))); }
RemoteServer::Reply RemoteServer::cmdSlideLast(const Command& c) { return ofResult(deps_.state.slideshowLast(ifRevOf(c.payload))); }
RemoteServer::Reply RemoteServer::cmdSlideGoto(const Command& c) {
    return ofResult(deps_.state.slideshowGoto(intOf(c.payload, "page"), ifRevOf(c.payload)));
}
RemoteServer::Reply RemoteServer::cmdSlideBlank(const Command& c) {
    const QJsonValue on = c.payload.value(QStringLiteral("on"));
    return ofResult(deps_.state.slideshowBlank(on.isBool() ? std::optional<bool>(on.toBool()) : std::nullopt, ifRevOf(c.payload)));
}
RemoteServer::Reply RemoteServer::cmdSlideClose(const Command& c) { return ofResult(deps_.state.slideshowClose(ifRevOf(c.payload))); }
/// The app owns the size (its steps, bounds and where it is kept); the change comes back as AppState's, so its revision is known here.
RemoteServer::Reply RemoteServer::cmdSlideFont(const Command& c) {
    if (!deps_.state.slideshow().active()) return refusal(ErrorCode::NoDeck);
    const qint64 before = deps_.state.topicRev(appstate::Topic::Slideshow);
    deps_.wall.stepFont(intOf(c.payload, "step"));
    Reply r;
    const qint64 after = deps_.state.topicRev(appstate::Topic::Slideshow);
    if (after > before) r.payload.insert(QStringLiteral("rev"), after);
    return r;
}

RemoteServer::Reply RemoteServer::cmdTrackerOpen(const Command& c) {
    std::optional<int> rakahs;
    if (c.payload.contains(QStringLiteral("rakahs"))) rakahs = intOf(c.payload, "rakahs");
    return ofResult(deps_.state.trackerOpen(rakahs));
}
RemoteServer::Reply RemoteServer::cmdTrackerClose(const Command& c) { return ofResult(deps_.state.trackerClose(ifRevOf(c.payload))); }
RemoteServer::Reply RemoteServer::cmdTrackerNext(const Command& c) { return ofResult(deps_.state.trackerNext(ifRevOf(c.payload))); }
RemoteServer::Reply RemoteServer::cmdTrackerPrev(const Command& c) { return ofResult(deps_.state.trackerPrev(ifRevOf(c.payload))); }
RemoteServer::Reply RemoteServer::cmdTrackerReset(const Command& c) { return ofResult(deps_.state.trackerReset(ifRevOf(c.payload))); }
RemoteServer::Reply RemoteServer::cmdTrackerSetRakahs(const Command& c) { return ofResult(deps_.state.trackerSetRakahs(intOf(c.payload, "rakahs"))); }

// --- library --------------------------------------------------------------------------------------------------------------------------------------

namespace {

QJsonObject libraryPayload(const content::LibraryPage& page, int offset) {
    QJsonArray items;
    for (const content::LibraryEntry& e : page.items) items.append(libraryItemJson(e));
    QJsonObject p;
    p.insert(QStringLiteral("offset"), offset);
    p.insert(QStringLiteral("total"), page.total);
    p.insert(QStringLiteral("items"), items);
    return p;
}

std::optional<content::DeckKind> kindOf(const QJsonObject& p) {
    const QJsonValue k = p.value(QStringLiteral("kind"));
    return k.isString() ? content::parseDeckKind(k.toString()) : std::nullopt;
}

}  // namespace

RemoteServer::Reply RemoteServer::cmdLibraryBrowse(const Command& c) {
    const int offset = intOf(c.payload, "offset");
    Reply r;
    r.type = "library.result";
    r.payload = libraryPayload(deps_.library.browse(kindOf(c.payload), offset, intOf(c.payload, "limit")), offset);
    return r;
}

RemoteServer::Reply RemoteServer::cmdLibrarySearch(const Command& c) {
    const int offset = intOf(c.payload, "offset");
    Reply r;
    r.type = "library.result";
    r.payload = libraryPayload(
        deps_.library.search(c.payload.value(QStringLiteral("query")).toString(), kindOf(c.payload), offset, intOf(c.payload, "limit")), offset);
    return r;
}

RemoteServer::Reply RemoteServer::cmdLibraryOpen(const Command& c) {
    const std::optional<content::DeckKind> kind = kindOf(c.payload);
    if (!kind) return refusal(ErrorCode::Internal);  // not reachable: the schema allows only the known kinds
    // The id is looked up in the index only; a hidden deck looks like an unknown one.
    common::Result<content::Deck> deck = deps_.library.open(*kind, c.payload.value(QStringLiteral("id")).toString());
    if (!deck.ok()) {
        if (deck.error().code == content::library_errors::kNotFound) return refusal(ErrorCode::NotFound);
        qCWarning(lcRemote).noquote().nospace() << "event=remote.open result=failed code=" << QString::fromStdString(deck.error().code)
                                                << " support=" << errors::describe(deck.error()).supportNumber;
        return refusal(ErrorCode::Internal);
    }
    return ofResult(deps_.state.openDeck(std::move(deck).value()));
}

// --- settings a phone may change (all through ConfigStore: validated, undoable, persisted) -----------------------------------------------------

RemoteServer::Reply RemoteServer::changeConfig(const char* field, const std::function<void(config::Config&)>& edit) {
    const qint64 before = deps_.state.topicRev(appstate::Topic::Dashboard);
    const common::Result<config::ConfigChange> changed = deps_.config.update(edit, config::Origin::Phone);
    if (changed.ok()) {
        // ConfigStore::changed has already run refreshDashboard(), so the revision of this change is known.
        Reply r;
        const qint64 after = deps_.state.topicRev(appstate::Topic::Dashboard);
        if (after > before) r.payload.insert(QStringLiteral("rev"), after);
        return r;
    }
    const std::string& code = changed.error().code;
    if (code == config::kErrInvalidValue) {
        // The config's own bound is tighter than the schema's here (for example 240 UTF-16 units against 240 code points).
        ErrorExtras x;
        x.field = QString::fromLatin1(field);
        return refusal(ErrorCode::InvalidPayload, x);
    }
    qCWarning(lcRemote).noquote().nospace() << "event=remote.config result=failed code=" << QString::fromStdString(code)
                                            << " support=" << errors::describe(changed.error()).supportNumber;
    // The file cannot be written at the moment (locked, still being re-read): try again later. Anything else is a fault.
    return refusal(code == storage::kErrTransient || code == config::kErrUnavailable || code == config::kErrReadOnly || code == config::kErrNotLoaded ? ErrorCode::Busy : ErrorCode::Internal);
}

RemoteServer::Reply RemoteServer::cmdAnnouncement(const Command& c) {
    const QString text = c.payload.value(QStringLiteral("text")).toString().trimmed();
    const QJsonValue enabled = c.payload.value(QStringLiteral("enabled"));
    return changeConfig("text", [&](config::Config& config) {
        config.announcementText = text;
        if (enabled.isBool()) config.features.announcementBanner = enabled.toBool();
    });
}

/// The wall's own rule (TrackerOverlay::mousePressEvent): only while the tracker is open, and the prayer that is chosen already changes nothing,
/// because choosing it again would send the count back to the first rakah.
RemoteServer::Reply RemoteServer::cmdTrackerSelectPrayer(const Command& c) {
    const std::optional<tracker::Prayer> prayer = tracker::parsePrayer(c.payload.value(QStringLiteral("prayer")).toString());
    if (!prayer) return refusal(ErrorCode::Internal);  // not reachable: the schema allows only the known names
    if (!deps_.state.tracker().isOpen()) return refusal(ErrorCode::TrackerClosed);
    if (deps_.state.tracker().snapshot().prayer == prayer) return Reply();
    return ofResult(deps_.state.trackerSelectPrayer(*prayer));
}

/// No free text: the name is empty or, letter for letter, one the operator put in the wall's list (README 4.1).
RemoteServer::Reply RemoteServer::cmdTrackerSetImam(const Command& c) {
    const QString name = c.payload.value(QStringLiteral("name")).toString();
    const config::Config& current = deps_.config.config();
    if (!name.isEmpty() && !current.imamList.contains(name)) return refusal(ErrorCode::NotFound);
    if (name == current.imamName) return Reply();
    return changeConfig("name", [&](config::Config& config) { config.imamName = name; });
}

RemoteServer::Reply RemoteServer::cmdHijriCorrection(const Command& c) {
    const QJsonObject month = c.payload.value(QStringLiteral("forMonth")).toObject();
    const int year = intOf(month, "year");
    const int number = intOf(month, "month");
    const std::optional<HijriMonth> current = deps_.wall.currentHijriMonth();
    if (!current) return refusal(ErrorCode::Busy);
    if (current->year != year || current->month != number) {
        ErrorExtras x;
        x.currentRev = deps_.state.topicRev(appstate::Topic::Dashboard);
        // The one day at a month's edge where the active correction shows the neighbouring month: the phone sends what it sees. Say why, and
        // that the wall's own settings can still change it (ruling 117).
        const std::optional<config::HijriCorrection>& active = deps_.config.config().hijriCorrection;
        const int sent = year * 12 + number, base = current->year * 12 + current->month;
        if (active && active->year == current->year && active->month == current->month && active->deltaDays != 0 && sent - base == (active->deltaDays > 0 ? 1 : -1))
            x.reason = ErrorReason::HijriMonthEdge;
        return refusal(ErrorCode::Conflict, x);
    }
    const int delta = intOf(c.payload, "delta");
    return changeConfig("delta", [&](config::Config& config) {
        if (delta == 0) config.hijriCorrection.reset();
        else config.hijriCorrection = config::HijriCorrection{year, number, delta};
    });
}

RemoteServer::Reply RemoteServer::cmdSearchCities(const Command& c) {
    const CityList list = cityListState(deps_.cities);
    if (list == CityList::Failed) return refusal(ErrorCode::Internal);
    if (list == CityList::Loading) {
        ErrorExtras x;
        x.retryAfterSec = kCityListRetrySec;
        return refusal(ErrorCode::Busy, x);
    }
    QJsonArray items;
    const QVector<City> found = deps_.cities.search(c.payload.value(QStringLiteral("query")).toString(), intOf(c.payload, "limit"));
    for (const City& city : found) items.append(cityJson(city));
    Reply r;
    r.type = "location.cities";
    r.payload.insert(QStringLiteral("items"), items);
    return r;
}

RemoteServer::Reply RemoteServer::farCheck(const Command& c, double lat, double lng) const {
    const config::Location& from = deps_.config.config().location;
    const double km = distanceKm(from.lat, from.lng, lat, lng);
    if (km > kFarKm && !c.payload.value(QStringLiteral("confirmFar")).toBool(false)) {
        ErrorExtras x;
        x.distanceKm = std::round(km * 10) / 10;
        return refusal(ErrorCode::ConfirmRequired, x);
    }
    return Reply();
}

std::function<void(config::Config&)> RemoteServer::locationEdit(double lat, double lng, const QString& name, const QString& zone) const {
    return [=](config::Config& config) {
        config.location.lat = lat;
        config.location.lng = lng;
        config.location.name = name;
        config.zone = zone;
        config.locationSource = QStringLiteral("phone");
        config.locationAccuracyMeters.reset();
        config.locationFixedAt.reset();
    };
}

QString RemoteServer::deviceName(const QString& deviceId) const {
    const QVector<security::DeviceInfo> devices = deps_.secrets.devices();
    for (const security::DeviceInfo& d : devices) {
        if (d.id == deviceId) return d.name;
    }
    return QString();
}

RemoteServer::Reply RemoteServer::moveLocation(const Command& c, double lat, double lng, const QString& name, const QString& zone, const char* field) {
    const Reply far = farCheck(c, lat, lng);
    if (!far.ok) return far;
    return changeConfig(field, locationEdit(lat, lng, name, zone));
}

RemoteServer::Reply RemoteServer::cmdSetCity(const Command& c) {
    const CityList list = cityListState(deps_.cities);
    if (list == CityList::Failed) return refusal(ErrorCode::Internal);
    if (list == CityList::Loading) {
        ErrorExtras x;
        x.retryAfterSec = kCityListRetrySec;
        return refusal(ErrorCode::Busy, x);
    }
    const std::optional<City> city = deps_.cities.byId(intOf(c.payload, "cityId"));
    if (!city) return refusal(ErrorCode::NotFound);
    return moveLocation(c, city->lat, city->lng, city->displayName(), city->zone, "cityId");
}

// Typed coordinates are never saved by the phone alone (phase 7 rulings 193, 200-202, README 4.4): after the 50 km question they wait for a key
// press at the wall, which shows the nearest named place and the day's five times. The reply says so; the result comes as location.decided.
RemoteServer::Reply RemoteServer::cmdSetCoords(const Command& c) {
    const double lat = c.payload.value(QStringLiteral("lat")).toDouble();
    const double lng = c.payload.value(QStringLiteral("lng")).toDouble();
    const CityList list = cityListState(deps_.cities);
    if (list == CityList::Failed) return refusal(ErrorCode::Internal);
    if (list == CityList::Loading) {
        ErrorExtras x;
        x.retryAfterSec = kCityListRetrySec;
        return refusal(ErrorCode::Busy, x);
    }
    // README 4.1: the time zone comes from the nearest bundled city, whatever its distance (open item 6 of the README).
    const std::optional<City> nearest = deps_.cities.nearest(lat, lng);
    if (!nearest) return refusal(ErrorCode::Internal);
    const Reply far = farCheck(c, lat, lng);
    if (!far.ok) return far;
    Reply r;
    const auto quiet = locationQuietUntil_.constFind(c.deviceId);
    if (quiet != locationQuietUntil_.constEnd() && now() < *quiet) {
        r.payload.insert(QStringLiteral("outcome"), QStringLiteral("suppressed"));
        return r;
    }
    locationQuietUntil_.remove(c.deviceId);
    QString name = c.payload.value(QStringLiteral("nameAr")).toString().trimmed();
    if (name.isEmpty() && distanceKm(lat, lng, nearest->lat, nearest->lng) <= kFarKm) name = nearest->displayName();
    // Any replacement, from this device or another, keeps the first proposal's 60 s (security review of ruling 202): no chain of re-sends,
    // by one phone or several taking turns, keeps a question on the wall; at that deadline the device holding it is quiet as after a decline.
    std::optional<qint64> keptSince;
    if (pendingLocation_) keptSince = pendingLocation_->receivedMs;
    else locationChain_.clear();
    locationChain_.insert(c.deviceId);
    if (pendingLocation_) endLocationProposal("replaced");
    PendingLocation p;
    p.id = nextLocationId_++;
    p.deviceId = c.deviceId;
    p.deviceName = deviceName(c.deviceId);
    p.lat = lat;
    p.lng = lng;
    p.name = name;
    p.zone = nearest->zone;
    p.receivedMs = keptSince.value_or(now());
    pendingLocation_ = p;
    locationProposalTimer_.start(static_cast<int>(qMax<qint64>(0, options_.limits.locationConfirmMs - (now() - p.receivedMs))));
    emit locationProposalChanged();
    r.payload.insert(QStringLiteral("outcome"), QStringLiteral("wall_confirm"));
    return r;
}

// --- time.sync (README 4.3): a proposal, never a change ---------------------------------------------------------------------------------------------

RemoteServer::Reply RemoteServer::cmdTimeSync(const Command& c) {
    if (timeProposalOver()) expireTimeProposal();
    // Any replacement, from this device or another, keeps the first proposal's 60 s, as for a location (ruling 728): no phone can hold the question on the
    // wall. A question that core/time no longer holds was answered in the settings: it is over, and what comes now is a first proposal.
    std::optional<qint64> keptSince;
    if (pendingTime_ && deps_.time.hasPendingProposal()) keptSince = pendingTime_->askedMs;
    const common::UtcMs phone{static_cast<std::int64_t>(c.payload.value(QStringLiteral("phoneUtcMs")).toDouble())};
    const time::TimeProposal proposal = deps_.time.proposeFromPhone(phone);
    const TimeSyncReply mapped = timeSyncReply(proposal.outcome);
    if (!mapped.synced) {
        if (proposal.outcome == time::ProposalOutcome::RejectedBeforeBuild) return refusal(ErrorCode::TimeTooEarly);
        ErrorExtras x;
        x.field = QStringLiteral("phoneUtcMs");
        return refusal(proposal.outcome == time::ProposalOutcome::RejectedOutOfRange ? ErrorCode::InvalidPayload : ErrorCode::Internal, x);
    }
    if (proposal.outcome == time::ProposalOutcome::NeedsConfirmation) {
        PendingTime p;
        p.id = proposal.id;
        p.deviceId = c.deviceId;
        p.deviceName = deviceName(c.deviceId);
        p.phoneUtc = phone;
        p.offsetMs = proposal.deltaMs;
        p.ackOnly = proposal.ackOnly;
        p.receivedMs = now();
        p.askedMs = keptSince.value_or(p.receivedMs);
        pendingTime_ = p;
        timeProposalTimer_.start(static_cast<int>(qMax<qint64>(0, options_.limits.timeConfirmMs - (p.receivedMs - p.askedMs)) + 1));   // fires after the inclusive end, so a confirmation at exactly 60 s still wins
        emit timeProposalChanged();
    }
    Reply r;
    r.type = "time.synced";
    r.payload.insert(QStringLiteral("offsetMs"), static_cast<qint64>(proposal.deltaMs));
    r.payload.insert(QStringLiteral("outcome"), QString::fromLatin1(mapped.value));
    return r;
}

// --- device.forget ----------------------------------------------------------------------------------------------------------------------------------

RemoteServer::Reply RemoteServer::cmdDeviceForget(const Command& c) {
    forgetting_ = c.deviceId;
    const common::Status removed = deps_.secrets.revokeDevice(c.deviceId);
    forgetting_.clear();
    if (!removed.ok()) {
        qCWarning(lcRemote).noquote().nospace() << "event=remote.forget result=failed code=" << QString::fromStdString(removed.error().code);
        return refusal(ErrorCode::Busy);  // the record could not be removed from the disk: still paired, try again
    }
    send(c.id, "ack", QJsonObject(), c.messageId);
    closeDevice(c.deviceId, "forgotten");
    Reply r;
    r.sent = true;
    return r;
}

}  // namespace mithnah::remote
