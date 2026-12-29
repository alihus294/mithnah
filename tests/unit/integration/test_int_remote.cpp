// The phone remote inside the composed application (7-INT commit 2), over real sockets: the real AppRuntime, Integration, stores and features;
// only the clock, the launcher and the network addresses are the test's. What the server itself does (floods, broken frames, limits) is
// tested in tests/integration/remote.
#include <QtTest>

#include <QDirIterator>
#include <QElapsedTimer>
#include <QSemaphore>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTemporaryDir>

#include "app_fixture.h"
#include "../update/update_test_support.h"
#include "update/staging.h"
#include "integration/install_info.h"
#include "integration/phone_dashboard.h"
#include "integration/read_only_file_ops.h"
#include "integration/strings_ar.h"
#include "pairing/pairing_overlay.h"
#include "config/region_profile.h"
#include "geo/nearest_place.h"
#include "place_confirm/confirm_overlay.h"
#include "phone_client.h"
#include "prayer/prayer_service.h"
#include "remote/server/address_watch.h"
#include "settings/click_guard.h"
#include "settings/hub.h"
#include "settings/settings_model.h"
#include "remote/server/protocol.h"
#include "wall/wall_data.h"
#include "wall/wall_strings.h"
#include "settings/settings_overlay.h"
#include "slideshow/reading_settings.h"
#include "slideshow/resumed_deck.h"
#include "shell/toast_host.h"
#include "shell/overlay_manager.h"
#include "text/arabic_digits.h"

using namespace mithnah;
using namespace mithnah::integration;
using namespace testutil;
using pairing::PairingState;

namespace {

constexpr int kWait = 20000;

PhoneRemote* phoneOf(App& a) {
    (void)QTest::qWaitFor([&] { return a.integration->phone() != nullptr; }, kWait);
    return a.integration->phone();
}
QString localUrl(App& a) { return QStringLiteral("http://127.0.0.1:%1/").arg(a.integration->phone()->server().port()); }
pairing::PairingHub* pairingHub(App& a) { return a.win().findChild<pairing::PairingHub*>(); }
settings::SettingsHub* settingsHub(App& a) { return a.win().findChild<settings::SettingsHub*>(); }

QString pair(App& a, Phone& phone, const QString& name = QStringLiteral("جوال الإمام"), QJsonObject* reply = nullptr) {
    auto* backend = pairingHub(a)->backend();
    if (!backend->state().open && !backend->open().ok()) return QStringLiteral("not open");
    if (!phone.connected()) return QStringLiteral("not connected");
    return phone.ask(QStringLiteral("auth.pair"), {{"method", "code"}, {"code", backend->state().code}, {"deviceName", name}}, reply);
}

/// The click guard of the cards that confirm a time (settings/click_guard.h) on a clock the test moves: the guard itself is never shortened or switched off, the
/// test lets the time pass. Restores the real clock when it goes out of scope.
struct GuardClock {
    std::int64_t now = 0;
    GuardClock() { settings::guard::setClock([this] { return now; }); }
    ~GuardClock() { settings::guard::setClock({}); }
    GuardClock(const GuardClock&) = delete;
    GuardClock& operator=(const GuardClock&) = delete;
};

/// A key at the wall, where the focus is.
void press(App& a, Qt::Key key) { QTest::keyClick(QApplication::focusWidget() ? QApplication::focusWidget() : &a.win(), key); }

/// Every file of a folder with its bytes.
QMap<QString, QByteArray> contents(const QString& dir) {
    QMap<QString, QByteArray> out;
    QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        out.insert(f.mid(dir.size()), readAll(f));
    }
    return out;
}

QJsonObject times(const QJsonObject& dashboard) { return dashboard.value(QStringLiteral("prayer")).toObject().value(QStringLiteral("times")).toObject(); }

/// The dashboard of this app at its clock's instant, without a socket.
QJsonObject dashboardNow(App& a) { return a.integration->phone()->server().dashboard(); }

place_confirm::ConfirmOverlay* placeConfirm(App& a) {
    return qobject_cast<place_confirm::ConfirmOverlay*>(a.win().overlays()->find(QString::fromLatin1(place_confirm::ids::kPlaceConfirm)));
}

QStringList schemaProblems(const QJsonObject& dashboard) {
    const QJsonObject message{{"v", 1}, {"type", "state.dashboard"}, {"id", "s1"}, {"payload", QJsonObject{{"epoch", "0123456789abcdef"}, {"rev", 1}, {"dashboard", dashboard}}}};
    const auto bad = remote::checkServerMessage(QJsonDocument(message).toJson(QJsonDocument::Compact));
    return bad ? QStringList{*bad} : QStringList();
}

}  // namespace

class TestIntRemote : public QObject {
    Q_OBJECT
    QTemporaryDir full_;

private slots:
    void initTestCase() {
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/data"), full_.path() + QStringLiteral("/data"));
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), full_.path() + QStringLiteral("/tz"));
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_INT_PACK), full_.filePath(QStringLiteral("content.pack"))));
    }

    // --- part 1: the server ---------------------------------------------------------------------------------------------------------

    void itStartsAfterTheFirstPaintAndTheLibrary() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(!a.integration->phone());
        bool atPaint = true, atLoad = true;
        connect(&a.win(), &shell::MainWindow::firstPaint, &a.win(), [&] { atPaint = a.integration->phone() != nullptr; });
        connect(library::LibraryService::find(&a.win()), &library::LibraryService::loaded, &a.win(), [&] { atLoad = a.integration->phone() != nullptr; });
        QVERIFY(phoneOf(a));
        QVERIFY(!atPaint);
        QVERIFY(!atLoad);
        QVERIFY(a.integration->phone()->server().listening());
        QVERIFY(!a.integration->phone()->cities().isLoaded());   // nobody asked for a city
    }

    void withoutAnyNetworkNothingIsShownAndNothingIsWritten() {
        QTemporaryDir data;
        App::Options o = App::defaults();
        o.runtime.installQtMessageHandler = true;   // qWarning of the server would land in the log file
        o.integration.remote.limits.addressPollMs = 20;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(phoneOf(a));
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, kWait);
        QTest::qWait(500);   // 25 looks for an address
        QVERIFY(!a.win().toasts()->isShowing());
        QCOMPARE(contents(data.path()).keys(), QStringList());
        const PairingState s = pairingHub(a)->backend()->state();
        QCOMPARE(s.network, PairingState::Network::Offline);
        QCOMPARE(s.addresses, QStringList());
        QCOMPARE(s.pairingUrl, QString());
    }

    void aTakenPortLeavesTheWallAloneAndIsTriedAgain() {
        QTcpServer other;
        QVERIFY(other.listen(QHostAddress::LocalHost));
        QTemporaryDir data;
        seedConfig(data.path());
        App::Options o = App::defaults();
        o.runtime.installQtMessageHandler = true;
        o.integration.remote.port = other.serverPort();
        o.integration.remote.limits.portAttempts = 1;
        o.integration.remote.limits.addressPollMs = 20;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(phoneOf(a));
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, kWait);
        QTest::qWait(500);
        QVERIFY(!a.win().toasts()->isShowing());
        auto* backend = pairingHub(a)->backend();
        QCOMPARE(backend->state().network, PairingState::Network::Stopped);
        QCOMPARE(QString::fromStdString(backend->open().error().code), QStringLiteral("pairing.server_stopped"));
        QCOMPARE(readAll(data.filePath(QStringLiteral("logs/mithnah.log"))).count("event=remote.listen result=failed"), 1);   // not one line every 8 s
        QSignalSpy changed(backend, &pairing::PairingBackend::changed);
        other.close();
        QTRY_COMPARE(backend->state().network, PairingState::Network::Offline);
        QVERIFY(changed.count() > 0);   // an open pairing screen follows
    }

    void aNewAddressShowsOnThePairingScreen() {
        const QVector<QHostAddress> here = remote::localPrivateAddresses();
        if (here.isEmpty()) QSKIP("this machine has no private address");
        QTemporaryDir data;
        seedConfig(data.path());
        auto found = std::make_shared<QVector<QHostAddress>>();
        App::Options o = App::defaults();
        o.integration.remote.addresses = [found] { return *found; };
        o.integration.remote.limits.addressPollMs = 20;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(phoneOf(a));
        auto* backend = pairingHub(a)->backend();
        QVERIFY(backend->open().ok());
        QCOMPARE(backend->state().network, PairingState::Network::Offline);
        *found = {here.first()};
        QTRY_COMPARE(backend->state().network, PairingState::Network::Lan);
        const PairingState s = backend->state();
        const QString address = QStringLiteral("http://%1:%2").arg(here.first().toString()).arg(a.integration->phone()->server().port());
        QCOMPARE(s.addresses, QStringList{address});
        QVERIFY(s.pairingUrl.startsWith(address + QStringLiteral("/#p=")));
        Phone phone(address + QLatin1Char('/'));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        found->clear();   // the cable is out
        QVERIFY(phone.waitClosed());
        QCOMPARE(backend->state().network, PairingState::Network::Offline);
        QTest::qWait(100);
        QVERIFY(!a.win().toasts()->isShowing());
    }

    void itGoesBeforeTheStoresWithAPhoneAndAQuestionOpen() {
        QTemporaryDir data;
        seedConfig(data.path());
        auto a = std::make_unique<App>(full_.path(), data.path());
        QVERIFY(phoneOf(*a));
        Phone phone(localUrl(*a));
        QCOMPARE(pair(*a, phone), QStringLiteral("auth.paired"));
        QCOMPARE(phone.ask(QStringLiteral("time.sync"), {{"phoneUtcMs", static_cast<qint64>(kNow + 600000)}}), QStringLiteral("time.synced"));
        QVERIFY(a->win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
        a.reset();   // ASan watches
        QVERIFY(phone.waitClosed());
    }

    void quittingTellsThePhones() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        a.win().quitNow(0);
        QVERIFY(phone.waitClosed());
        QCOMPARE(phone.last(QStringLiteral("session.closing")).value(QStringLiteral("reason")).toString(), QStringLiteral("server_shutdown"));
    }

    // --- what the phone is told ---------------------------------------------------------------------------------------------------------

    /// The phone's dashboard and the wall, computed from the same instant, name the same prayer, day, month, events and warnings.
    void thePhoneAndTheWallAgreeThroughTheYear_data() {
        QTest::addColumn<QString>("zone");
        QTest::addColumn<double>("lat");
        QTest::addColumn<double>("lng");
        QTest::addColumn<QString>("method");
        QTest::newRow("Najaf") << QStringLiteral("Asia/Baghdad") << 32.0256 << 44.3269 << QStringLiteral("Auto");
        QTest::newRow("London, summer time") << QStringLiteral("Europe/London") << 51.5074 << -0.1278 << QStringLiteral("Jafari");
        QTest::newRow("Tromso, days without a sunset") << QStringLiteral("Europe/Oslo") << 69.6492 << 18.9553 << QStringLiteral("MoonsightingCommittee");
    }
    void thePhoneAndTheWallAgreeThroughTheYear() {
        QFETCH(QString, zone);
        QFETCH(double, lat);
        QFETCH(double, lng);
        QFETCH(QString, method);
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        QVERIFY(a.rt->config().update([&](config::Config& c) {
            c.location.lat = lat;
            c.location.lng = lng;
            c.zone = zone;
            c.method = method;
            c.adjustmentsMinutes[0] = 2;
            c.maghribDelayMinutes = 3;
        }).ok());
        int ok = 0, unavailable = 0, nights = 0, withEvents = 0;
        for (int step = 0; step < 355 * 4; ++step) {   // a Hijri year, every six hours and a bit: each part of the day gets its turn
            a.clock.setUtc(common::UtcMs{kNow + step * (6 * 3600000LL + 97000)});
            a.wall().tick();
            const wall::WallComputation& w = a.wall().computation();
            const QJsonObject d = dashboardNow(a);
            {
                const QStringList bad = schemaProblems(d);
                QVERIFY2(bad.isEmpty(), qPrintable(bad.join(QLatin1Char(' ')) + QJsonDocument(d).toJson()));
            }
            const QJsonObject p = d.value(QStringLiteral("prayer")).toObject();
            const QString when = QStringLiteral("step %1 ").arg(step);
            if (p.value(QStringLiteral("status")) == QLatin1String("ok")) {
                ++ok;
                QVERIFY2(w.state.prayers == wall::PrayerAvailability::Available, qPrintable(when));
                const QJsonObject t = times(d);
                QCOMPARE(static_cast<std::int64_t>(t.value(QStringLiteral("fajr")).toObject().value(QStringLiteral("utcMs")).toDouble()), w.schedule.fajr->ms);
                QCOMPARE(static_cast<std::int64_t>(t.value(QStringLiteral("asr")).toObject().value(QStringLiteral("utcMs")).toDouble()), w.schedule.asr->ms);
                QCOMPARE(static_cast<std::int64_t>(t.value(QStringLiteral("maghrib")).toObject().value(QStringLiteral("utcMs")).toDouble()), w.maghribToday->ms);
                for (const wall::PrayerCell& cell : w.state.cells) {   // the wall writes 12-hour or 24-hour Arabic digits; the config here says 24
                    QCOMPARE(text::toArabicIndic(t.value(cell.key).toObject().value(QStringLiteral("local")).toString()), cell.time);
                }
                const QJsonValue next = p.value(QStringLiteral("next"));
                QCOMPARE(next.isObject(), w.state.hasNext);
                if (w.state.hasNext) QCOMPARE(static_cast<qint64>(next.toObject().value(QStringLiteral("utcMs")).toDouble()), w.state.nextAtMs);
            } else {
                ++unavailable;
                // the wall also shows a day whose midnight alone cannot be calculated; the protocol has no such half
                const bool onlyMidnight = w.state.prayers == wall::PrayerAvailability::Available && w.state.cells.last().time.contains(QLatin1Char('-'));
                QVERIFY2(w.state.prayers != wall::PrayerAvailability::Available || onlyMidnight, qPrintable(when));
            }
            const QJsonObject h = d.value(QStringLiteral("hijri")).toObject();
            QVERIFY2(w.state.hijri.contains(h.value(QStringLiteral("monthNameAr")).toString()), qPrintable(when));
            QVERIFY2(w.state.hijri.contains(text::toArabicIndic(QString::number(h.value(QStringLiteral("day")).toInt()))), qPrintable(when));
            const bool night = w.state.hijri.contains(QStringLiteral("ليلة"));
            QCOMPARE(h.value(QStringLiteral("nightOf")).toBool(), night);
            nights += night;
            const QJsonArray events = d.value(QStringLiteral("eventsToday")).toArray();
            QCOMPARE(!events.isEmpty(), w.state.hasEvent && w.state.event.today);
            withEvents += !events.isEmpty();
        }
        QVERIFY2(ok > (zone == QLatin1String("Europe/Oslo") ? 100 : 1400), qPrintable(QStringLiteral("ok %1 unavailable %2").arg(ok).arg(unavailable)));
        QCOMPARE(unavailable > 0, zone == QLatin1String("Europe/Oslo"));
        QVERIFY(nights > 200);
        QVERIFY(withEvents > 20);
    }

    void aDeadClockNeverBreaksTheProtocol() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        for (const std::int64_t t : {-3000000000000LL, 0LL, 315532800000LL, 946684799000LL, 1230768000000LL, 4102444800000LL, 9999999999999LL}) {
            a.clock.setUtc(common::UtcMs{t});
            a.wall().tick();
            QVERIFY2(schemaProblems(dashboardNow(a)).isEmpty(), qPrintable(QString::number(t) + schemaProblems(dashboardNow(a)).join(' ')));
        }
        QCOMPARE(dashboardNow(a).value(QStringLiteral("clockWarning")).toString(), QStringLiteral("none"));
        a.clock.setUtc(common::UtcMs{1230768000000LL});
        QCOMPARE(dashboardNow(a).value(QStringLiteral("clockWarning")).toString(), QStringLiteral("clock_behind"));
        a.clock.setUtc(common::UtcMs{kNow});
        a.clock.setOsOffsetSeconds(7200);
        // back before a time this PC has already shown AND a zone mismatch: the wrong date wins, on the wall and the phone (ruling 104)
        a.wall().tick();
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::ClockDoubt);
        QCOMPARE(dashboardNow(a).value(QStringLiteral("clockWarning")).toString(), QStringLiteral("clock_behind"));
    }

    void theWallsOwnChangesReachThePhone() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        QVERIFY(a.rt->config().update([](config::Config& c) { c.mosqueName = QStringLiteral("حسينية الزهراء"); }).ok());
        QTRY_COMPARE(phone.dashboard().value(QStringLiteral("mosque")).toObject().value(QStringLiteral("nameAr")).toString(), QStringLiteral("حسينية الزهراء"));
        // The city list is read in the background from the pairing on. When it is ready location.cityId changes from null to the city's id
        // (when the wall's point is a city) and that is pushed once, at that moment (PhoneRemote's onReady). Count the quiet minutes after it,
        // or a slow machine would finish the read inside them.
        QTRY_VERIFY_WITH_TIMEOUT(a.integration->phone()->cities().isLoaded(), 120000);
        const config::Location at = a.rt->config().config().location;
        const std::optional<int> city = a.integration->phone()->cities().cityAt(at.lat, at.lng);
        if (city) {
            QTRY_COMPARE(phone.dashboard().value(QStringLiteral("location")).toObject().value(QStringLiteral("cityId")).toInt(-1), *city);
        }
        QTest::qWait(200);
        const int before = phone.received(QStringLiteral("state.dashboard"));
        for (int i = 0; i < 5; ++i) {   // five quiet minutes: the phone counts by itself
            a.clock.advanceMs(60000);
            a.wall().tick();
        }
        QTest::qWait(100);
        QCOMPARE(phone.received(QStringLiteral("state.dashboard")), before);
        a.clock.advanceMs(9 * 3600000);   // past maghrib: another day, another next prayer
        a.wall().tick();
        QTRY_COMPARE(phone.received(QStringLiteral("state.dashboard")), before + 1);
        QVERIFY(phone.dashboard().value(QStringLiteral("hijri")).toObject().value(QStringLiteral("nightOf")).toBool());
        QCOMPARE(phone.schemaErrors, QStringList());
    }

    /// Plan 3 of 1.0.2: the city list is read after the phone is on its way, so the dashboard's location.cityId is null at first and becomes the
    /// city's id when the list is ready. Nothing else is done to the wall: the phone must get that on its own, and get it once.
    void theDashboardGainsItsCityWhenTheListIsReadAndIsPushedOnce() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        // The exact point of a row of content/data/cities.json (Najaf, id 98860: 32.02594, 44.34625, Asia/Baghdad), set before any phone is
        // on its way, so the test never depends on where the build region's default point is.
        constexpr int kNajaf = 98860;
        QVERIFY(a.rt->config().update([](config::Config& c) {
            c.location.lat = 32.02594;
            c.location.lng = 44.34625;
            c.zone = QStringLiteral("Asia/Baghdad");
        }).ok());
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        QTRY_VERIFY_WITH_TIMEOUT(a.integration->phone()->cities().isLoaded(), 120000);
        const config::Location at = a.rt->config().config().location;
        QCOMPARE(a.integration->phone()->cities().cityAt(at.lat, at.lng).value_or(0), kNajaf);
        const auto cityOnPhone = [&] { return phone.dashboard().value(QStringLiteral("location")).toObject().value(QStringLiteral("cityId")).toInt(-1); };
        QTRY_COMPARE(cityOnPhone(), kNajaf);   // no further config change, no tick: only the list becoming ready can have sent it
        const int pushes = phone.received(QStringLiteral("state.dashboard"));
        QTest::qWait(300);
        QCOMPARE(phone.received(QStringLiteral("state.dashboard")), pushes);   // once, not a stream
        QCOMPARE(phone.schemaErrors, QStringList());
    }

    void theHijriCorrectionIsForTheMonthThePhoneSees() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        // the last evening of a month, after maghrib: the wall already shows the first night of the next one
        int hours = 0;
        const auto hijriNow = [&] { return dashboardNow(a).value(QStringLiteral("hijri")).toObject(); };
        a.clock.setUtc(common::UtcMs{kNow + 8 * 3600000});   // 20:00
        while (!(hijriNow().value(QStringLiteral("day")).toInt() == 1 && hijriNow().value(QStringLiteral("nightOf")).toBool()) && hours < 24 * 40) {
            a.clock.advanceMs(24 * 3600000);
            hours += 24;
        }
        QVERIFY(hours < 24 * 40);
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        const QJsonObject seen = hijriNow();
        const QJsonObject month{{"year", seen.value(QStringLiteral("year"))}, {"month", seen.value(QStringLiteral("month"))}};
        QCOMPARE(seen.value(QStringLiteral("correction")).toInt(), 0);
        QCOMPARE(phone.ask(QStringLiteral("hijri.correction.set"), {{"delta", 1}, {"forMonth", month}}), QStringLiteral("ack"));
        QCOMPARE(hijriNow().value(QStringLiteral("correction")).toInt(), 1);
        QCOMPARE(hijriNow().value(QStringLiteral("day")).toInt(), 2);
        QCOMPARE(phone.ask(QStringLiteral("hijri.correction.set"), {{"delta", 1}, {"forMonth", QJsonObject{{"year", 1440}, {"month", 1}}}}), QStringLiteral("conflict"));
        a.clock.advanceMs(40LL * 24 * 3600000);   // another month: the old correction is no longer one
        QCOMPARE(hijriNow().value(QStringLiteral("correction")).toInt(), 0);
    }

    /// COH-R3: after maghrib on the last day of a Hijri month the settings and the phone correct the same month, the one the wall shows, and also
    /// when Windows' own date is days off and a confirmed correction puts it right.
    void theSettingsCorrectTheHijriMonthThePhoneSees() {
        for (const bool corrected : {false, true}) {
            QTemporaryDir data;
            seedConfig(data.path());
            App a(full_.path(), data.path());
            QVERIFY(phoneOf(a));
            const auto hijriNow = [&] { return dashboardNow(a).value(QStringLiteral("hijri")).toObject(); };
            a.clock.setUtc(common::UtcMs{kNow + 8 * 3600000});   // 20:00
            int days = 0;
            while (!(hijriNow().value(QStringLiteral("day")).toInt() == 1 && hijriNow().value(QStringLiteral("nightOf")).toBool()) && days < 40) {
                a.clock.advanceMs(24 * 3600000);
                ++days;
            }
            QVERIFY(days < 40);
            const QJsonObject seen = hijriNow();
            if (corrected) {   // Windows falls three days behind; the phone's time is confirmed at the wall
                const common::UtcMs right = a.clock.nowUtc();
                a.clock.setUtc(common::plusMs(right, -3LL * 24 * 3600000));
                time::TimeSource* source = a.integration->timeSource();
                QVERIFY(source->confirmProposal(source->proposeFromPhone(right).id).ok());
                QCOMPARE(hijriNow(), seen);
            }
            settings::ModelEnv env;
            env.config = &a.rt->config();
            env.secrets = &a.rt->secrets();
            env.clock = &a.rt->host().clock;
            env.osClock = &a.clock;
            env.hub = a.win().findChild<settings::SettingsHub*>();
            env.dataDir = data.path();
            env.timeSource = [&a] { return a.integration->timeSource(); };
            settings::SettingsModel model(env);
            model.unlock();   // past the PIN gate (no PIN is set)
            QVERIFY(model.setChoice(QStringLiteral("hijriCorrection"), QStringLiteral("later")).ok());
            const auto saved = a.rt->config().config().hijriCorrection;
            QVERIFY(saved.has_value());
            QCOMPARE(saved->year, seen.value(QStringLiteral("year")).toInt());
            QCOMPARE(saved->month, seen.value(QStringLiteral("month")).toInt());
            QCOMPARE(model.currentChoice(QStringLiteral("hijriCorrection")), QStringLiteral("later"));
            QCOMPARE(hijriNow().value(QStringLiteral("correction")).toInt(), 1);   // the phone sees it as this month's
            QCOMPARE(hijriNow().value(QStringLiteral("day")).toInt(), 2);
        }
    }

    /// Ruling 117: on the day an active correction shows the neighbouring month, the phone is told why in a fixed text, and the wall's own
    /// settings still change the correction.
    void theMonthEdgeTellsThePhoneWhyAndTheWallCanStillChangeIt() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        const auto hijriNow = [&] { return dashboardNow(a).value(QStringLiteral("hijri")).toObject(); };
        a.clock.setUtc(common::UtcMs{kNow + 2 * 3600000});   // 14:00, before maghrib
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        // the second day of a month: correct it +1, then walk to the day the correction shows the next month
        int days = 0;
        while (hijriNow().value(QStringLiteral("day")).toInt() != 2 && days < 40) { a.clock.advanceMs(24 * 3600000); ++days; }
        QVERIFY(days < 40);
        const QJsonObject base = hijriNow();
        const QJsonObject baseMonth{{"year", base.value(QStringLiteral("year"))}, {"month", base.value(QStringLiteral("month"))}};
        QCOMPARE(phone.ask(QStringLiteral("hijri.correction.set"), {{"delta", 1}, {"forMonth", baseMonth}}), QStringLiteral("ack"));
        days = 0;
        while (hijriNow().value(QStringLiteral("month")) == base.value(QStringLiteral("month")) && days < 40) { a.clock.advanceMs(24 * 3600000); ++days; }
        QVERIFY(days < 40);
        QVERIFY(a.rt->config().config().hijriCorrection.has_value());   // still the active one
        const QJsonObject seen = hijriNow();
        QCOMPARE(seen.value(QStringLiteral("day")).toInt(), 1);
        QJsonObject error;
        QCOMPARE(phone.ask(QStringLiteral("hijri.correction.set"), {{"delta", 0}, {"forMonth", QJsonObject{{"year", seen.value(QStringLiteral("year"))}, {"month", seen.value(QStringLiteral("month"))}}}}, &error),
                 QStringLiteral("conflict"));
        QCOMPARE(error.value(QStringLiteral("reason")).toString(), QStringLiteral("hijri_month_edge"));
        QCOMPARE(error.value(QStringLiteral("messageAr")).toString(), remote::messageAr(remote::ErrorReason::HijriMonthEdge));
        QVERIFY(error.value(QStringLiteral("messageAr")).toString() != remote::messageAr(remote::ErrorCode::Conflict));
        // an ordinary stale month gets the ordinary text
        QTest::qWait(2100);   // the settings rate of one phone (2 at once, then 1 a second)
        QJsonObject plain;
        QCOMPARE(phone.ask(QStringLiteral("hijri.correction.set"), {{"delta", 1}, {"forMonth", QJsonObject{{"year", 1440}, {"month", 1}}}}, &plain), QStringLiteral("conflict"));
        QVERIFY(!plain.contains(QStringLiteral("reason")));
        // the wall's settings take it away
        settings::ModelEnv env;
        env.config = &a.rt->config();
        env.secrets = &a.rt->secrets();
        env.clock = &a.rt->host().clock;
        env.osClock = &a.clock;
        env.hub = a.win().findChild<settings::SettingsHub*>();
        env.dataDir = data.path();
        settings::SettingsModel model(env);
        model.unlock();   // past the PIN gate (no PIN is set)
        QVERIFY(model.setChoice(QStringLiteral("hijriCorrection"), QStringLiteral("none")).ok());
        QVERIFY(!a.rt->config().config().hijriCorrection.has_value());
    }

    /// Ruling 104: the phone's clockWarning has the wall's order, from the same function.
    void thePhoneOrdersTheClockWarningsAsTheWallDoes() {
        config::Config c = config::defaultConfig();
        c.method = QStringLiteral("Auto");
        const wall::WallData noData;
        namespace T = mithnah::time;
        const auto warning = [&](unsigned bits) {
            DashboardInputs in;
            in.config = &c;
            in.data = &noData;
            in.now.warnings = bits;
            return phoneDashboard(in).value(QStringLiteral("clockWarning")).toString();
        };
        QCOMPARE(warning(T::kTimeWarningNone), QStringLiteral("none"));
        QCOMPARE(warning(T::kTimeWarningOsOffsetDisagrees), QStringLiteral("tz_mismatch"));
        for (unsigned bits : {unsigned(T::kTimeWarningBeforeBuild), unsigned(T::kTimeWarningBeforeLastSeen),
                              unsigned(T::kTimeWarningCorrectionUnconfirmed | T::kTimeWarningBeforeLastSeen), unsigned(T::kTimeWarningCorrectionUnconfirmed)}) {
            QCOMPARE(warning(bits), QStringLiteral("clock_behind"));
            QCOMPARE(warning(bits | T::kTimeWarningOsOffsetDisagrees), QStringLiteral("clock_behind"));   // the zone never hides a wrong date
        }
    }

    /// Ruling 854 D7 (item 70, ruling 695): the dashboard says whether the wall counts down, from the wall's own countsDown(), and why the times are
    /// unavailable. v stays 1; the page falls back on clockWarning for a wall that sends neither (1.0.3).
    void theDashboardSaysWhetherTheWallCountsDownAndWhyNoTimes() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        const auto check = [&](bool countdown, const char* warning) {
            a.wall().tick();
            const QJsonObject d = dashboardNow(a);
            QVERIFY2(schemaProblems(d).isEmpty(), qPrintable(schemaProblems(d).join(' ')));
            QVERIFY(d.value(QStringLiteral("countdown")).isBool());
            QCOMPARE(d.value(QStringLiteral("countdown")).toBool(), countdown);
            QCOMPARE(d.value(QStringLiteral("clockWarning")).toString(), QLatin1String(warning));
            QCOMPARE(a.wall().state().countdown != wall::strings::timeUnconfirmed(), countdown);   // the phone and the wall say the same
        };
        check(true, "none");
        QVERIFY(!dashboardNow(a).value(QStringLiteral("prayer")).toObject().contains(QStringLiteral("reason")));
        a.clock.setOsOffsetSeconds(a.clock.read().osOffsetSeconds + 3600);   // Windows' zone is not the mosque's
        check(false, "tz_mismatch");                                          // a plain wall: off by the zone's difference
        time::TimeSource* source = a.integration->timeSource();
        QVERIFY(source->confirmProposal(source->proposeFromPhone(common::UtcMs{kNow + 25 * 60000}).id).ok());
        check(true, "tz_mismatch");                                           // a phone's time: right whatever the zone (item 70)
        // the same function without the app, every trust: Unset says clock_unset whatever the data; no data ("Auto" without the region table) no_data
        config::Config c = config::defaultConfig();
        c.method = QStringLiteral("Auto");
        const wall::WallData noData;
        namespace T = mithnah::time;
        const auto dash = [&](unsigned bits, bool tied) {
            DashboardInputs in;
            in.config = &c;
            in.data = &noData;
            in.now.warnings = bits;
            in.now.tied = tied;
            return phoneDashboard(in);
        };
        QCOMPARE(dash(T::kTimeWarningNone, false).value(QStringLiteral("countdown")).toBool(), true);
        QCOMPARE(dash(T::kTimeWarningOsOffsetDisagrees, false).value(QStringLiteral("countdown")).toBool(), false);
        QCOMPARE(dash(T::kTimeWarningOsOffsetDisagrees, true).value(QStringLiteral("countdown")).toBool(), true);
        QCOMPARE(dash(T::kTimeWarningCorrectionUnconfirmed, true).value(QStringLiteral("countdown")).toBool(), false);
        const QJsonObject unset = dash(T::kTimeWarningBeforeBuild, true);
        QCOMPARE(unset.value(QStringLiteral("countdown")).toBool(true), false);
        QCOMPARE(unset.value(QStringLiteral("prayer")).toObject().value(QStringLiteral("reason")).toString(), QStringLiteral("clock_unset"));
        const QJsonObject none = dash(T::kTimeWarningNone, false).value(QStringLiteral("prayer")).toObject();
        QCOMPARE(none.value(QStringLiteral("status")).toString(), QStringLiteral("unavailable"));
        QCOMPARE(none.value(QStringLiteral("reason")).toString(), QStringLiteral("no_data"));
    }

    /// The same field for a place where the sun does not rise in December (the polar guard): not_here, and the wall says the same thing.
    void aPlaceWithoutPrayerTimesSaysNotHere() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        QVERIFY(a.rt->config().update([](config::Config& c) {
            c.location.lat = 78.22;   // Longyearbyen: polar night from late October to mid February (kNow is 12 December)
            c.location.lng = 15.65;
            c.zone = QStringLiteral("Europe/Oslo");                 // as the Tromso row of thePhoneAndTheWallAgreeThroughTheYear
            c.method = QStringLiteral("MoonsightingCommittee");
        }).ok());
        a.wall().tick();
        QVERIFY(a.wall().state().prayers == wall::PrayerAvailability::UnavailableHere);
        const QJsonObject d = dashboardNow(a);
        QVERIFY2(schemaProblems(d).isEmpty(), qPrintable(schemaProblems(d).join(' ')));
        QCOMPARE(d.value(QStringLiteral("prayer")).toObject().value(QStringLiteral("reason")).toString(), QStringLiteral("not_here"));
    }

    /// Ruling 624: while the clock is not set the phone gets no prayer times, as the wall shows none. In Doubt, and with another zone, it keeps them.
    void thePhoneGetsNoPrayerTimesWhileTheClockIsUnset() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        const auto prayer = [&] { return dashboardNow(a).value(QStringLiteral("prayer")).toObject(); };
        QCOMPARE(prayer().value(QStringLiteral("status")).toString(), QStringLiteral("ok"));
        a.clock.setUtc(common::UtcMs{kNow - 3 * 86400000LL});   // before a time already shown: Doubt
        QCOMPARE(dashboardNow(a).value(QStringLiteral("clockWarning")).toString(), QStringLiteral("clock_behind"));
        QCOMPARE(prayer().value(QStringLiteral("status")).toString(), QStringLiteral("ok"));
        a.clock.setUtc(common::UtcMs{1230768000000LL});         // 2009: Unset
        a.wall().tick();
        QVERIFY(a.wall().state().prayers == wall::PrayerAvailability::ClockUnset);
        const QJsonObject unset = prayer();
        QCOMPARE(unset.value(QStringLiteral("status")).toString(), QStringLiteral("unavailable"));
        QVERIFY(!unset.contains(QStringLiteral("times")));
        QVERIFY(unset.value(QStringLiteral("next")).isNull());
        QVERIFY2(schemaProblems(dashboardNow(a)).isEmpty(), qPrintable(schemaProblems(dashboardNow(a)).join(' ')));
        // ruling 681: no occasion from that date either, today's or a coming one. First a day of 2009 that has both.
        DashboardInputs in;
        in.config = &a.rt->config().config();
        in.data = &a.wall().data();
        in.calendar = a.wall().context().calendar;
        in.zone = &a.integration->timeSource()->zone();
        const auto list = [](const QJsonObject& d, const char* key) { return d.value(QLatin1String(key)).toArray(); };
        bool both = false;
        for (int day = 0; day < 370 && !both; ++day) {
            a.clock.setUtc(common::UtcMs{1230768000000LL + day * 86400000LL});
            in.now = a.integration->timeSource()->read();
            QVERIFY(time::trustOf(in.now.warnings) == time::TimeTrust::Unset);
            time::TimeReading trusted = in.now;
            trusted.warnings = 0;
            DashboardInputs t = in;
            t.now = trusted;
            const QJsonObject sure = phoneDashboard(t);
            both = !list(sure, "eventsToday").isEmpty() && !list(sure, "upcoming").isEmpty();
        }
        QVERIFY(both);
        const QJsonObject d = dashboardNow(a);
        QVERIFY(d.value(QStringLiteral("eventsToday")).isArray() && list(d, "eventsToday").isEmpty());
        QVERIFY(d.value(QStringLiteral("upcoming")).isArray() && list(d, "upcoming").isEmpty());
        QVERIFY(d.value(QStringLiteral("hijri")).isObject());   // the schema requires it; the page hides it
        QVERIFY2(schemaProblems(d).isEmpty(), qPrintable(schemaProblems(d).join(' ')));
        in.now.warnings = time::kTimeWarningBeforeLastSeen;     // Doubt keeps both
        QVERIFY(!list(phoneDashboard(in), "eventsToday").isEmpty() && !list(phoneDashboard(in), "upcoming").isEmpty());
    }

    /// «نعم» in the settings' time tab shows on the wall at once, as a phone's confirmed time does: not at the next minute.
    void yesInTheSettingsReachesTheWallAtOnce() {
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("time.json")), "ruined");   // Doubt
        App a(full_.path(), data.path());
        QCOMPARE(a.wall().state().countdown, wall::strings::timeUnconfirmed());
        settings::ModelEnv env;
        env.config = &a.rt->config();
        env.secrets = &a.rt->secrets();
        env.clock = &a.rt->host().clock;
        env.osClock = &a.clock;
        env.hub = settingsHub(a);
        env.dataDir = data.path();
        env.timeSource = [&a] { return a.integration->timeSource(); };
        settings::SettingsModel model(env);
        model.unlock();   // past the PIN gate (no PIN is set)
        QVERIFY(model.acknowledgeClock().ok());
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::None);   // no tick of the test's own
        QVERIFY(a.wall().state().countdown != wall::strings::timeUnconfirmed());
    }

    /// UX-C11 (rulings 414 Q4b, 442): the phone's dashboard carries the wall's support contact (settings, «النسخ والدعم»), trimmed and cut as the
    /// wire cuts text, the empty string when none is set; the cases are remote/protocol/vectors.json, which the page and the mock read too.
    void theDashboardCarriesTheSupportContact() {
        const QJsonArray cases = QJsonDocument::fromJson(readAll(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/vectors.json"))).object()
                                     .value(QStringLiteral("supportContact")).toObject().value(QStringLiteral("dashboard")).toArray();
        QVERIFY(cases.size() >= 4);
        const wall::WallData noData;
        for (const QJsonValue& value : cases) {
            const QJsonObject v = value.toObject();
            const auto text = [](const QJsonValue& x) {
                if (x.isString()) return x.toString();
                QString out;
                for (const QJsonValue& part : x.toObject().value(QStringLiteral("parts")).toArray()) out += part.toArray().at(0).toString().repeated(part.toArray().at(1).toInt());
                return out;
            };
            config::Config c = config::defaultConfig();
            c.supportContact = v.contains(QStringLiteral("parts")) ? text(QJsonObject{{"parts", v.value(QStringLiteral("parts"))}}) : v.value(QStringLiteral("config")).toString();
            DashboardInputs in;
            in.config = &c;
            in.data = &noData;
            const QJsonObject d = phoneDashboard(in);
            QVERIFY2(d.contains(QStringLiteral("supportContact")), qPrintable(v.value(QStringLiteral("name")).toString()));
            QCOMPARE(d.value(QStringLiteral("supportContact")).toString(), text(v.value(QStringLiteral("dashboard"))));
        }
    }

    /// Ruling 112 (decision 3): the four removed toggles are nowhere in what the phone gets or in the page's settings.
    void theRemovedTogglesAreNotOnThePhone() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        const QByteArray dashboard = QJsonDocument(dashboardNow(a)).toJson();
        QByteArray page;
        for (const char* f : {"index.html", "app.js", "core.js"}) page += readAll(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/web/") + QLatin1String(f));
        const int settings = page.indexOf("id=\"set-mosque\"");
        QVERIFY(settings > 0);   // the page's settings section is where it was looked for
        for (const char* key : {"autoLaunch", "kioskLock", "qiblaDisplay", "ramadanCountdown"}) {
            QVERIFY2(!dashboard.contains(key), key);
            QVERIFY2(!page.contains(key), key);
        }
        // and nothing the phone can send names them: no message type and no settings command for a feature switch
        const QByteArray schema = readAll(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/remote-protocol.schema.json"));
        for (const char* key : {"autoLaunch", "kioskLock", "qiblaDisplay", "ramadanCountdown"}) QVERIFY2(!schema.contains(key), key);
    }

    // --- part 2: pairing, devices ------------------------------------------------------------------------------------------------------

    void thePairingScreenPairsAndTheListRevokes() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        QVERIFY(!pairingHub(a)->backend()->state().open);
        QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kPairing)));
        auto* screen = a.win().findChild<pairing::PairingOverlay*>();
        QVERIFY(screen->state().open);
        const QString code = screen->state().code;
        QCOMPARE(code.size(), 6);
        QCOMPARE(screen->state().attemptsLeft, 5);
        {
            Phone wrong(localUrl(a));
            QVERIFY(wrong.connected());
            QCOMPARE(wrong.ask(QStringLiteral("auth.pair"), {{"method", "code"}, {"code", code == QLatin1String("000000") ? "000001" : "000000"}, {"deviceName", "x1"}}), QStringLiteral("auth_failed"));
            QCOMPARE(screen->state().attemptsLeft, 4);
        }
        Phone phone(localUrl(a));
        QJsonObject paired;
        QCOMPARE(pair(a, phone, QStringLiteral("جوال الإمام"), &paired), QStringLiteral("auth.paired"));
        QTRY_COMPARE(screen->state().lastPairedDevice, QStringLiteral("جوال الإمام"));
        QVERIFY(screen->state().code != code);
        const QString id = paired.value(QStringLiteral("deviceId")).toString();
        QCOMPARE(settingsHub(a)->services.connectedDevices(), QSet<QString>{id});
        a.win().overlays()->closeTop();
        QVERIFY(!pairingHub(a)->backend()->state().open);   // the screen is the only place that keeps pairing open
        QVERIFY(a.rt->secrets().revokeDevice(id).ok());     // what the settings list does
        QVERIFY(phone.waitClosed());
        QCOMPARE(phone.last(QStringLiteral("session.closing")).value(QStringLiteral("reason")).toString(), QStringLiteral("revoked"));
        QCOMPARE(settingsHub(a)->services.connectedDevices(), QSet<QString>());
        Phone again(localUrl(a));
        QVERIFY(again.connected());
        QCOMPARE(again.ask(QStringLiteral("auth.resume"), {{"deviceToken", paired.value(QStringLiteral("deviceToken"))}}), QStringLiteral("auth_failed"));
    }

    void theNinthPhoneReplacesTheLeastRecentlyUsedAndTheWallSaysSo() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        for (int i = 1; i <= 8; ++i) {
            Phone phone(localUrl(a));
            QCOMPARE(pair(a, phone, QStringLiteral("جوال %1").arg(i)), QStringLiteral("auth.paired"));
            a.clock.advanceMs(60000);
        }
        QTRY_COMPARE(settingsHub(a)->services.connectedDevices(), QSet<QString>());
        QVERIFY(!a.win().toasts()->isShowing());
        Phone ninth(localUrl(a));
        QCOMPARE(pair(a, ninth, QStringLiteral("التاسع")), QStringLiteral("auth.paired"));
        QCOMPARE(a.rt->secrets().devices().size(), 8);
        for (const security::DeviceInfo& d : a.rt->secrets().devices()) QVERIFY(d.name != QStringLiteral("جوال 1"));
        QTRY_VERIFY(a.win().toasts()->isShowing());
        QCOMPARE(a.win().toasts()->current()->title, strings::evictedTitle(QStringLiteral("جوال 1")));
        QCOMPARE(a.win().toasts()->current()->hint, strings::evictedHint());
        if (qEnvironmentVariableIsSet("MITHNAH_SHOT_DIR")) a.win().grab().save(qEnvironmentVariable("MITHNAH_SHOT_DIR") + QStringLiteral("/evicted.png"));
    }

    /// Ruling 120: only a recorded firewall rule lets the server listen; otherwise nothing listens (no Windows prompt) and the pairing screen
    /// explains it. A missing record is "no rule", except under --test-hooks (ruling 128).
    void withoutTheFirewallRuleNothingListens_data() {
        QTest::addColumn<QByteArray>("ini");
        QTest::addColumn<bool>("testHooks");
        QTest::addColumn<bool>("listens");
        QTest::newRow("ok") << QByteArray("[install]\r\nversion=1.0.0\r\nfirewall=ok\r\n") << false << true;
        QTest::newRow("no file") << QByteArray() << false << false;
        QTest::newRow("no file, test hooks") << QByteArray() << true << true;
        QTest::newRow("declined") << QByteArray("[install]\r\nversion=1.0.0\r\nfirewall=declined\r\nfirewall_show_exit=1\r\n") << false << false;
        QTest::newRow("declined, test hooks") << QByteArray("[install]\r\nfirewall=declined\r\n") << true << false;
        QTest::newRow("unconfirmed") << QByteArray("[install]\r\nfirewall=unconfirmed\r\n") << false << false;
        QTest::newRow("skipped") << QByteArray("[install]\r\nfirewall=skipped") << false << false;
        QTest::newRow("another section") << QByteArray("[other]\r\nfirewall=ok\r\n") << false << false;
        QTest::newRow("another word") << QByteArray("[install]\r\nfirewall=maybe\r\n") << false << false;
    }
    void withoutTheFirewallRuleNothingListens() {
        QFETCH(QByteArray, ini);
        QFETCH(bool, testHooks);
        QFETCH(bool, listens);
        QTemporaryDir data, install;
        seedConfig(data.path());
        const QString file = install.filePath(QStringLiteral("install-info.ini"));
        if (!ini.isEmpty()) writeAll(file, ini);
        App::Options o = App::defaults();
        o.integration.installInfo = file;
        o.integration.testHooks = testHooks;
        o.integration.remote.port = 3100;   // the real ports, to see that none is taken
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTest::qWait(200);
        using S = pairing::FirewallStatus;
        QCOMPARE(int(pairingHub(a)->firewallStatus()), int(listens ? S::Allowed : S::Missing));
        QCOMPARE(a.integration->phone() != nullptr, listens);
        if (!listens) {
            for (quint16 port = 3100; port <= 3109; ++port) {
                QTcpServer probe;
                QVERIFY2(probe.listen(QHostAddress::Any, port), qPrintable(QString::number(port)));   // nobody listens there
            }
        }
    }
    /// The button of the Missing screen: the elevated step runs off the UI thread; on success the server starts first, then the screen opens.
    void theFirewallButtonMakesTheRuleAndStartsTheServer_data() {
        QTest::addColumn<bool>("allowed");
        QTest::newRow("the operator says yes") << true;
        QTest::newRow("the operator declines") << false;
    }
    void theFirewallButtonMakesTheRuleAndStartsTheServer() {
        QFETCH(bool, allowed);
        QTemporaryDir data, install;
        seedConfig(data.path());
        const QString file = install.filePath(QStringLiteral("install-info.ini"));
        writeAll(file, "[install]\r\nversion=1.0.0\r\nfirewall=declined\r\nfirewall_rule_count=0\r\n");
        App::Options o = App::defaults();
        o.integration.installInfo = file;
        std::atomic<int> asked{0};
        o.integration.addFirewallRule = [&asked, allowed] { ++asked; return allowed; };
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTest::qWait(100);
        auto* hub = pairingHub(a);
        QCOMPARE(hub->firewallStatus(), pairing::FirewallStatus::Missing);
        QVERIFY(!a.integration->phone());
        bool serverFirst = false;
        connect(hub, &pairing::PairingHub::firewallChanged, hub, [&] { if (hub->firewallStatus() == pairing::FirewallStatus::Ok) serverFirst = a.integration->phone() != nullptr; });
        hub->requestFirewallRule();
        QTRY_VERIFY(hub->firewallStatus() != pairing::FirewallStatus::Asking);
        QCOMPARE(asked.load(), 1);
        if (allowed) {
            QCOMPARE(hub->firewallStatus(), pairing::FirewallStatus::Ok);
            QVERIFY(serverFirst);
            QVERIFY(a.integration->phone());
            const QByteArray ini = readAll(file);
            QVERIFY(ini.contains("firewall=ok"));
            QVERIFY(!ini.contains("firewall=declined"));
            QVERIFY(ini.contains("version=1.0.0") && ini.contains("firewall_rule_count=0"));   // the installer's other lines stay
        } else {
            QCOMPARE(hub->firewallStatus(), pairing::FirewallStatus::Missing);
            QVERIFY(!a.integration->phone());
            QVERIFY(readAll(file).contains("firewall=declined"));
        }
    }

    /// Ruling 144: quitting while the consent prompt waits does not wait for it (the worker is not joined) and nothing crashes when it
    /// answers after the app is gone.
    void quittingDuringThePromptDoesNotWait() {
        QTemporaryDir data, install;
        seedConfig(data.path());
        const QString file = install.filePath(QStringLiteral("install-info.ini"));
        writeAll(file, "[install]\r\nfirewall=declined\r\n");
        auto release = std::make_shared<QSemaphore>(0);
        auto started = std::make_shared<QSemaphore>(0);
        App::Options o = App::defaults();
        o.integration.installInfo = file;
        o.integration.addFirewallRule = [release, started] {
            started->release();
            release->tryAcquire(1, 60000);   // the operator has not answered yet
            return true;
        };
        auto a = std::make_unique<App>(full_.path(), data.path(), std::move(o));
        QVERIFY(a->settled());
        QTRY_COMPARE(pairingHub(*a)->firewallStatus(), pairing::FirewallStatus::Missing);
        pairingHub(*a)->requestFirewallRule();
        QTRY_VERIFY(pairingHub(*a)->firewallStatus() == pairing::FirewallStatus::Asking);
        QVERIFY(started->tryAcquire(1, 5000));
        QElapsedTimer t;
        t.start();
        a.reset();   // the runtime and the integration go, as at the end of main()
        QVERIFY2(t.elapsed() < 2000, qPrintable(QString::number(t.elapsed())));
        release->release();   // the prompt is answered after the app is gone
        QTest::qWait(300);    // its answer has nobody to go to
        QVERIFY(readAll(file).contains("firewall=declined"));
    }
    /// Ruling 146: while the Windows consent prompt runs, nothing at the wall closes for lack of input; after the answer the panels' idle
    /// time runs again.
    void noIdleCloseDuringTheConsentPrompt() {
        QTemporaryDir data, install;
        seedConfig(data.path());
        const QString file = install.filePath(QStringLiteral("install-info.ini"));
        writeAll(file, "[install]\r\nfirewall=declined\r\n");
        auto release = std::make_shared<QSemaphore>(0);
        App::Options o = App::defaults();
        o.integration.installInfo = file;
        o.integration.firewallRulePresent = [] { return false; };
        o.integration.addFirewallRule = [release] { return release->tryAcquire(1, 60000); };
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        QTRY_COMPARE(pairingHub(a)->firewallStatus(), pairing::FirewallStatus::Missing);
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kSettings)));
        pairingHub(a)->requestFirewallRule();
        QTRY_VERIFY(pairingHub(a)->firewallStatus() == pairing::FirewallStatus::Asking);
        for (int i = 0; i < 3; ++i) {
            *clock += ov.idlePolicy().panelMs + ov.idlePolicy().retryMs;
            ov.idleCheck();
            QVERIFY(ov.isOpen(QString::fromLatin1(shell::ids::kSettings)));
        }
        release->release();   // the operator answered yes
        QTRY_COMPARE(pairingHub(a)->firewallStatus(), pairing::FirewallStatus::Ok);
        *clock += ov.idlePolicy().panelMs + ov.idlePolicy().retryMs;
        ov.idleCheck();
        QTRY_COMPARE(ov.count(), 0);
    }
    /// Ruling 144: the next start asks the real rule state before trusting a record that does not say ok.
    void aRuleMadeInAnEarlierRunIsFoundAtTheStart() {
        QTemporaryDir data, install;
        seedConfig(data.path());
        const QString file = install.filePath(QStringLiteral("install-info.ini"));
        writeAll(file, "[install]\r\nversion=1.0.0\r\nfirewall=declined\r\n");
        App::Options o = App::defaults();
        o.integration.installInfo = file;
        o.integration.firewallRulePresent = [] { return true; };
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_COMPARE(pairingHub(a)->firewallStatus(), pairing::FirewallStatus::Ok);
        QVERIFY(a.integration->phone());
        QVERIFY(readAll(file).contains("firewall=ok") && readAll(file).contains("version=1.0.0"));
    }

    /// 1.0.14: an old version running in place from app.old\ does not trust the record of app\ (nothing listens, or Windows would show its prompt
    /// over the wall, ruling 120), offers its button, and never writes "ok" for app\ after its own rule was made.
    void theOldTreeInPlaceLooksForItsOwnRule() {
        for (const bool old : {true, false}) {
            QTemporaryDir data, install;
            seedConfig(data.path());
            const QString file = install.filePath(QStringLiteral("install-info.ini"));
            writeAll(file, old ? "[install]\r\nfirewall=ok\r\n" : "[install]\r\nfirewall=declined\r\n");
            App::Options o = App::defaults();
            o.integration.installInfo = file;
            o.integration.program = install.filePath(old ? QStringLiteral("app.old/mithnah.exe") : QStringLiteral("app/mithnah.exe"));
            o.integration.firewallRulePresent = [] { return false; };
            o.integration.addFirewallRule = [] { return true; };
            App a(full_.path(), data.path(), std::move(o));
            QVERIFY(a.settled());
            QCOMPARE(pairingHub(a)->firewallStatus(), pairing::FirewallStatus::Missing);
            QVERIFY(!a.integration->phone());
            if (old) writeAll(file, "[install]\r\nfirewall=skipped\r\n");
            pairingHub(a)->requestFirewallRule();
            QTRY_COMPARE(pairingHub(a)->firewallStatus(), pairing::FirewallStatus::Ok);
            QVERIFY(a.integration->phone());
            QCOMPARE(readAll(file).contains("firewall=ok"), !old);
        }
    }

    /// Ruling 116: the pairing code goes to a file only under --test-hooks, and nowhere at all without it.
    void thePairingCodeIsWrittenOnlyUnderTheTestHooks_data() {
        QTest::addColumn<bool>("testHooks");
        QTest::newRow("without") << false;
        QTest::newRow("with --test-hooks") << true;
    }
    void thePairingCodeIsWrittenOnlyUnderTheTestHooks() {
        QFETCH(bool, testHooks);
        QTemporaryDir data;
        seedConfig(data.path());
        App::Options o = App::defaults();
        o.integration.testHooks = testHooks;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(phoneOf(a));
        auto* backend = pairingHub(a)->backend();
        QVERIFY(backend->open().ok());
        const QString code = backend->state().code;
        QCOMPARE(code.size(), 6);
        const QString file = data.filePath(QStringLiteral("test-pairing.json"));   // tests/acceptance/contract.json "pairing_file"
        if (testHooks) {
            QTRY_VERIFY(QFile::exists(file));
            const QJsonObject j = QJsonDocument::fromJson(readAll(file)).object();
            QCOMPARE(j.value(QStringLiteral("code")).toString(), code);
            QCOMPARE(j.value(QStringLiteral("host")).toString(), QStringLiteral("127.0.0.1"));
            QCOMPARE(j.value(QStringLiteral("port")).toInt(), int(a.integration->phone()->server().port()));
            backend->close();
            QTRY_VERIFY(!QFile::exists(file));
        } else {
            QTest::qWait(200);
            (void)a.rt->session().flush();
            QVERIFY(!QFile::exists(file));
            // the code as a word of its own (a longer number, e.g. a time stamp, may contain the same digits)
            const QRegularExpression word(QStringLiteral("(?<![0-9])%1(?![0-9])").arg(code));
            for (const QString& dir : {data.path(), a.install.path()}) {
                const auto all = contents(dir);
                for (auto it = all.begin(); it != all.end(); ++it) QVERIFY2(!word.match(QString::fromLatin1(it.value())).hasMatch(), qPrintable(it.key()));
            }
        }
    }

    // --- part 3: the phone's time -------------------------------------------------------------------------------------------------------

    void aConfirmedTimeIsOnDiskAndOnTheWallAtOnce() {
        GuardClock guardClock;   // the panel counts its click guard on this clock (installed before the question opens)
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        const QString before = a.wall().state().clockTime;
        const qint64 right = kNow + 25 * 60000;
        QCOMPARE(phone.ask(QStringLiteral("time.sync"), {{"phoneUtcMs", right}}), QStringLiteral("time.synced"));
        auto* backend = settingsHub(a)->timeProposals();
        const auto info = backend->current();
        QVERIFY(info);
        QCOMPARE(info->deviceName, QStringLiteral("جوال الإمام"));
        QCOMPARE(info->offsetMs, std::int64_t(25 * 60000));
        QCOMPARE(info->currentWall.hour, 12);
        QCOMPARE(info->proposedWall.minute, 25);
        QVERIFY2(!info->ackOnly, "a phone 25 minutes apart proposes a correction: it does not merely agree");
        QVERIFY2(info->expiresInMs > 0 && info->expiresInMs <= 60000, "the panel counts the seconds left down from what the server says (D15)");
        QVERIFY(a.win().overlays()->top());   // the question is on the wall
        QCOMPARE(a.wall().state().clockTime, before);
        QVERIFY(!QFile::exists(data.filePath(QStringLiteral("time.json"))));
        const int pushes = phone.received(QStringLiteral("state.dashboard"));

        press(a, Qt::Key_Tab);      // a person at the wall moves onto «نعم» (ruling 166: the panel opens on «لا»)
        press(a, Qt::Key_Return);   // inside the first second the question is not answered: it stays pending and nothing is written (the click guard)
        QVERIFY(backend->current());
        QVERIFY(a.win().overlays()->top());
        QVERIFY(!QFile::exists(data.filePath(QStringLiteral("time.json"))));
        QCOMPARE(a.wall().state().clockTime, before);
        guardClock.now += settings::kClickGuardMs;
        press(a, Qt::Key_Return);   // the same key a second later answers
        QVERIFY(!backend->current());
        QVERIFY(a.wall().state().clockTime != before);   // no waiting for the next minute
        {   // what a power cut would leave behind
            storage::DurableFiles files(storage::platformFileOps());
            time::FileTimeStore onDisk(files, data.filePath(QStringLiteral("time.json")));
            QVERIFY(onDisk.load().ok());
            QCOMPARE(onDisk.correctionMs(), std::int64_t(25 * 60000));
        }
        QTRY_VERIFY(phone.received(QStringLiteral("state.dashboard")) > pushes);
        QCOMPARE(static_cast<qint64>(phone.dashboard().value(QStringLiteral("serverTimeUtcMs")).toDouble()), right);
    }

    /// Ruling 621: neither the open settings nor a phone's session is measured by the wall's clock.
    /// A pin: it passed before the change too, and keeps it from being lost.
    void aConfirmedTimeClosesNobodysSession() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("1234"), QString()).granted());
        auto* settings = qobject_cast<settings::SettingsOverlay*>(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
        QVERIFY(settings);
        settings->submitGatePin(QStringLiteral("1234"));
        QTRY_VERIFY(settings->gateStatus().open());
        time::TimeSource* source = a.integration->timeSource();
        for (const std::int64_t off : {26 * 3600000LL, -26 * 3600000LL}) {
            QVERIFY(source->confirmProposal(source->proposeFromPhone(common::UtcMs{kNow + off}).id).ok());
            a.wall().tick();
            QTest::qWait(50);
            QVERIFY(settings->gateStatus().open());
            QVERIFY(a.win().overlays()->isOpen(QString::fromLatin1(shell::ids::kSettings)));
            QVERIFY(!phone.closed);
            QCOMPARE(phone.ask(QStringLiteral("state.get")), QStringLiteral("state.snapshot"));   // still the same authenticated session
        }
        QCOMPARE(phone.schemaErrors, QStringList());
    }

    /// Row 18 through the real server (M-J plan Phase 2): Windows set while a phone's time waits at the wall. The set is judged (the plain wall asks),
    /// the phone's question stays the same question, and answering it gives the phone's time as it was measured: on the monotonic clock, so Windows'
    /// set does not move it (ruling 554).
    void aSetClockLeavesAPendingPhoneTimeToItsOwnRules() {
        GuardClock guardClock;
        QTemporaryDir data;
        seedConfig(data.path());
        App::Options o = App::defaults();
        o.judgesJumps = true;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(phoneOf(a));
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        const qint64 right = kNow + 25 * 60000;
        QCOMPARE(phone.ask(QStringLiteral("time.sync"), {{"phoneUtcMs", right}}), QStringLiteral("time.synced"));
        auto* backend = settingsHub(a)->timeProposals();
        QVERIFY(backend->current());
        const std::uint64_t id = backend->current()->id;
        a.clock.setUtc(common::UtcMs{kNow + 3 * 3600000LL});
        a.wall().tick();
        QVERIFY(a.integration->timeSource()->lastJump());
        QVERIFY(a.integration->timeSource()->lastJump()->outcome == time::ClockJump::Outcome::Asked);
        QVERIFY(backend->current());
        QCOMPARE(backend->current()->id, id);
        QVERIFY(a.win().overlays()->top());
        press(a, Qt::Key_Tab);      // onto «نعم» (the panel opens on «لا»)
        guardClock.now += settings::kClickGuardMs;
        press(a, Qt::Key_Return);
        QVERIFY(!backend->current());
        QCOMPARE(a.integration->timeSource()->read().utc.ms, std::int64_t(right));
        a.wall().tick();
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::None);   // the phone's time confirmed ends the question of the set
        QTRY_COMPARE(static_cast<qint64>(phone.dashboard().value(QStringLiteral("serverTimeUtcMs")).toDouble()), right);
        QCOMPARE(phone.schemaErrors, QStringList());
    }

    void aDeclinedTimeChangesNothing() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        QCOMPARE(phone.ask(QStringLiteral("time.sync"), {{"phoneUtcMs", static_cast<qint64>(kNow + 25 * 60000)}}), QStringLiteral("time.synced"));
        const std::uint64_t id = settingsHub(a)->timeProposals()->current()->id;
        press(a, Qt::Key_Escape);
        QVERIFY(!settingsHub(a)->timeProposals()->current());
        QCOMPARE(a.integration->timeSource()->read().correctionMs, std::int64_t(0));
        QVERIFY(!settingsHub(a)->timeProposals()->confirm(id).ok());
        QCOMPARE(a.integration->timeSource()->read().correctionMs, std::int64_t(0));
    }

    // --- part 3b: coordinates from a phone (phase 7 rulings 193, 200-202) -------------------------------------------------------------------

    /// Nothing is saved until a key press at the wall. The wall shows «قرب: …» from the profile's own places (a village that is no row of the
    /// city table) and from the city table, and today's five times; the focus starts on «لا», so Enter on a fresh prompt declines (ruling 166).
    void phoneCoordinatesWaitForTheWall() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone, QStringLiteral("جوال المؤذن")), QStringLiteral("auth.paired"));
        QTRY_VERIFY_WITH_TIMEOUT(a.integration->phone()->cities().isLoaded(), 120000);   // read in the background from the pairing on (plan 3 of 1.0.2); until then a city command answers busy
        const config::Config before = a.rt->config().config();

        // a profile place that the city table does not have, 300 m off
        const config::RegionProfile::Place* village = nullptr;
        for (const auto& p : config::buildRegion().places) {
            if (p.cityId == 0) { village = &p; break; }
        }
        if (config::buildRegion().id == QLatin1String("ahsa")) QVERIFY(village);   // Al-Ahsa is mostly villages (ruling 196)
        if (village) {
            QJsonObject reply;
            QCOMPARE(phone.ask(QStringLiteral("location.setCoords"), {{"lat", village->lat + 0.0027}, {"lng", village->lng}, {"source", "manual"}, {"confirmFar", true}}, &reply),
                     QStringLiteral("ack"));
            QCOMPARE(reply.value(QStringLiteral("outcome")).toString(), QStringLiteral("wall_confirm"));
            QTRY_VERIFY(placeConfirm(a));
            place_confirm::ConfirmOverlay* prompt = placeConfirm(a);
            QCOMPARE(a.win().overlays()->top(), static_cast<shell::Overlay*>(prompt));
            QVERIFY(prompt->card().near);
            QVERIFY(prompt->card().near->fromProfile);
            QCOMPARE(prompt->card().near->nameAr, village->nameAr);
            QVERIFY2(prompt->card().nearLine.contains(village->nameAr), qPrintable(prompt->card().nearLine));
            QCOMPARE(prompt->card().times.size(), 4);
            QCOMPARE(prompt->button(), 1);   // «لا»
            QCOMPARE(a.rt->config().config().location.lat, before.location.lat);

            press(a, Qt::Key_Return);   // someone who did not read it
            QTRY_VERIFY(!placeConfirm(a));
            QVERIFY(!a.integration->phone()->server().locationProposal());
            QTRY_COMPARE(phone.last(QStringLiteral("location.decided")).value(QStringLiteral("outcome")).toString(), QStringLiteral("declined"));
            QCOMPARE(a.rt->config().config().location.lat, before.location.lat);
            QCOMPARE(a.rt->config().config().locationSource, before.locationSource);
            QCOMPARE(phone.ask(QStringLiteral("location.setCoords"), {{"lat", village->lat}, {"lng", village->lng}, {"source", "manual"}, {"confirmFar", true}}, &reply),
                     QStringLiteral("ack"));
            QCOMPARE(reply.value(QStringLiteral("outcome")).toString(), QStringLiteral("suppressed"));   // ruling 202: that phone waits 60 s
            QVERIFY(!placeConfirm(a));
        }

        // A big city far from every place of this build's profile (the first of a few that is): the name near it comes from the city table.
        // A deliberate move onto «نعم», then Enter, keeps it.
        struct Far { double lat, lng; };
        const Far candidates[] = {{35.70, 51.40}, {30.05, 31.24}, {41.01, 28.97}, {3.14, 101.69}};   // Tehran, Cairo, Istanbul, Kuala Lumpur
        std::optional<Far> far;
        for (const Far& c : candidates) {
            bool clear = true;
            for (const auto& pl : config::buildRegion().places) clear = clear && geo::distanceKm(c.lat, c.lng, pl.lat, pl.lng) > 100;
            if (clear) { far = c; break; }
        }
        QVERIFY2(far, "every candidate is near a profile place: add one");
        Phone second(localUrl(a));
        QCOMPARE(pair(a, second, QStringLiteral("جوال الخادم")), QStringLiteral("auth.paired"));
        QJsonObject reply;
        QCOMPARE(second.ask(QStringLiteral("location.setCoords"), {{"lat", far->lat}, {"lng", far->lng}, {"source", "manual"}, {"confirmFar", true}}, &reply), QStringLiteral("ack"));
        QCOMPARE(reply.value(QStringLiteral("outcome")).toString(), QStringLiteral("wall_confirm"));
        QTRY_VERIFY(placeConfirm(a));
        QVERIFY(placeConfirm(a)->card().near);
        QVERIFY(!placeConfirm(a)->card().near->fromProfile);
        QVERIFY(placeConfirm(a)->card().near->distanceKm < 20);
        QCOMPARE(placeConfirm(a)->card().times.size(), 4);
        const QString zoneShown = a.integration->phone()->server().locationProposal()->zone;   // the nearest bundled city's
        QVERIFY(!zoneShown.isEmpty());
        press(a, Qt::Key_Left);
        QCOMPARE(placeConfirm(a)->button(), 0);
        press(a, Qt::Key_Return);
        QTRY_VERIFY(!placeConfirm(a));
        QCOMPARE(a.rt->config().config().location.lat, far->lat);
        QCOMPARE(a.rt->config().config().zone, zoneShown);
        QCOMPARE(a.rt->config().config().locationSource, QStringLiteral("phone"));
        QTRY_COMPARE(second.last(QStringLiteral("location.decided")).value(QStringLiteral("outcome")).toString(), QStringLiteral("confirmed"));
        QTRY_COMPARE(second.dashboard().value(QStringLiteral("location")).toObject().value(QStringLiteral("lat")).toDouble(), far->lat);
        QTRY_VERIFY(a.win().toasts()->isShowing());
        QCOMPARE(a.win().toasts()->current()->title, strings::phoneLocationSaved());
        QVERIFY(phone.schemaErrors.isEmpty());
        QVERIFY(second.schemaErrors.isEmpty());
    }

    /// CR-2d: when the wall cannot show the question (another place-confirm holds its place), the overlay is not kept (the manager deletes
    /// it) and the phone hears "failed" (busy) at once; nothing is pending, nothing saved, and the other prompt is left alone.
    void aQuestionTheWallCannotShowFailsAtOnce() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        shell::OverlayManager& ov = *a.win().overlays();
        auto* other = new place_confirm::ConfirmOverlay(a.rt->host(), place_confirm::Card(), place_confirm::DefaultFocus::No);
        QCOMPARE(ov.open(other), static_cast<shell::Overlay*>(other));
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        QTRY_VERIFY_WITH_TIMEOUT(a.integration->phone()->cities().isLoaded(), 120000);   // read in the background from the pairing on (plan 3 of 1.0.2); until then a city command answers busy
        const config::Location from = a.rt->config().config().location;
        const auto confirmWidgets = [] {   // every live ConfirmOverlay, parented or not
            int n = 0;
            for (QWidget* w : QApplication::allWidgets()) n += qobject_cast<place_confirm::ConfirmOverlay*>(w) ? 1 : 0;
            return n;
        };
        const int before = confirmWidgets();
        QCOMPARE(phone.ask(QStringLiteral("location.setCoords"), {{"lat", from.lat + 0.01}, {"lng", from.lng}, {"source", "manual"}}), QStringLiteral("ack"));
        QTRY_COMPARE(phone.last(QStringLiteral("location.decided")).value(QStringLiteral("outcome")).toString(), QStringLiteral("failed"));
        QCOMPARE(phone.last(QStringLiteral("location.decided")).value(QStringLiteral("code")).toString(), QStringLiteral("busy"));
        QVERIFY(!a.integration->phone()->server().locationProposal());
        QCOMPARE(placeConfirm(a), other);
        QTRY_COMPARE(confirmWidgets(), before);   // the refused one is gone (no leak)
        QCOMPARE(a.rt->config().config().location.lat, from.lat);
        QVERIFY(phone.schemaErrors.isEmpty());
    }

    /// Ruling 202 with 146: while the prompt is up nothing at the wall closes for idle time, not even the panel under it; a newer proposal
    /// replaces the card (focus back on «لا»); when the server ends it (here: the phone is removed) the prompt goes without a decline.
    void noIdleCloseWhileAPhoneLocationIsAsked() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        QTRY_VERIFY_WITH_TIMEOUT(a.integration->phone()->cities().isLoaded(), 120000);   // read in the background from the pairing on (plan 3 of 1.0.2); until then a city command answers busy
        const QString deviceId = a.rt->secrets().devices().first().id;
        QVERIFY(ov.open(QString::fromLatin1(shell::ids::kSettings)));
        const config::Location from = a.rt->config().config().location;
        QCOMPARE(phone.ask(QStringLiteral("location.setCoords"), {{"lat", from.lat + 0.01}, {"lng", from.lng}, {"source", "manual"}}), QStringLiteral("ack"));
        QTRY_VERIFY(placeConfirm(a));
        for (int i = 0; i < 3; ++i) {
            *clock += ov.idlePolicy().wallContentMs + ov.idlePolicy().retryMs;
            ov.idleCheck();
            QVERIFY(placeConfirm(a));
            QVERIFY(ov.isOpen(QString::fromLatin1(shell::ids::kSettings)));
        }
        press(a, Qt::Key_Left);
        QCOMPARE(placeConfirm(a)->button(), 0);
        a.clock.advanceMs(2000);
        QCOMPARE(phone.ask(QStringLiteral("location.setCoords"), {{"lat", from.lat + 0.02}, {"lng", from.lng}, {"source", "manual"}}), QStringLiteral("ack"));
        QTRY_COMPARE(a.integration->phone()->server().locationProposal()->lat, from.lat + 0.02);
        QTRY_COMPARE(placeConfirm(a)->button(), 1);   // the newer card starts on «لا» again
        QTRY_COMPARE(phone.last(QStringLiteral("location.decided")).value(QStringLiteral("outcome")).toString(), QStringLiteral("replaced"));

        QVERIFY(a.rt->secrets().revokeDevice(deviceId).ok());
        QTRY_VERIFY(!placeConfirm(a));
        QCOMPARE(a.rt->config().config().location.lat, from.lat);
        *clock += ov.idlePolicy().panelMs + ov.idlePolicy().retryMs;
        ov.idleCheck();
        QTRY_COMPARE(ov.count(), 0);   // without the prompt the idle close goes ahead
    }

    // --- part 4: today's dua --------------------------------------------------------------------------------------------------------------

    void todaysDuaTurnsAtTheWallsMaghrib() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(a.settled());
        QVERIFY(a.rt->config().update([](config::Config& c) { c.features.autoContentToday = true; }).ok());
        auto* library = library::LibraryService::find(&a.win());
        const auto card = [&] {
            a.wall().tick();
            const auto r = library->todaysDua();
            return r ? r->key() : QString();
        };
        int turned = 0;
        for (int day = 0; day < 360; ++day) {
            a.clock.setUtc(common::UtcMs{kNow + day * 86400000LL});
            a.wall().tick();
            const std::int64_t maghrib = a.wall().computation().maghribToday->ms;
            a.clock.setUtc(common::UtcMs{maghrib - 60000});
            const QString before = card();
            a.clock.setUtc(common::UtcMs{maghrib + 60000});
            const QString after = card();
            turned += before != after;
        }
        // some day of the year has an event or begins or ends Ramadan: its dua belongs to the evening before, too
        QVERIFY2(turned > 0, "the card never changes at maghrib");
    }

    /// Ruling 682: without a time there is no dua of the day; with a time in doubt there still is.
    void thereIsNoDuaOfTheDayWhileTheClockIsUnset() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(a.settled());
        QVERIFY(a.rt->config().update([](config::Config& c) { c.features.autoContentToday = true; }).ok());
        auto* library = library::LibraryService::find(&a.win());
        library::TodayDuaSource byTheDate(a.clock, a.rt->config(), library->paths());   // knows the date only, not whether it is trusted
        std::optional<events::DeckRef> dua;
        std::int64_t day = kNow;
        for (int i = 0; i < 370 && !dua; ++i) {
            day = kNow + i * 86400000LL;
            a.clock.setUtc(common::UtcMs{day});
            a.wall().tick();
            if (library->todaysDua()) dua = byTheDate.pick();
        }
        QVERIFY(dua);
        a.clock.setUtc(common::UtcMs{day + 3 * 86400000LL});
        a.wall().tick();   // a later time was shown
        a.clock.setUtc(common::UtcMs{day});
        a.wall().tick();
        QVERIFY(a.wall().state().timeWarning == wall::TimeWarning::ClockDoubt);
        QVERIFY(library->todaysDua().has_value());
        bool found = false;   // a day of 2009 that has the same dua
        for (int i = 0; i < 370 && !found; ++i) {
            a.clock.setUtc(common::UtcMs{1230768000000LL + i * 86400000LL});
            const auto r = byTheDate.pick();
            found = r && r->kind == dua->kind && r->id == dua->id;
        }
        QVERIFY(found);
        a.wall().tick();
        QVERIFY(a.wall().state().timeWarning == wall::TimeWarning::ClockUnset);
        QVERIFY(!library->todaysDua().has_value());
    }

    // --- part 8: a crash leaves its line ------------------------------------------------------------------------------------------------------

    void theCrashLogHasAPlace() {
        QTemporaryDir data;
        seedConfig(data.path());
        std::string path;
        App::Options o = App::defaults();
        o.integration.setCrashLog = [&path](const std::string& p) { path = p; };
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QCOMPARE(QString::fromStdString(path), QDir::toNativeSeparators(data.path() + QStringLiteral("/logs/mithnah.crash.log")));
        QVERIFY(QDir(data.filePath(QStringLiteral("logs"))).exists());
    }

    void theFirstSavedSettingMakesThePlaceForTheCrashLog() {
        QTemporaryDir data;
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        QVERIFY(!QDir(data.filePath(QStringLiteral("logs"))).exists());
        QVERIFY(a.rt->config().update([](config::Config& c) { c.onboardingCompleted = true; }).ok());
        QTRY_VERIFY(QDir(data.filePath(QStringLiteral("logs"))).exists());
    }

    // --- ruling 82: beside another wall ---------------------------------------------------------------------------------------------------

    void besideAnotherWallNothingIsWrittenAndNoPhoneIsServed() {
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("session.json")), R"({"schema":1,"deckId":null,"page":0,"updatedAtUtcMs":0,"restoreNotice":true})");
        const auto before = contents(data.path());
        ReadOnlyFileOps readOnly(storage::platformFileOps());
        {
            App::Options o = App::defaults();
            o.runtime.fileOps = &readOnly;
            o.integration.besideAnotherWall = true;
            App a(full_.path(), data.path(), std::move(o));
            QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, kWait);   // it is a wall
            QCOMPARE(a.wall().state().mosqueName, QStringLiteral("مسجد النور"));
            QTest::qWait(300);
            QVERIFY(!a.integration->phone());
            QCOMPARE(pairingHub(a)->backend()->state().network, PairingState::Network::Stopped);
            QVERIFY(!a.rt->config().update([](config::Config& c) { c.mosqueName = QStringLiteral("x"); }).ok());
            QVERIFY(!a.rt->secrets().setPin(QStringLiteral("1234"), QString()).granted());
            auto* library = library::LibraryService::find(&a.win());
            QVERIFY(!library->addCustom(0, QStringLiteral("عنوان"), QString(), QStringLiteral("نص")).ok());
            (void)library->open(library->rows(0, QString()).first());
            a.clock.advanceMs(3600000);
            a.rt->session().flush();
            QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
            a.integration->timeHub()->save();
            a.win().quitNow(0);
        }
        auto after = contents(data.path());
        after.remove(QStringLiteral("/logs/mithnah.log"));   // "and logs it"
        QCOMPARE(after, before);
    }

    // --- part 6 ------------------------------------------------------------------------------------------------------------------------------

    /// Ruling 78: after the built-in defaults had to take the place of unreadable settings, the next start asks for the city again.
    void afterTheDefaultsTheNextStartOffersTheFirstRunScreen() {
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("config.json")), "ruined");
        writeAll(data.filePath(QStringLiteral("config.json.last-good")), "ruined");
        QVERIFY(QDir(data.filePath(QStringLiteral("backups"))).removeRecursively());
        const QString screen = QString::fromLatin1(shell::ids::kOnboarding);
        {
            App a(full_.path(), data.path());
            QCOMPARE(a.rt->config().health(), config::ConfigHealth::Defaults);
            QTRY_VERIFY(a.win().overlays()->isOpen(screen));
            // ruling 73 (the store itself, after its wait) or any small change saves the defaults as the new settings
            QVERIFY(a.rt->config().update([](config::Config& c) { c.clockFormat = QStringLiteral("24"); }).ok());
        }
        App next(full_.path(), data.path());
        QCOMPARE(next.rt->config().health(), config::ConfigHealth::Normal);
        QTRY_VERIFY(next.win().overlays()->isOpen(screen));
        QTRY_VERIFY(next.notice());
    }

    /// Ruling 146: a phone turning the pages of the open slideshow is input (a lecture driven from the phone is not cut at 3 hours); a
    /// phone changing the announcement is not (it does not keep a forgotten settings panel open).
    void onlyTheSlideshowAndTrackerCommandsAreInput() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(a.settled());
        QVERIFY(phoneOf(a));
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        const QString slideshow = QString::fromLatin1(shell::ids::kSlideshow);
        QJsonObject page;
        QCOMPARE(phone.ask(QStringLiteral("library.browse"), {{"kind", "dua"}, {"offset", 0}, {"limit", 5}}, &page), QStringLiteral("library.result"));
        const QJsonObject deck = page.value(QStringLiteral("items")).toArray().first().toObject();
        QCOMPARE(phone.ask(QStringLiteral("library.open"), {{"kind", deck.value(QStringLiteral("kind"))}, {"id", deck.value(QStringLiteral("id"))}}), QStringLiteral("ack"));
        QTRY_VERIFY(ov.isOpen(slideshow));
        const qint64 wallContent = ov.idlePolicy().wallContentMs;
        for (int i = 0; i < 3; ++i) {   // nine hours of a programme, a page every 2 h 59 m, nobody at the wall
            *clock += wallContent - 60000;
            QCOMPARE(phone.ask(i % 2 ? QStringLiteral("slideshow.prev") : QStringLiteral("slideshow.next")), QStringLiteral("ack"));
            *clock += 120000;   // past 3 h since the last page, without the page turn
            ov.idleCheck();
            QVERIFY2(ov.isOpen(slideshow), qPrintable(QString::number(i)));
        }
        // a settings panel opened over the slideshow is not kept by the phone's page turns: it closes at 10 minutes
        const QString settingsId = QString::fromLatin1(shell::ids::kSettings);
        QVERIFY(ov.open(settingsId));
        for (int i = 0; i < 4; ++i) {
            *clock += 3 * 60000;
            QCOMPARE(phone.ask(QStringLiteral("slideshow.next")), QStringLiteral("ack"));
            ov.idleCheck();
        }
        QTRY_VERIFY(!ov.isOpen(settingsId));
        QVERIFY(ov.isOpen(slideshow));
        *clock += wallContent;   // the phone stopped: 3 h later it closes
        ov.idleCheck();
        QTRY_VERIFY(!ov.isOpen(slideshow));
        // a settings panel left open is not kept by a phone's announcement edit
        QVERIFY(ov.open(settingsId));
        *clock += ov.idlePolicy().panelMs - 60000;
        QCOMPARE(phone.ask(QStringLiteral("announcement.set"), {{"text", "x"}}), QStringLiteral("ack"));
        *clock += 120000;
        ov.idleCheck();
        QTRY_VERIFY(!ov.isOpen(settingsId));
    }

    /// Ruling 901, on the real wall: the text size, the prayer and the imam from a phone are the wall's own, and somebody being there (ruling 146).
    void theSizeThePrayerAndTheImamFromAPhone() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(a.settled());
        QVERIFY(phoneOf(a));
        const QString imam = QStringLiteral("السيد محمد");
        QVERIFY(a.rt->config().update([&](config::Config& c) { c.imamList = QStringList{QStringLiteral("الشيخ أحمد"), imam}; }).ok());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        const qint64 wallContent = ov.idlePolicy().wallContentMs;
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        /// Just before the screen would close the command comes; past that moment the screen is still there.
        const auto keeps = [&](const char* screen, const QString& type, const QJsonObject& payload) {
            ov.noteActivity();
            *clock += wallContent - 60000;
            QCOMPARE(phone.ask(type, payload), QStringLiteral("ack"));
            *clock += 120000;
            ov.idleCheck();
            QVERIFY2(ov.isOpen(QString::fromLatin1(screen)), qPrintable(type));
        };
        const auto slides = [&] { return phone.last(QStringLiteral("state.slideshow")).value(QStringLiteral("slideshow")).toObject(); };

        QJsonObject page;
        QCOMPARE(phone.ask(QStringLiteral("library.browse"), {{"kind", "dua"}, {"offset", 0}, {"limit", 5}}, &page), QStringLiteral("library.result"));
        const QJsonObject deck = page.value(QStringLiteral("items")).toArray().first().toObject();
        QCOMPARE(phone.ask(QStringLiteral("library.open"), {{"kind", deck.value(QStringLiteral("kind"))}, {"id", deck.value(QStringLiteral("id"))}}), QStringLiteral("ack"));
        QTRY_VERIFY(ov.isOpen(QString::fromLatin1(shell::ids::kSlideshow)));
        QCOMPARE(phone.ask(QStringLiteral("slideshow.next")), QStringLiteral("ack"));
        keeps(shell::ids::kSlideshow, QStringLiteral("slideshow.font"), {{"step", 1}});
        auto* reading = a.win().findChild<slideshow::ReadingSettings*>();
        QVERIFY(reading);
        QCOMPARE(reading->fontScale(), 1.15);
        QCOMPARE(library::LibraryService::find(&a.win())->savedFontScale(), 1.15);   // kept, as from the wall's button
        QTRY_COMPARE(slides().value(QStringLiteral("fontPercent")).toInt(), 115);
        QStringList lines;
        for (const QJsonValue& line : slides().value(QStringLiteral("pageText")).toObject().value(QStringLiteral("lines")).toArray()) lines << line.toString();
        QVERIFY(!lines.isEmpty());
        QCOMPARE(lines, a.rt->state().slideshow().currentPage()->lines);   // of the page as it was cut for the new size
        QCOMPARE(phone.ask(QStringLiteral("slideshow.close")), QStringLiteral("ack"));

        QCOMPARE(phone.ask(QStringLiteral("tracker.open")), QStringLiteral("ack"));
        QTRY_VERIFY(ov.isOpen(QString::fromLatin1(shell::ids::kTracker)));
        keeps(shell::ids::kTracker, QStringLiteral("tracker.selectPrayer"), {{"prayer", "maghrib"}});
        QVERIFY(a.rt->state().tracker().snapshot().prayer == tracker::Prayer::Maghrib);
        keeps(shell::ids::kTracker, QStringLiteral("tracker.setImam"), {{"name", imam}});
        QCOMPARE(a.rt->config().config().imamName, imam);
        QTRY_COMPARE(phone.dashboard().value(QStringLiteral("mosque")).toObject().value(QStringLiteral("imamNameAr")).toString(), imam);
        QCOMPARE(phone.dashboard().value(QStringLiteral("mosque")).toObject().value(QStringLiteral("imamListAr")).toArray().size(), 2);
        QCOMPARE(phone.schemaErrors, QStringList());
    }

    /// UX-B4, ruling 822, through the real phone server: a slideshow command of a paired phone is somebody being there and ends the three minutes of a deck that
    /// came back by itself, «next» on the last page included (it changes nothing and still counts); a phone that only connects, pairs, or asks for the state does not.
    void aSlideshowCommandEndsTheResumedDecksWaitAndAConnectOrAStatusDoesNot() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QVERIFY(a.settled());
        QVERIFY(phoneOf(a));
        shell::OverlayManager& ov = *a.win().overlays();
        auto* resumed = a.win().findChild<slideshow::ResumedDeck*>();
        QVERIFY(resumed);
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));   // connected and paired: nothing is waiting yet
        const QString slideshow = QString::fromLatin1(shell::ids::kSlideshow);
        QJsonObject page;
        QCOMPARE(phone.ask(QStringLiteral("library.browse"), {{"kind", "dua"}, {"offset", 0}, {"limit", 5}}, &page), QStringLiteral("library.result"));
        const QJsonObject deck = page.value(QStringLiteral("items")).toArray().first().toObject();
        QCOMPARE(phone.ask(QStringLiteral("library.open"), {{"kind", deck.value(QStringLiteral("kind"))}, {"id", deck.value(QStringLiteral("id"))}}), QStringLiteral("ack"));
        QTRY_VERIFY(ov.isOpen(slideshow));
        const QString deckId = a.rt->state().slideshow().snapshot().deck.id;
        resumed->begin(deckId);   // as the restart does
        QVERIFY(resumed->pending());
        QCOMPARE(phone.ask(QStringLiteral("state.get")), QStringLiteral("state.snapshot"));   // a status request
        QCOMPARE(phone.ask(QStringLiteral("library.browse"), {{"kind", "dua"}, {"offset", 0}, {"limit", 5}}), QStringLiteral("library.result"));   // a read
        QVERIFY2(resumed->pending(), "a phone that only asks changes nothing");
        QCOMPARE(phone.ask(QStringLiteral("slideshow.next")), QStringLiteral("ack"));
        QVERIFY2(!resumed->pending(), "a slideshow command is somebody being there");
        // «next» on the last page changes nothing and still counts
        QCOMPARE(phone.ask(QStringLiteral("slideshow.last")), QStringLiteral("ack"));
        resumed->begin(deckId);
        QCOMPARE(phone.ask(QStringLiteral("slideshow.next")), QStringLiteral("ack"));
        QVERIFY(!resumed->pending());
        // a command on another screen does not (an announcement edit)
        resumed->begin(deckId);
        QCOMPARE(phone.ask(QStringLiteral("announcement.set"), {{"text", "x"}}), QStringLiteral("ack"));
        QVERIFY(resumed->pending());
    }

    // --- part 9: what a phone can never reach ---------------------------------------------------------------------------------------------

    void theWallIsNotThePhonesWhileTheFirstRunScreenIsOpen() {
        QTemporaryDir data;
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        QTRY_VERIFY(a.win().overlays()->isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        QCOMPARE(phone.ask(QStringLiteral("announcement.set"), {{"text", "x"}}), QStringLiteral("busy"));
        QCOMPARE(phone.ask(QStringLiteral("tracker.open")), QStringLiteral("busy"));
        QCOMPARE(phone.ask(QStringLiteral("state.get")), QStringLiteral("state.snapshot"));
    }

    /// Every reserved name of the protocol README, every made-up one and every message of the protocol itself, at every screen of the wall
    /// that guards something: the PIN, the paired devices, the exit code, the restore warning and every setting a phone has no business with
    /// stay as they were.
    void noMessageReachesThePinAnUpdateAResetOrTheExit_data() {
        QTest::addColumn<QString>("screen");
        QTest::addColumn<bool>("pastThePin");
        QTest::newRow("bare wall") << QString() << false;
        QTest::newRow("settings, PIN asked") << QString::fromLatin1(shell::ids::kSettings) << false;
        QTest::newRow("settings, PIN given") << QString::fromLatin1(shell::ids::kSettings) << true;
        QTest::newRow("pairing, PIN asked") << QString::fromLatin1(shell::ids::kPairing) << false;
        QTest::newRow("quit dialog") << QString::fromLatin1(shell::ids::kQuit) << false;
        QTest::newRow("USB PIN reset asked") << QStringLiteral("usb-reset") << false;
        QTest::newRow("USB update asked") << QStringLiteral("usb-update") << false;
        QTest::newRow("update staged, auto off, quiet, under the launcher") << QStringLiteral("staged") << false;
    }
    void noMessageReachesThePinAnUpdateAResetOrTheExit() {
        QFETCH(QString, screen);
        QFETCH(bool, pastThePin);
        QStringList reserved;
        {   // the table between the markers of remote/protocol/README.md, second column
            const QString readme = QString::fromUtf8(readAll(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/README.md")));
            const QString table = readme.section(QStringLiteral("<!-- wallonly:begin -->"), 1).section(QStringLiteral("<!-- wallonly:end -->"), 0, 0);
            const QRegularExpression name(QStringLiteral("`([a-z]+\\.[a-z]+)`"));
            for (const QString& row : table.split(QLatin1Char('\n'))) {   // the third column names allowed messages, too
                QRegularExpressionMatchIterator it = name.globalMatch(row.section(QLatin1Char('|'), 2, 2));
                while (it.hasNext()) reserved << it.next().captured(1);
            }
        }
        QVERIFY(reserved.contains(QStringLiteral("pin.reset")) && reserved.contains(QStringLiteral("update.install")) && reserved.size() >= 15);

        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("session.json")), R"({"schema":1,"deckId":null,"page":0,"updatedAtUtcMs":0,"restoreNotice":true})");
        QTemporaryDir stick, install;
        writeAll(stick.filePath(QStringLiteral("mithnah-reset-pin.txt")), "");
        const QByteArray exe("new mithnah.exe");
        const QJsonObject manifest = update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)});
        if (screen == QLatin1String("usb-update"))
            update::test::writePackage(stick.filePath(QStringLiteral("mithnah-99.0.0.mup")), manifest, {{QStringLiteral("app/mithnah.exe"), exe}});
        const QString updateDir = install.filePath(QStringLiteral("update"));
        if (screen == QLatin1String("staged")) {   // staged in an earlier run: Ready from the start, only "install now" may arm it
            const QString mup = install.filePath(QStringLiteral("p.mup"));
            update::test::writePackage(mup, manifest, {{QStringLiteral("app/mithnah.exe"), exe}});
            update::VerifyContext ctx;
            ctx.trusted = update::test::trustA();
            ctx.installed = currentVersion();
            QVERIFY(QDir().mkpath(updateDir));
            QVERIFY(update::stagePackage(mup, ctx, updateDir).ok());
        }
        writeAll(install.filePath(QStringLiteral("install-info.ini")), "[install]\r\nfirewall=ok\r\n");
        auto sticks = std::make_shared<QStringList>();
        App::Options o = App::defaults();
        o.integration.update.installRoot = install.path();
        o.integration.installInfo = install.filePath(QStringLiteral("install-info.ini"));
        o.integration.update.trusted = update::test::trustA();
        o.integration.usbRoots = [sticks] { return *sticks; };
        if (screen.startsWith(QLatin1String("usb-"))) o.now = kNow - 3 * 3600000;   // 09:00 at +3: more than an hour from any prayer (ruling 895)
        o.integration.usbPollMs = 30;
        o.integration.remote.limits.allRatePerSec = o.integration.remote.limits.settingsRatePerSec = o.integration.remote.limits.searchRatePerSec = 1e6;
        o.integration.remote.limits.allBurst = o.integration.remote.limits.settingsBurst = o.integration.remote.limits.searchBurst = 1e6;
        o.integration.remote.limits.timeSyncRatePerSec = o.integration.remote.limits.timeSyncBurst = 1e6;
        o.integration.remote.limits.maxBadPerMinute = o.integration.remote.limits.maxRefusedPer10Sec = 1000000;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(phoneOf(a));
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QTRY_VERIFY(a.notice());
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        pairingHub(a)->backend()->close();
        // The city list's read logs one WARNING line (event=city.list, CONVENTIONS section 5), which creates logs/mithnah.log. It is written on the
        // worker before isLoaded() turns true, so wait for it right after pairing, before the screen under test is set up: the files are taken after it, and no phone message is blamed for it.
        QTRY_VERIFY_WITH_TIMEOUT(a.integration->phone()->cities().isLoaded(), 120000);
        if (screen.startsWith(QLatin1String("usb-"))) {   // the question is on the wall, waiting for its keyboard or mouse
            QTRY_VERIFY(a.integration->updates());
            *sticks << stick.path();
            QTRY_VERIFY(a.win().overlays()->isOpen(QStringLiteral("usb-prompt")));
        } else if (screen == QLatin1String("staged")) {
            QTRY_VERIFY(a.integration->updates());
            QVERIFY(a.rt->config().update([](config::Config& c) { c.updateAuto = false; }, config::Origin::Wall).ok());
            QCOMPARE(a.integration->updates()->status().phase, settings::UpdateStatus::Phase::Ready);
        } else if (!screen.isEmpty()) {
            if (screen == QLatin1String(shell::ids::kQuit)) a.win().requestQuit();
            else QVERIFY(a.win().overlays()->open(screen));
            QVERIFY(a.win().overlays()->isOpen(screen));
        }
        auto* settings = qobject_cast<settings::SettingsOverlay*>(a.win().overlays()->top());
        if (pastThePin) {
            settings->submitGatePin(QStringLiteral("2468"));
            QTRY_VERIFY(settings->gateStatus().open());   // checked off the UI thread
        } else if (settings) {
            QVERIFY(!settings->gateStatus().open());
        }
        const bool noticeBefore = a.notice();
        const QByteArray secrets = readAll(data.filePath(QStringLiteral("secrets.json")));
        const QByteArray session = readAll(data.filePath(QStringLiteral("session.json")));
        const config::Config before = a.rt->config().config();
        const QStringList files = contents(data.path()).keys();
        const QByteArray ledger = readAll(data.filePath(QStringLiteral("update-state.json")));
        const auto updateFiles = contents(updateDir);

        for (const QString& type : reserved) {
            for (const QJsonObject& payload : {QJsonObject(), QJsonObject{{"pin", "1111"}, {"newPin", "1111"}, {"currentPin", "2468"}, {"code", 75}, {"path", "C:\\x"}, {"confirm", true}}})
                QCOMPARE(phone.ask(type, payload), QStringLiteral("wall_only"));
        }
        for (const char* type : {"pin", "reset", "app.restart", "update.arm", "update.apply", "session.reset", "settings.open", "time.confirm", "overlay.open", "__proto__", "state.set"})
            QCOMPARE(phone.ask(QString::fromLatin1(type)), QStringLiteral("unknown_type"));
        // the whole allowed protocol, with the examples of the schema
        // this loop sends about 50 requests with no pause: safe only because this test lifts every limit in its options above (allRatePerSec, the bursts, maxRefusedPer10Sec at 1e6)
        QStringList sent;
        QDirIterator it(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/examples/valid"), {QStringLiteral("c-*.json")}, QDir::Files);
        while (it.hasNext()) {
            const QJsonObject m = QJsonDocument::fromJson(readAll(it.next())).object().value(QStringLiteral("message")).toObject();
            const QString type = m.value(QStringLiteral("type")).toString();
            if (type.startsWith(QLatin1String("auth.")) || type == QLatin1String("device.forget")) continue;
            const QString reply = phone.ask(type, m.value(QStringLiteral("payload")).toObject());
            QVERIFY2(!reply.isEmpty() && reply != QLatin1String("internal"), qPrintable(type + QLatin1Char(' ') + reply));
            sent << type;
        }
        // extra fields that name something else are refused, never half obeyed
        QCOMPARE(phone.ask(QStringLiteral("announcement.set"), {{"text", "x"}, {"pin", ""}, {"updateAuto", false}}), QStringLiteral("invalid_payload"));
        sent << QStringLiteral("auth.pair") << QStringLiteral("auth.resume") << QStringLiteral("device.forget");
        for (const QString& type : remote::RemoteServer::dispatchedTypes()) QVERIFY2(sent.contains(type), qPrintable(type));   // none was left out
        QCOMPARE(sent.contains(QStringLiteral("time.sync")), true);

        QVERIFY(!phone.closed);
        QCOMPARE(phone.schemaErrors, QStringList());
        QCOMPARE(a.exits, std::vector<int>());
        QCOMPARE(readAll(data.filePath(QStringLiteral("secrets.json"))), secrets);   // PIN hash, its counter, the devices
        QCOMPARE(a.rt->secrets().pinState(), security::PinState::Set);
        QCOMPARE(a.notice(), noticeBefore);
        if (!pastThePin) QVERIFY(readAll(data.filePath(QStringLiteral("session.json"))).contains("\"restoreNotice\":true"));
        else Q_UNUSED(session)
        if (auto* s = a.win().findChild<settings::SettingsOverlay*>()) QCOMPARE(s->gateStatus().open(), pastThePin);
        QVERIFY(!pairingHub(a)->backend()->state().open);
        QVERIFY(a.integration->timeSource()->read().correctionMs == 0);   // asked for, never applied
        // only what the protocol names may differ, and it did
        config::Config now = a.rt->config().config();
        QVERIFY(now.announcementText != before.announcementText);
        now.announcementText = before.announcementText;
        now.features.announcementBanner = before.features.announcementBanner;
        now.location = before.location;
        now.zone = before.zone;
        now.locationSource = before.locationSource;
        now.locationAccuracyMeters = before.locationAccuracyMeters;
        now.locationFixedAt = before.locationFixedAt;
        now.hijriCorrection = before.hijriCorrection;
        QVERIFY2(now == before, "a setting outside the protocol changed");
        for (const QString& f : contents(data.path()).keys())
            QVERIFY2(files.contains(f) || f.startsWith(QLatin1String("/backups/")) || f.startsWith(QLatin1String("/config.json")) || f.startsWith(QLatin1String("/session.json"))
                         || f.startsWith(QLatin1String("/ui-prefs.json")), qPrintable(f));   // the last: the text size (slideshow.font)
        if (screen.startsWith(QLatin1String("usb-"))) QVERIFY(a.win().overlays()->isOpen(QStringLiteral("usb-prompt")));   // still unanswered
        QVERIFY(!QFile::exists(updateDir + QStringLiteral("/armed")));   // nothing armed an update
        QCOMPARE(contents(updateDir), updateFiles);                       // nor staged, unstaged or discarded one
        QCOMPARE(readAll(data.filePath(QStringLiteral("update-state.json"))), ledger);
        if (screen == QLatin1String("staged")) QCOMPARE(a.integration->updates()->status().phase, settings::UpdateStatus::Phase::Ready);
        QVERIFY(a.rt->secrets().setPin(QStringLiteral("1357"), QStringLiteral("2468")).granted());   // the PIN is still the operator's
    }

    /// Without pairing nothing at all is answered, reserved or not.
    void aStrangerGetsNothing() {
        QTemporaryDir data;
        seedConfig(data.path());
        App::Options o = App::defaults();
        o.integration.remote.limits.ipFailures = 1000;
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(phoneOf(a));
        QStringList types = remote::RemoteServer::dispatchedTypes();
        types << QStringLiteral("pin.reset") << QStringLiteral("update.install") << QStringLiteral("app.quit");
        for (const QString& type : types) {
            Phone stranger(localUrl(a));
            QVERIFY(stranger.connected());
            QCOMPARE(stranger.ask(type), QStringLiteral("auth_required"));
            QVERIFY(stranger.waitClosed());
            QCOMPARE(stranger.inbox.size(), 1);
        }
        Phone stranger(localUrl(a));   // pairing is closed on the wall: no code works
        QVERIFY(stranger.connected());
        QCOMPARE(stranger.ask(QStringLiteral("auth.pair"), {{"method", "code"}, {"code", "123456"}, {"deviceName", "x1"}}), QStringLiteral("pair_expired"));
        QVERIFY(!a.win().toasts()->isShowing());
    }

    /// An update on trial that lost the mosque's settings must roll back. A phone that saves something in that run must not turn it into a
    /// healthy one, nor remove the warning.
    void aPhoneCannotMakeALostConfigHealthy_data() {
        QTest::addColumn<bool>("backups");
        QTest::newRow("backup") << true;
        QTest::newRow("defaults") << false;
    }
    void aPhoneCannotMakeALostConfigHealthy() {
        QFETCH(bool, backups);
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("config.json")), "ruined");
        writeAll(data.filePath(QStringLiteral("config.json.last-good")), "ruined");
        if (!backups) QVERIFY(QDir(data.filePath(QStringLiteral("backups"))).removeRecursively());
        App a(full_.path(), data.path());
        QVERIFY(phoneOf(a));
        a.win().overlays()->forceClose(QString::fromLatin1(shell::ids::kOnboarding));
        Phone phone(localUrl(a));
        QCOMPARE(pair(a, phone), QStringLiteral("auth.paired"));
        QCOMPARE(phone.ask(QStringLiteral("announcement.set"), {{"text", "نص"}}), QStringLiteral("ack"));
        QTest::qWait(200);
        QCOMPARE(a.launcher->healthy, 0);
        QVERIFY(a.notice());
    }

    // --- the whole way ----------------------------------------------------------------------------------------------------------------------

    void aPhonePairsCommandsTheWallAndComesBackAfterARestart() {
        QTemporaryDir data;
        seedConfig(data.path());
        QString token;
        {
            App a(full_.path(), data.path());
            QVERIFY(phoneOf(a));
            QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kPairing)));   // a person at the wall
            Phone phone(localUrl(a));
            QJsonObject paired;
            QCOMPARE(pair(a, phone, QStringLiteral("جوال الإمام"), &paired), QStringLiteral("auth.paired"));
            token = paired.value(QStringLiteral("deviceToken")).toString();
            a.win().overlays()->closeTop();

            QCOMPARE(phone.ask(QStringLiteral("announcement.set"), {{"text", "مجلس عزاء الليلة"}}), QStringLiteral("ack"));
            QCOMPARE(a.wall().state().announcement, QStringLiteral("مجلس عزاء الليلة"));   // painted from this state
            // the city table has been read in the background since the pairing; until it is ready the search answers busy (retryAfterSec 2)
            QTRY_VERIFY_WITH_TIMEOUT(a.integration->phone()->cities().isLoaded(), 120000);
            QJsonObject found;
            QCOMPARE(phone.ask(QStringLiteral("location.searchCities"), {{"query", "كربلاء"}, {"limit", 5}}, &found), QStringLiteral("location.cities"));
            QVERIFY(a.integration->phone()->cities().isLoaded());
            const QJsonObject city = found.value(QStringLiteral("items")).toArray().first().toObject();
            const QString nextTime = a.wall().state().nextTime;
            QCOMPARE(phone.ask(QStringLiteral("location.setCity"), {{"cityId", city.value(QStringLiteral("cityId"))}, {"confirmFar", true}}), QStringLiteral("ack"));
            QVERIFY(a.wall().state().locationName.contains(QStringLiteral("كربلاء")));
            QTRY_COMPARE(phone.dashboard().value(QStringLiteral("location")).toObject().value(QStringLiteral("cityId")), city.value(QStringLiteral("cityId")));
            // a deck on the big screen
            QJsonObject page;
            QCOMPARE(phone.ask(QStringLiteral("library.browse"), {{"kind", "dua"}, {"offset", 0}, {"limit", 5}}, &page), QStringLiteral("library.result"));
            const QJsonObject deck = page.value(QStringLiteral("items")).toArray().first().toObject();
            QCOMPARE(phone.ask(QStringLiteral("library.open"), {{"kind", deck.value(QStringLiteral("kind"))}, {"id", deck.value(QStringLiteral("id"))}}), QStringLiteral("ack"));
            QTRY_VERIFY(a.win().overlays()->isOpen(QString::fromLatin1(shell::ids::kSlideshow)));
            QTRY_COMPARE(phone.last(QStringLiteral("state.slideshow")).value(QStringLiteral("slideshow")).toObject().value(QStringLiteral("active")).toBool(), true);
            QCOMPARE(phone.ask(QStringLiteral("slideshow.close")), QStringLiteral("ack"));
            QTRY_VERIFY(!a.win().overlays()->isOpen(QString::fromLatin1(shell::ids::kSlideshow)));
            QCOMPARE(phone.schemaErrors, QStringList());
            QCOMPARE(a.integration->phone()->server().stats().outgoingInvalid, quint64(0));
            a.win().quitNow(0);
        }
        App next(full_.path(), data.path());
        QVERIFY(phoneOf(next));
        QCOMPARE(next.wall().state().announcement, QStringLiteral("مجلس عزاء الليلة"));
        Phone phone(localUrl(next));
        QVERIFY(phone.connected());
        QCOMPARE(phone.ask(QStringLiteral("auth.resume"), {{"deviceToken", token}}), QStringLiteral("auth.ok"));
        QTRY_COMPARE(phone.dashboard().value(QStringLiteral("announcement")).toObject().value(QStringLiteral("text")).toString(), QStringLiteral("مجلس عزاء الليلة"));
        QCOMPARE(phone.ask(QStringLiteral("tracker.open")), QStringLiteral("ack"));
        QTRY_VERIFY(next.win().overlays()->isOpen(QString::fromLatin1(shell::ids::kTracker)));
        QVERIFY(!pairingHub(next)->backend()->state().open);   // it came back without pairing
    }
};

QTEST_MAIN(TestIntRemote)
#include "test_int_remote.moc"
