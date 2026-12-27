#include "integration/phone_remote.h"

#include <QNetworkInterface>
#include <QOperatingSystemVersion>
#include <QSet>

#include "integration/strings_ar.h"
#include "onboarding/hub.h"
#include "settings/hub.h"
#include "shell/error_presenter.h"
#include "shell/toast_host.h"

#ifdef Q_OS_WIN
#include <windows.h>

#include <shellapi.h>
#endif

namespace mithnah::integration {

namespace {

/// What this PC has, for pairing::hotspotCanWork. A system on which Qt cannot tell Wi-Fi from a cable reports no Wi-Fi: no hotspot is offered.
QVector<pairing::Adapter> localAdapters() {
    QVector<pairing::Adapter> out;
    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& i : interfaces) {
        const QNetworkInterface::InterfaceFlags flags = i.flags();
        if (flags.testFlag(QNetworkInterface::IsLoopBack)) continue;
        pairing::Adapter a;
        a.wifi = i.type() == QNetworkInterface::Wifi;
        a.up = flags.testFlag(QNetworkInterface::IsUp) && flags.testFlag(QNetworkInterface::IsRunning);
        const QList<QNetworkAddressEntry> entries = i.addressEntries();
        for (const QNetworkAddressEntry& e : entries)
            a.routableIpv4 = a.routableIpv4 || (e.ip().protocol() == QAbstractSocket::IPv4Protocol && !e.ip().isLoopback() && !e.ip().isLinkLocal());
        out << a;
    }
    return out;
}

}  // namespace

// --- pairing screen -----------------------------------------------------------------------------------------------------------------

PhonePairing::PhonePairing(remote::RemoteServer& server, QObject* parent) : PairingBackend(parent), server_(&server) {
    connect(&server, &remote::RemoteServer::pairingChanged, this, &PhonePairing::changed);
    connect(&server, &remote::RemoteServer::urlChanged, this, &PhonePairing::changed);
    connect(&server, &remote::RemoteServer::devicePaired, this, [this](const QString&, const QString& name) {
        lastPaired_ = name;
        emit changed();
    });
}

pairing::PairingState PhonePairing::state() const {
    using N = pairing::PairingState::Network;
    pairing::PairingState s;
    if (!server_ || !server_->listening()) return s;
    const remote::PairingView v = server_->pairing();
    s.open = v.open;
    s.code = v.code;
    s.attemptsLeft = v.attemptsLeft;
    s.codeBlockedForMs = v.codeBlockedForMs;
    s.lastPairedDevice = lastPaired_;
    const QStringList urls = server_->urls();   // only this PC's own address when there is no network
    if (urls.isEmpty() || urls.first().startsWith(QLatin1String("http://127."))) {
        s.network = N::Offline;
        s.hotspotPossible = pairing::hotspotCanWork(QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows10, localAdapters());
        return s;
    }
    // Windows gives its mobile hotspot this range
    s.network = urls.first().startsWith(QLatin1String("http://192.168.137.")) ? N::Hotspot : N::Lan;
    for (const QString& u : urls) s.addresses << u.left(u.size() - 1);
    s.pairingUrl = server_->pairingUrl();
    return s;
}

common::Status PhonePairing::open() {
    if (!server_ || !server_->listening()) return common::Status::failure("pairing.server_stopped", "the phone remote does not listen");
    lastPaired_.clear();
    if (!server_->openPairing()) return common::Status::failure("pairing.no_random", "no pairing secrets");
    return {};
}

void PhonePairing::close() {
    if (server_) server_->closePairing();
}

void PhonePairing::openHotspotSettings() {
#ifdef Q_OS_WIN
    // Windows 10 and later; older versions have no such page: nothing happens
    SHELLEXECUTEINFOW e = {};
    e.cbSize = sizeof e;
    e.fMask = SEE_MASK_FLAG_NO_UI;   // no "you need an app for this link" box over the wall on an old Windows
    e.lpFile = L"ms-settings:network-mobilehotspot";
    e.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&e);
#endif
}

// --- time panel -----------------------------------------------------------------------------------------------------------------------

PhoneTime::PhoneTime(remote::RemoteServer& server, time::TimeSource& time, std::function<void()> onApplied, QObject* parent)
    : TimeProposalBackend(parent), server_(&server), time_(time), onApplied_(std::move(onApplied)) {
    connect(&server, &remote::RemoteServer::timeProposalChanged, this, &PhoneTime::changed);
}

std::optional<settings::TimeProposalInfo> PhoneTime::current() const {
    const auto p = server_ ? server_->timeProposal() : std::nullopt;
    if (!p) return std::nullopt;
    settings::TimeProposalInfo i;
    i.id = p->id;
    i.deviceName = p->deviceName;
    i.offsetMs = p->offsetMs;
    i.ackOnly = p->ackOnly;
    i.expiresInMs = p->expiresInMs;
    i.proposedWall = time_.zone().wallAt(p->proposedUtc);
    i.currentWall = time_.read().wall;
    return i;
}

common::Status PhoneTime::confirm(std::uint64_t id) {
    if (!server_) return common::Status::failure("time.no_pending_proposal", "the phone remote has stopped");
    const common::Status s = server_->confirmTimeProposal(id);
    if (s.ok()) onApplied_();
    return s;
}

void PhoneTime::decline(std::uint64_t id) {
    if (server_) server_->declineTimeProposal(id);
}

// --- server ---------------------------------------------------------------------------------------------------------------------------

PhoneRemote::PhoneRemote(const Deps& deps, remote::RemoteOptions options, QObject* parent)
    : QObject(parent), d_(deps), controller_(deps.controller), reading_(deps.host->window.findChild<slideshow::ReadingSettings*>()), cities_(QString(deps.contentDir + QStringLiteral("/data/cities.json")), deps.host->logger),
      devices_(deps.host->secrets) {
    shell::FeatureHost& h = *d_.host;
    const remote::RemoteDeps rd{h.state, devices_, h.config, *d_.library, cities_, *d_.time, *this, security::systemRandom()};
    server_ = std::make_unique<remote::RemoteServer>(rd, std::move(options));
    pairing_ = new PhonePairing(*server_, this);
    time_ = new PhoneTime(*server_, *d_.time, [this] { if (controller_) controller_->tick(); }, this);
    // Plan 3 of 1.0.2: the city list is read in the background as soon as a phone is on its way (pairing opened, a phone paired, or an
    // already paired one at work), so it is ready by the time the operator reaches the location screen; before that a city command answers
    // Busy. A wall that no phone ever touches never reads it. The server has no signal for a resumed device (auth.resume), so its first
    // successful command stands in for it; preload() does nothing once started.
    connect(server_.get(), &remote::RemoteServer::pairingChanged, this, [this] {
        if (server_->pairing().open) cities_.preload();
    });
    connect(server_.get(), &remote::RemoteServer::devicePaired, this, [this] { cities_.preload(); });
    connect(server_.get(), &remote::RemoteServer::commandApplied, this, [this] { cities_.preload(); });
    // The dashboard's location.cityId is null until the list is read and the city's id after it (inputs() below). Push that change as soon as it
    // happens, once: left alone it would ride on whatever refresh comes next and reach the phones at a time nobody chose.
    cities_.setOnReady([this] {
        if (server_) server_->refreshDashboard();
    });
    connect(server_.get(), &remote::RemoteServer::deviceEvicted, this, [this](const QString&, const QString& name) { tellAboutEviction(name); });
    connect(server_.get(), &remote::RemoteServer::locationProposalChanged, this, &PhoneRemote::showLocationProposal);
    // Ruling 146: a phone driving the open slideshow or tracker (a lecture from the phone) is input for the idle close; no other phone
    // command is, so a phone never keeps a forgotten panel open on the wall. Only while that screen is the top one: noteActivity() counts
    // for every overlay, and a settings panel or PIN pad left open over the slideshow must still close.
    connect(server_.get(), &remote::RemoteServer::commandApplied, this, [this](const QString& type) {
        static const QSet<QString> kSlideshow = {QStringLiteral("slideshow.next"), QStringLiteral("slideshow.prev"), QStringLiteral("slideshow.first"),
                                                 QStringLiteral("slideshow.last"), QStringLiteral("slideshow.goto"), QStringLiteral("slideshow.blank"),
                                                 QStringLiteral("slideshow.font")};
        static const QSet<QString> kTracker = {QStringLiteral("tracker.next"), QStringLiteral("tracker.prev"), QStringLiteral("tracker.reset"),
                                               QStringLiteral("tracker.setRakahs"), QStringLiteral("tracker.selectPrayer"), QStringLiteral("tracker.setImam")};
        shell::OverlayManager& ov = d_.host->overlays();
        const shell::Overlay* top = ov.top();
        if (!top) return;
        const QString id = top->overlayId();
        if ((id == QLatin1String(shell::ids::kSlideshow) && kSlideshow.contains(type)) || (id == QLatin1String(shell::ids::kTracker) && kTracker.contains(type)))
            ov.noteActivity();
    });
    if (controller_) {
        // What the phone shows of the wall. Not the clock and the countdown: the phone runs its own from serverTimeUtcMs.
        connect(controller_, &wall::WallController::changed, this, [this](unsigned groups) {
            if (groups & (wall::kGroupMasthead | wall::kGroupDates | wall::kGroupNextBlock | wall::kGroupRow | wall::kGroupLook)) server_->refreshDashboard();
        });
    }
}

PhoneRemote::~PhoneRemote() { stop(); }

void PhoneRemote::start() {
    (void)server_->start();   // a failure is in the log, shows as "stopped" on the pairing screen and is tried again
    shell::MainWindow& w = d_.host->window;
    if (auto* hub = w.findChild<pairing::PairingHub*>()) hub->setBackend(pairing_);
    if (auto* hub = w.findChild<settings::SettingsHub*>()) {
        hub->setTimeProposalBackend(time_);
        hub->services.connectedDevices = [s = QPointer<remote::RemoteServer>(server_.get())] { return s ? s->connectedDevices() : QSet<QString>(); };
    }
}

void PhoneRemote::stop() { server_->stop(); }

bool PhoneRemote::inputs(DashboardInputs* in) const {
    if (!controller_) return false;
    in->config = &d_.host->config.config();
    in->data = &controller_->data();
    in->calendar = controller_->context().calendar;
    in->now = d_.time->read();
    in->zone = &d_.time->zone();
    in->cityId = cities_.cityAt(in->config->location.lat, in->config->location.lng);
    return true;
}

QJsonObject PhoneRemote::dashboard() const {
    DashboardInputs in;
    return inputs(&in) ? phoneDashboard(in) : QJsonObject();
}

std::optional<remote::HijriMonth> PhoneRemote::currentHijriMonth() const {
    DashboardInputs in;
    return inputs(&in) ? correctionMonth(in) : std::nullopt;
}

int PhoneRemote::fontPercent() const { return reading_ ? qRound(reading_->fontScale() * 100) : 100; }

void PhoneRemote::stepFont(int step) {
    if (reading_) reading_->step(step, true);
}

bool PhoneRemote::restarting() const { return d_.restarting && d_.restarting(); }

bool PhoneRemote::acceptsRemoteChanges() const { return !d_.host->overlays().isOpen(QString::fromLatin1(shell::ids::kOnboarding)); }

// Phase 7 rulings 193 and 200-202: coordinates from a phone are kept only by a key press at the wall. The card says the nearest named place
// (bundled cities and the build's profile places) and today's five times for the point; the focus starts on «لا» (ruling 166). The overlay is
// never idle-closed itself, and while it is open nothing under it is either (integration.cpp, the idle blocker); it ends with the server's 60 s.
void PhoneRemote::showLocationProposal() {
    shell::FeatureHost& h = *d_.host;
    const std::optional<remote::LocationProposalView> p = server_->locationProposal();
    if (!p) {
        if (confirm_) {
            confirm_->resolve();   // answered here (the signal handlers below), expired or gone: no declined() for it
            h.overlays().close(QString::fromLatin1(place_confirm::ids::kPlaceConfirm));
        }
        confirm_.clear();
        confirmId_ = 0;
        return;
    }
    if (confirm_ && confirmId_ == p->id) return;
    place_confirm::PointInput point;
    point.name = p->nameAr.isEmpty() ? strings::phoneLocationName() : p->nameAr;
    point.lat = p->lat;
    point.lng = p->lng;
    point.zone = p->zone;
    point.showNear = true;
    place_confirm::Sources sources;
    if (auto* hub = h.window.findChild<onboarding::OnboardingHub*>()) {
        sources.cities = hub->cityIndex();
        sources.regions = hub->regions();
    }
    const place_confirm::Card card = place_confirm::buildCard(point, sources, h.config.config(), h.clock.nowUtc(), h.timeTrust());
    confirmId_ = p->id;
    if (confirm_) {
        confirm_->setCard(card, place_confirm::DefaultFocus::No);   // a newer proposal replaced the one on screen
        return;
    }
    auto* overlay = new place_confirm::ConfirmOverlay(h, card, place_confirm::DefaultFocus::No);
    connect(overlay, &place_confirm::ConfirmOverlay::accepted, this, [this] {
        const common::Result<bool> kept = server_->confirmLocationProposal(confirmId_);
        if (!kept.ok()) {
            d_.host->errors().show(kept.error(), d_.host->config.config().supportContact);
        } else if (kept.value()) {
            shell::ToastSpec t;
            t.key = QStringLiteral("phone.location.saved");
            t.title = strings::phoneLocationSaved();
            t.durationMs = 5000;
            d_.host->toasts().post(t);
        }
    });
    connect(overlay, &place_confirm::ConfirmOverlay::declined, this, [this] { server_->declineLocationProposal(confirmId_); });
    confirm_ = overlay;
    // The manager owns the overlay from here and deletes it itself when it does not take it (refused, or another place-confirm is already
    // up): then nobody can answer at the wall, so the phone hears "failed" (busy) at once instead of waiting 60 s.
    if (h.overlays().open(overlay) != overlay) {
        confirm_.clear();
        const quint64 id = confirmId_;
        confirmId_ = 0;
        server_->failLocationProposal(id);
    }
}

void PhoneRemote::tellAboutEviction(const QString& deviceName) {
    shell::ToastSpec t;
    t.key = QStringLiteral("phone-evicted");
    t.title = strings::evictedTitle(deviceName);
    t.hint = strings::evictedHint();
    t.durationMs = 20000;
    d_.host->toasts().post(t);
}

}  // namespace mithnah::integration
