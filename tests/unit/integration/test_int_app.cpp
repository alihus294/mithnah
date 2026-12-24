// The composed application (AppRuntime + Integration + the real features) on the offscreen platform with the real content: healthy exactly
// once and never with a part of the content missing, quit, the shared time source, the restore warning on the wall, the legacy import.
#include <QtTest>

#include <QTemporaryDir>

#include "app_fixture.h"
#include "config/region_profile.h"
#include "integration/update_controller.h"
#include "launcher/client/exit_codes.h"
#include "text/arabic_digits.h"
#include "update/staging.h"
#include "update/http_client.h"
#include "update/update_errors.h"
#include "mithnah/version.h"
#include "../update/update_test_support.h"
#include "integration/strings_ar.h"
#include "settings/settings_overlay.h"
#include "settings/time_confirm.h"
#include "place_confirm/confirm_overlay.h"
#include "place_confirm/strings_ar.h"
#include "onboarding/hub.h"
#include "onboarding/location_overlay.h"
#include "tracker/tracker_overlay.h"
#include "library/library_service.h"
#include "library/library_dialogs.h"
#include "library/library_overlay.h"
#include "shell/overlay_manager.h"
#include "shell/power_events.h"
#include "wall/prayer_instants.h"
#include "wall/wall_strings.h"
#include "settings/restore_marker.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "wall/prayer_instants.h"
#include "wall/wall_widget.h"

using namespace mithnah;
using namespace mithnah::integration;
using namespace testutil;

/// A feed served from memory: url -> body (200, whole body; no ranges needed for packages read in one go).
struct MemoryFeed final : update::HttpClient {
    std::shared_ptr<QMap<QString, QByteArray>> files;
    explicit MemoryFeed(std::shared_ptr<QMap<QString, QByteArray>> f) : files(std::move(f)) {}
    common::Result<void> get(const update::HttpGet& request, update::HttpSink& sink) override {
        if (!files) return common::Error{update::errors::kTransport, "offline"};
        update::HttpResponseHead head;
        const auto it = files->constFind(request.url);
        head.status = it == files->constEnd() ? 404 : 200;
        const QByteArray body = it == files->constEnd() ? QByteArray() : *it;
        head.contentLength = body.size();
        if (!sink.onHead(head)) return common::Error{update::errors::kCancelled, "cancelled"};
        if (!body.isEmpty() && !sink.onData(body.constData(), static_cast<size_t>(body.size()))) return common::Error{update::errors::kCancelled, "cancelled"};
        return {};
    }
};

namespace {

/// Options of a wall that runs `installed`, whose monotonic running time is the test's (D8).
App::Options optionsRunning(const Version& installed, std::shared_ptr<std::int64_t> wallOnMs) {
    App::Options o = App::defaults();
    o.integration.update.installed = installed;
    o.integration.update.monotonicMs = [wallOnMs] { return *wallOnMs; };
    return o;
}

}  // namespace

class TestIntApp : public QObject {
    Q_OBJECT
    QTemporaryDir full_;

private slots:
    void initTestCase() {
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/data"), full_.path() + QStringLiteral("/data"));
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), full_.path() + QStringLiteral("/tz"));
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_INT_PACK), full_.filePath(QStringLiteral("content.pack"))));
    }

    /// The app as shipped judges a set clock (ruling 859 A(3)); the fixture leaves it off unless a test turns it on (M-J plan, the record of Phase 1).
    static App::Options judging() {
        App::Options o = App::defaults();
        o.judgesJumps = true;
        return o;
    }
    static QString appLog(const QTemporaryDir& data) { return QString::fromUtf8(readAll(data.filePath(QStringLiteral("logs/mithnah.log")))); }

    /// A phone's time is confirmed at the wall.
    static void confirmTime(App& a, std::int64_t utcMs) {
        time::TimeSource* source = a.integration->timeSource();
        QVERIFY(source);
        QVERIFY(source->confirmProposal(source->proposeFromPhone(common::UtcMs{utcMs}).id).ok());
        QCOMPARE(source->read().utc.ms, utcMs);
    }
    /// The night window with a weekly restart due (`staged` false: exit 76) or an update staged (true: exit 75), nothing open yet.
    /// `now`: what Windows' clock says.
    std::unique_ptr<App> nightApp(const QString& data, const QString& install, bool staged, std::int64_t now = kNow + 52200000) {
        seedConfig(data);
        if (staged) {
            const QByteArray exe("new mithnah.exe");
            const QString mup = install + QStringLiteral("/p.mup");
            update::test::writePackage(mup, update::test::manifestObject(QStringLiteral("99.0.0"), QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)}),
                                       {{QStringLiteral("app/mithnah.exe"), exe}});
            update::VerifyContext ctx;
            ctx.trusted = update::test::trustA();
            ctx.installed = currentVersion();
            if (!QDir().mkpath(install + QStringLiteral("/update")) || !update::stagePackage(mup, ctx, install + QStringLiteral("/update")).ok()) return nullptr;
        }
        App::Options o = App::defaults();
        o.now = now;   // the default: 2026-12-12 23:30 UTC = 02:30 at +3: inside the night window, far from any prayer
        o.integration.update.installRoot = install;
        o.integration.update.trusted = update::test::trustA();
        o.integration.update.monotonicMs = [staged] { return staged ? std::int64_t(1000) : std::int64_t(8) * 86400000; };   // the run's own uptime
        return std::make_unique<App>(full_.path(), data, std::move(o));
    }
    /// Opens `screen` the way the operator would get it on the wall; the quit dialog through the window, the slideshow through a deck.
    static bool openScreen(App& a, const QString& screen) {
        if (screen == QLatin1String(shell::ids::kQuit)) {
            a.win().requestQuit();
        } else if (screen == QLatin1String(shell::ids::kSlideshow)) {
            library::LibraryService* lib = library::LibraryService::find(&a.win());
            if (!lib) return false;
            lib->ensureLoaded();
            const auto rows = lib->rows(0, QString());
            if (rows.isEmpty() || !lib->open(rows.first()).ok()) return false;
        } else if (screen == QLatin1String(place_confirm::ids::kPlaceConfirm)) {
            // the wall's question about a location a phone sent (rulings 193, 202); test_int_remote opens it from a real phone
            a.win().overlays()->open(new place_confirm::ConfirmOverlay(a.rt->host(), place_confirm::Card(), place_confirm::DefaultFocus::No));
        } else if (!a.win().overlays()->open(screen)) {
            return false;
        }
        return a.win().overlays()->isOpen(screen);
    }
    static void addScreenRows(const std::vector<const char*>& ids) {
        for (const char* id : ids) {
            QTest::newRow(qPrintable(QStringLiteral("%1: weekly restart").arg(QLatin1String(id)))) << QString::fromLatin1(id) << false;
            QTest::newRow(qPrintable(QStringLiteral("%1: staged update").arg(QLatin1String(id)))) << QString::fromLatin1(id) << true;
        }
    }

    /// Ruling 141 (CR-2 B2), rows of ruling 147: the weekly restart and the arming wait while anything is open at the wall; with nothing
    /// open the same quiet moment goes ahead.
    void noRestartWhileTheOperatorIsAtTheWall_data() {
        QTest::addColumn<QString>("screen");
        QTest::addColumn<bool>("staged");
        QTest::newRow("nothing open: weekly restart") << QString() << false;
        QTest::newRow("nothing open: staged update") << QString() << true;
        addScreenRows({shell::ids::kSettings, shell::ids::kLibrary, shell::ids::kPairing, shell::ids::kTracker, shell::ids::kQuit, shell::ids::kSlideshow,
                       settings::dialog_ids::kTimeConfirm, place_confirm::ids::kPlaceConfirm});
    }
    void noRestartWhileTheOperatorIsAtTheWall() {
        QFETCH(QString, screen);
        QFETCH(bool, staged);
        QTemporaryDir data, install;
        auto app = nightApp(data.path(), install.path(), staged);
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        if (!screen.isEmpty()) QVERIFY(openScreen(a, screen));
        const int code = staged ? mithnah::launcher::kExitApplyUpdate : mithnah::launcher::kExitRestart;
        QTRY_VERIFY(a.integration->phone());
        QVERIFY(!a.integration->phone()->restarting());   // ruling 142: not before
        a.integration->updates()->tick();
        if (screen.isEmpty()) {
            QCOMPARE(a.exits, std::vector<int>{code});
            QVERIFY(a.integration->phone()->restarting());   // from the arming on, the phone is told the screen is restarting
            // and the app log says why the app went away (it keeps warnings and above only)
            const QByteArray log = readAll(data.filePath(QStringLiteral("logs/mithnah.log")));
            QVERIFY2(log.contains(staged ? QByteArray("armed 99.0.0") : QByteArray("weekly restart: exit 76")), log.right(400).constData());
            if (staged) QVERIFY(log.contains("exit 75"));
            return;
        }
        QCOMPARE(a.exits, std::vector<int>());
        QVERIFY(!QFile::exists(install.filePath(QStringLiteral("update/armed"))));
        // closed again, the same window goes ahead at the next tick
        a.win().overlays()->closeTop();
        QTRY_COMPARE(a.win().overlays()->count(), 0);
        QVERIFY(!a.rt->state().slideshow().active());
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>{code});
    }

    /// D12, the wiring: which real screens count as "only the settings". Their own file chooser does; a slideshow under them does not, and the
    /// tracker and the prayer window say "after the prayer". Without a launcher it says that it cannot install here, and offers no button (ruling 725).
    /// On c9e4346 the status has no such answer and the row keeps its button.
    void theSettingsSayWhatTheUpdateWaitsFor_data() {
        using W = settings::UpdateStatus::Wait;
        QTest::addColumn<QString>("under");
        QTest::addColumn<QString>("other");
        QTest::addColumn<int>("wait");
        QTest::newRow("the settings") << QString() << QString() << int(W::CloseSettings);
        QTest::newRow("their file chooser") << QString() << QStringLiteral("files") << int(W::CloseSettings);
        QTest::newRow("over a slideshow") << QString::fromLatin1(shell::ids::kSlideshow) << QString() << int(W::None);
        QTest::newRow("over the tracker") << QString::fromLatin1(shell::ids::kTracker) << QString() << int(W::AfterPrayer);
        QTest::newRow("near a prayer") << QString() << QStringLiteral("prayer") << int(W::AfterPrayer);
        QTest::newRow("no launcher") << QString() << QStringLiteral("no launcher") << int(W::NotHere);   // ruling 725; before: None, with the button
    }
    void theSettingsSayWhatTheUpdateWaitsFor() {
        using W = settings::UpdateStatus::Wait;
        QFETCH(QString, under);
        QFETCH(QString, other);
        QFETCH(int, wait);
        QTemporaryDir data, install;
        auto app = nightApp(data.path(), install.path(), /*staged=*/true);
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        if (!under.isEmpty()) QVERIFY(openScreen(a, under));
        const QString id = QString::fromLatin1(shell::ids::kSettings);
        QVERIFY(openScreen(a, id));
        if (!under.isEmpty()) QVERIFY(a.win().overlays()->isOpen(under));
        auto* s = qobject_cast<settings::SettingsOverlay*>(a.win().overlays()->find(id));
        QVERIFY(s);
        if (other == QLatin1String("files")) {
            s->setTab(settings::Tab::Basics);
            s->activateRow(QStringLiteral("logo.choose"));
            QVERIFY(a.win().overlays()->isOpen(QString::fromLatin1(settings::dialog_ids::kFiles)));
        } else if (other == QLatin1String("prayer")) {
            const auto day = wall::prayerDayFor(a.rt->config().config(), a.wall().data(), common::CivilDate{2026, 12, 13}).day;
            QVERIFY(day);
            a.clock.advanceMs(day->dhuhr.ms - a.clock.nowUtc().ms);
            QVERIFY(a.integration->updates()->insidePrayerWindowNow());
        } else if (!other.isEmpty()) {
            a.launcher->present = false;
        }
        a.integration->updates()->installNow();
        QCOMPARE(int(a.integration->updates()->status().wait), wait);
        QCOMPARE(a.exits, std::vector<int>());
        s->setTab(settings::Tab::Advanced);
        QCOMPARE(s->model()->findRow(QStringLiteral("update.wait")) != nullptr, wait != int(W::None));
        QCOMPARE(s->model()->findRow(QStringLiteral("update.install")) != nullptr, wait == int(W::None));
    }

    /// Ruling 655: an update staged 49 hours ago goes in the morning, between the prayers, when the only thing wrong is Windows' zone: a wall
    /// switched off every night must still be updated. With the time in Doubt it waits for the night window (ruling 642).
    /// Before ruling 655 the zone row stays; before ruling 642 the Doubt row exits with 75.
    void theGraceNeedsATimeThatIsNotInDoubt_data() {
        QTest::addColumn<bool>("zoneOnly");
        QTest::newRow("only another zone in Windows") << true;
        QTest::newRow("a clock that went back") << false;
    }
    void theGraceNeedsATimeThatIsNotInDoubt() {
        QFETCH(bool, zoneOnly);
        QTemporaryDir data, install;
        const std::int64_t hour = 3600000;
        const std::int64_t now = kNow - 3 * hour;   // 09:00 at +3
        UpdateLedger ledger;
        ledger.version = QStringLiteral("99.0.0");
        ledger.stagedAtMs = now - (zoneOnly ? 48 : 50) * hour;
        ledger.stagedVersion = QStringLiteral("99.0.0");   // ruling 672: the stamp names the version staged (renderLedger writes the key)
        writeAll(data.filePath(QStringLiteral("update-state.json")), renderLedger(ledger));
        auto app = nightApp(data.path(), install.path(), /*staged=*/true, now);
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QCOMPARE(a.integration->updates()->ledger().stagedAtMs, ledger.stagedAtMs);
        if (zoneOnly) a.clock.setOsOffsetSeconds(14400);   // Windows shows 10:00, and the wall with it: 49 hours
        else a.clock.advanceMs(-hour);                     // 08:00, before a time already shown: 49 hours
        QCOMPARE(a.integration->timeSource()->read().warnings, unsigned(zoneOnly ? time::kTimeWarningOsOffsetDisagrees : time::kTimeWarningBeforeLastSeen));
        a.integration->updates()->tick();
        QCOMPARE(a.exits, zoneOnly ? std::vector<int>{mithnah::launcher::kExitApplyUpdate} : std::vector<int>());
    }

    /// R9 (ruling 641, the gate line of 1.0.3): with the PC's clock before this app's build, "02:30" may be any hour of the real day. Neither the
    /// update nor the weekly restart goes by itself, and the log says why. Once Windows' clock is right, the next night window goes ahead.
    /// Before the change: the first tick exits with 75, or 76.
    void anUnsetClockNeverRestartsTheWallByItself_data() {
        QTest::addColumn<bool>("staged");
        QTest::newRow("staged update") << true;
        QTest::newRow("weekly restart") << false;
    }
    void anUnsetClockNeverRestartsTheWallByItself() {
        QFETCH(bool, staged);
        QTemporaryDir data, install;
        const std::int64_t twentyDays = 20LL * 86400000;
        auto app = nightApp(data.path(), install.path(), staged, kNow + 52200000 - twentyDays);   // 02:30 at +3, before kBuild
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QCOMPARE(a.integration->timeSource()->read().warnings, unsigned(time::kTimeWarningBeforeBuild));
        if (staged) QCOMPARE(int(a.integration->updates()->status().wait), int(settings::UpdateStatus::Wait::ClockUnset));   // and the settings say why
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());
        const QByteArray log = readAll(data.filePath(QStringLiteral("logs/mithnah.log")));
        QVERIFY2(log.contains(staged ? "waiting 99.0.0 (scheduled): clock_unset" : "weekly restart waiting: clock_unset"), log.right(400).constData());
        a.clock.advanceMs(twentyDays);   // somebody sets Windows' clock: 02:30 of the right day
        QCOMPARE(a.integration->timeSource()->read().warnings, unsigned(time::kTimeWarningNone));
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>{staged ? mithnah::launcher::kExitApplyUpdate : mithnah::launcher::kExitRestart});
    }
    /// Ruling 567 A1: Windows' clock is before the build (a dead battery) and a phone's time was confirmed at the wall. The time shown is right, but a
    /// restart would lose it, and the wall would come back with no prayer times before fajr: at 02:30 neither the update nor the weekly restart goes by
    /// itself. A person's own request does; and once Windows itself is right there is nothing to lose.
    /// On d03e282 with l103-t merged: the first tick exits with 75 / 76.
    void aConfirmedPhoneTimeOverADeadBatteryNeverArmsByItself_data() {
        QTest::addColumn<bool>("staged");
        QTest::addColumn<bool>("asked");
        QTest::newRow("staged update, then Windows is put right") << true << false;
        QTest::newRow("staged update, then somebody asks") << true << true;
        QTest::newRow("weekly restart") << false << false;
    }
    void aConfirmedPhoneTimeOverADeadBatteryNeverArmsByItself() {
        QFETCH(bool, staged);
        QFETCH(bool, asked);
        QTemporaryDir data, install;
        const common::UtcMs night{kNow + 52200000};   // 02:30 at +3
        auto app = nightApp(data.path(), install.path(), staged, night.ms - 20LL * 86400000);
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        time::TimeSource& source = *a.integration->timeSource();
        QVERIFY(source.confirmProposal(source.proposeFromPhone(night).id).ok());
        const time::TimeReading shown = source.read();
        QCOMPARE(shown.utc.ms, night.ms);
        QVERIFY(time::trustOf(shown.warnings) == time::TimeTrust::Trusted);
        QVERIFY(shown.lostAtRestart);
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());
        const QByteArray log = readAll(data.filePath(QStringLiteral("logs/mithnah.log")));
        QVERIFY2(log.contains(staged ? "waiting 99.0.0 (scheduled): clock_lost_at_restart" : "weekly restart waiting: clock_lost_at_restart"), log.right(400).constData());
        if (staged) QCOMPARE(int(a.integration->updates()->status().wait), int(settings::UpdateStatus::Wait::ClockLostAtRestart));
        if (asked) {
            a.integration->updates()->installNow();
        } else {
            a.clock.setUtc(night);
            const time::TimeReading windows = source.read();
            QVERIFY(!windows.lostAtRestart);
            QVERIFY(time::trustOf(windows.warnings) == time::TimeTrust::Doubt);   // the phone's time has ended, and the wall asks: the night works (ruling 641)
            a.integration->updates()->tick();
        }
        QCOMPARE(a.exits, std::vector<int>{staged ? mithnah::launcher::kExitApplyUpdate : mithnah::launcher::kExitRestart});
    }
    /// Ruling 750: the settings' line follows the wall's own look at the time, which comes at once when a phone's time is confirmed; not the update's
    /// minute. On 5dc2b6e: it changes only at the next tick of the updates.
    void theLineFollowsTheWallsTime() {
        using W = settings::UpdateStatus::Wait;
        QTemporaryDir data, install;
        const common::UtcMs night{kNow + 52200000};
        auto app = nightApp(data.path(), install.path(), /*staged=*/true, night.ms - 20LL * 86400000);
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        const auto wait = [&] { return int(a.integration->updates()->status().wait); };
        QCOMPARE(wait(), int(W::ClockUnset));
        time::TimeSource& source = *a.integration->timeSource();
        QVERIFY(source.confirmProposal(source.proposeFromPhone(common::plusMs(night, 5 * 60000)).id).ok());
        a.wall().tick();   // as PhoneTime does after a confirmation
        QCOMPARE(wait(), int(W::ClockLostAtRestart));
        a.clock.setUtc(night);   // Windows is put right, and the wall looks
        a.wall().tick();
        QCOMPARE(wait(), int(W::None));
        QCOMPARE(a.exits, std::vector<int>());   // a look at the time never installs
    }
    /// Ruling 724: both at once. The confirmed time could not be saved (a newer app's time file), so a restart would lose it; then Windows' clock falls
    /// before the build. The wall says that the time is not set, which must be mended first, and no prayer of that wrong date holds a request back.
    /// A guard for the order in quietNow: red if lostAtRestart were asked first.
    void anUnsetClockIsNamedBeforeATimeThatWouldBeLost() {
        QTemporaryDir data, install;
        writeAll(data.filePath(QStringLiteral("time.json")), R"({"schema":99,"future":true})");
        const common::UtcMs night{kNow + 52200000};
        auto app = nightApp(data.path(), install.path(), /*staged=*/true, night.ms);
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        time::TimeSource& source = *a.integration->timeSource();
        QVERIFY(source.confirmProposal(source.proposeFromPhone(common::plusMs(night, 25 * 60000)).id).ok());
        QVERIFY(source.read().lostAtRestart);
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());
        QCOMPARE(int(a.integration->updates()->status().wait), int(settings::UpdateStatus::Wait::ClockLostAtRestart));
        a.clock.setUtc(common::plusMs(night, -20LL * 86400000));
        const time::TimeReading shown = source.read();
        QVERIFY(time::trustOf(shown.warnings) == time::TimeTrust::Unset);
        QVERIFY(shown.lostAtRestart);
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());
        QCOMPARE(int(a.integration->updates()->status().wait), int(settings::UpdateStatus::Wait::ClockUnset));
        const auto day = wall::prayerDayFor(a.rt->config().config(), a.wall().data(), shown.wall.date).day;
        QVERIFY(day);
        a.clock.advanceMs(day->dhuhr.ms - shown.utc.ms);
        QVERIFY(!a.integration->updates()->insidePrayerWindowNow());
        a.integration->updates()->installNow();
        QCOMPARE(a.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// Ruling 567 A4: the person at the wall knows whether it is prayer time, and the wrong date does not: "install now" goes ahead at the dhuhr of
    /// that date. Before the change: it waits with near_prayer.
    void anUnsetClockLetsTheOperatorInstall() {
        QTemporaryDir data, install;
        auto app = nightApp(data.path(), install.path(), /*staged=*/true, kNow + 52200000 - 20LL * 86400000);
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        const common::CivilDate today = a.integration->timeSource()->read().wall.date;
        const auto day = wall::prayerDayFor(a.rt->config().config(), a.wall().data(), today).day;
        QVERIFY(day);
        a.clock.advanceMs(day->dhuhr.ms - a.clock.nowUtc().ms);
        QCOMPARE(a.integration->timeSource()->read().warnings, unsigned(time::kTimeWarningBeforeBuild));
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());
        a.integration->updates()->installNow();
        QCOMPARE(a.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }
    /// Ruling 641: a time in Doubt, and Windows' zone differing from the mosque's, hold nothing back: the night window works on the time shown.
    /// Guards: green before the change too.
    void aTimeInDoubtStillHasItsNight_data() {
        QTest::addColumn<bool>("zoneOnly");
        QTest::newRow("only another zone in Windows") << true;
        QTest::newRow("a clock that went back") << false;
    }
    void aTimeInDoubtStillHasItsNight() {
        QFETCH(bool, zoneOnly);
        QTemporaryDir data, install;
        const std::int64_t minute = 60000;
        auto app = nightApp(data.path(), install.path(), /*staged=*/true, kNow + 52200000 + (zoneOnly ? -15 : 45) * minute);   // 02:15 or 03:15
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        if (zoneOnly) a.clock.setOsOffsetSeconds(14400);   // the wall shows 03:15
        else a.clock.advanceMs(-60 * minute);              // 02:15, before a time already shown
        QCOMPARE(a.integration->timeSource()->read().warnings, unsigned(zoneOnly ? time::kTimeWarningOsOffsetDisagrees : time::kTimeWarningBeforeLastSeen));
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>{mithnah::launcher::kExitApplyUpdate});
    }

    /// Rulings 606 and 626: the quiet window and the prayer guard are decided on the time the wall shows, never on Windows' own.
    /// A pin: it passed before the change too, and keeps it from being lost.
    void theNightIsTheWallsNightNotWindows_data() {
        QTest::addColumn<bool>("staged");
        QTest::newRow("weekly restart") << false;
        QTest::newRow("staged update") << true;
    }
    void theNightIsTheWallsNightNotWindows() {
        QFETCH(bool, staged);
        const std::vector<int> goes{staged ? mithnah::launcher::kExitApplyUpdate : mithnah::launcher::kExitRestart};
        {   // Windows says ten in the morning; it is 02:30 of the next night on the wall
            QTemporaryDir data, install;
            auto app = nightApp(data.path(), install.path(), staged, kNow - 2 * 3600000LL);
            QVERIFY(app);
            QVERIFY(app->settled());
            QTRY_VERIFY(app->integration->updates());
            app->integration->updates()->tick();
            QCOMPARE(app->exits, std::vector<int>());
            confirmTime(*app, kNow + 52200000);
            app->integration->updates()->tick();
            QCOMPARE(app->exits, goes);
        }
        {   // Windows says 02:30; it is ten in the morning on the wall
            QTemporaryDir data, install;
            auto app = nightApp(data.path(), install.path(), staged);
            QVERIFY(app);
            QVERIFY(app->settled());
            QTRY_VERIFY(app->integration->updates());
            confirmTime(*app, kNow + 52200000 + 27000000);
            app->integration->updates()->tick();
            QCOMPARE(app->exits, std::vector<int>());
        }
    }
    /// A pin: it passed before the change too, and keeps it from being lost.
    void thePrayerGuardIsTheWallsDay() {
        QTemporaryDir data, install;
        auto app = nightApp(data.path(), install.path(), false);   // Windows: 02:30 of a December night, hours before fajr
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        // a June night whose fajr falls inside the window: five minutes before it the restart waits, forty minutes before it goes
        std::optional<common::UtcMs> fajr;
        for (int d = 1; d <= 30 && !fajr; ++d) {
            const auto day = wall::prayerDayFor(a.rt->config().config(), a.wall().data(), common::CivilDate{2027, 6, d}).day;
            if (!day) continue;
            const common::CivilDateTime w = a.integration->timeSource()->zone().wallAt(day->fajr);
            if (w.hour * 60 + w.minute >= 2 * 60 + 45 && w.hour * 60 + w.minute <= 3 * 60 + 35) fajr = day->fajr;
        }
        QVERIFY2(fajr.has_value(), "no June fajr between 02:45 and 03:35 at the build's default place");
        confirmTime(a, fajr->ms - 5 * 60000);
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());
        confirmTime(a, fajr->ms - 40 * 60000);   // the same night, still inside the window
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>{mithnah::launcher::kExitRestart});
    }

    /// Ruling 146: a panel left open at night is closed after its idle time (10 minutes; the slideshow and the tracker after 3 hours) and
    /// the next tick of the same window arms (exit 75) or restarts (exit 76).
    void theIdleCloseLetsTheNightGoAhead_data() {
        QTest::addColumn<QString>("screen");
        QTest::addColumn<bool>("staged");
        addScreenRows({shell::ids::kSettings, shell::ids::kSlideshow, settings::dialog_ids::kTimeConfirm});
    }
    void theIdleCloseLetsTheNightGoAhead() {
        QFETCH(QString, screen);
        QFETCH(bool, staged);
        QTemporaryDir data, install;
        auto app = nightApp(data.path(), install.path(), staged);
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        QSignalSpy idleClosed(&ov, &shell::OverlayManager::idleClosed);
        QVERIFY(openScreen(a, screen));
        const qint64 idle = screen == QLatin1String(shell::ids::kSlideshow) ? ov.idlePolicy().wallContentMs : ov.idlePolicy().panelMs;
        QCOMPARE(ov.idleTimeoutFor(ov.find(screen)), idle);
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());   // left open: it holds the night off
        *clock += idle - 1;
        ov.idleCheck();
        QVERIFY(ov.isOpen(screen));              // not yet
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>());
        *clock += 1;
        ov.idleCheck();
        QTRY_COMPARE(ov.count(), 0);
        QCOMPARE(idleClosed.count(), 1);
        QCOMPARE(idleClosed.first().first().toString(), screen);
        QVERIFY(!a.rt->state().slideshow().active());
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>{staged ? mithnah::launcher::kExitApplyUpdate : mithnah::launcher::kExitRestart});
    }

    /// Rulings 146-147: the custom-content editor with unsaved text never closes itself, so the night waits for as long as it is open;
    /// once the text is gone it closes like any panel and the same window goes ahead.
    void anUnsavedEditorKeepsTheNightWaiting_data() {
        QTest::addColumn<bool>("staged");
        QTest::newRow("weekly restart") << false;
        QTest::newRow("staged update") << true;
    }
    void anUnsavedEditorKeepsTheNightWaiting() {
        QFETCH(bool, staged);
        QTemporaryDir data, install;
        auto app = nightApp(data.path(), install.path(), staged);
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        shell::OverlayManager& ov = *a.win().overlays();
        auto clock = std::make_shared<qint64>(1000);
        ov.setIdleClock([clock] { return *clock; });
        QVERIFY(openScreen(a, QString::fromLatin1(shell::ids::kLibrary)));
        auto* lib = qobject_cast<library::LibraryOverlay*>(ov.find(QString::fromLatin1(shell::ids::kLibrary)));
        QVERIFY(lib);
        lib->addNew();
        auto* ed = qobject_cast<library::CustomEditorOverlay*>(ov.top());
        QVERIFY(ed);
        const QString dua = QString::fromUtf8("\xd8\xa7\xd9\x84\xd9\x84\xd9\x87\xd9\x85");
        ed->bodyEdit()->setPlainText(dua);
        QVERIFY(ed->hasUnsavedText());
        for (int i = 0; i < 6; ++i) {   // a whole night with the typed text on the screen
            *clock += ov.idlePolicy().wallContentMs;
            ov.idleCheck();
            QCOMPARE(ov.top(), ed);
            QCOMPARE(ed->bodyEdit()->toPlainText(), dua);
            a.integration->updates()->tick();
            QCOMPARE(a.exits, std::vector<int>());
        }
        ed->bodyEdit()->clear();   // nothing left to lose
        QVERIFY(!ed->hasUnsavedText());
        *clock += ov.idlePolicy().panelMs + ov.idlePolicy().retryMs;
        ov.idleCheck();
        QTRY_COMPARE(ov.count(), 0);
        a.integration->updates()->tick();
        QCOMPARE(a.exits, std::vector<int>{staged ? mithnah::launcher::kExitApplyUpdate : mithnah::launcher::kExitRestart});
    }

    /// Every update check is one line in the app log: who asked, what the feed offered, what was done and why (support and the acceptance
    /// steps prove from it what happened). Nothing on the screen changes.
    void everyUpdateCheckIsLogged_data() {
        QTest::addColumn<QString>("offer");     // the feed's version; "current" = this build's own; empty = offline
        QTest::addColumn<bool>("markedBad");
        QTest::addColumn<bool>("otherKey");
        QTest::addColumn<QString>("expected");  // what the line must hold
        QTest::newRow("newer: staged") << QStringLiteral("99.0.0") << false << false << QStringLiteral("offered=99.0.0 result=staged package=full");
        QTest::newRow("marked bad: skipped") << QStringLiteral("99.0.0") << true << false << QStringLiteral("offered=99.0.0 result=skipped code=update.no_package why=\"newest version is marked bad\"");
        QTest::newRow("same version: skipped") << QStringLiteral("current") << false << false << QStringLiteral("result=skipped code=update.no_package why=\"no newer version\"");
        QTest::newRow("signed with another key: failed") << QStringLiteral("99.0.0") << false << true << QStringLiteral("offered=- result=failed code=update.bad_signature");
        QTest::newRow("offline: failed") << QString() << false << false << QStringLiteral("offered=- result=failed code=update.transport");
    }
    void everyUpdateCheckIsLogged() {
        QFETCH(QString, offer);
        QFETCH(bool, markedBad);
        QFETCH(bool, otherKey);
        QFETCH(QString, expected);
        if (offer == QLatin1String("current")) offer = QString::fromLatin1(versionString());
        QTemporaryDir data, install;
        seedConfig(data.path());
        const QString base = QStringLiteral("https://feed.test/");
        auto files = std::make_shared<QMap<QString, QByteArray>>();
        if (!offer.isEmpty()) {
            const QByteArray exe("new mithnah.exe");
            const QString mup = install.filePath(QStringLiteral("p.mup"));
            update::test::writePackage(mup, update::test::manifestObject(offer, QJsonArray{update::test::fileEntry(QStringLiteral("app/mithnah.exe"), exe)}),
                                       {{QStringLiteral("app/mithnah.exe"), exe}});
            const QByteArray bytes = update::test::readAll(mup);
            const QJsonObject doc{{"format", 1}, {"product", "mithnah"}, {"version", offer},
                                  {"packages", QJsonArray{QJsonObject{{"kind", "full"}, {"url", base + QStringLiteral("full.mup")}, {"size", bytes.size()},
                                                                      {"sha512", QString::fromLatin1(update::test::sha512Hex(bytes))}}}}};
            const QByteArray json = update::test::toJson(doc);
            files->insert(base + QStringLiteral("latest.json"), json);
            files->insert(base + QStringLiteral("latest.json.sig"), update::test::ed25519Sign(update::test::testSeed(otherKey ? "test-key-b" : "test-key-a"), json));
            files->insert(base + QStringLiteral("full.mup"), bytes);
        }
        if (markedBad) {
            QVERIFY(QDir().mkpath(install.filePath(QStringLiteral("update"))));
            writeAll(install.filePath(QStringLiteral("update/bad-versions.txt")), "mithnah-bad-versions 1\n" + offer.toLatin1() + "\n");
        }
        App::Options o = App::defaults();
        o.integration.update.installRoot = install.path();
        o.integration.update.trusted = update::test::trustA();
        o.integration.update.feedUrl = base + QStringLiteral("latest.json");
        o.integration.update.http = [files, offline = offer.isEmpty()] {
            return std::unique_ptr<update::HttpClient>(new MemoryFeed(offline ? nullptr : files));
        };
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        const QString log = data.filePath(QStringLiteral("logs/mithnah.log"));
        const QString installed = QStringLiteral("installed=") + QString::fromLatin1(versionString());
        auto line = [&]() -> QString {
            for (const QString& l : QString::fromUtf8(readAll(log)).split(QLatin1Char('\n')))
                if (l.contains(QLatin1String("event=update.check"))) return l;
            return QString();
        };
        QTRY_VERIFY_WITH_TIMEOUT(!line().isEmpty(), 10000);   // the check as the app gets healthy
        const QString first = line();
        QVERIFY2(first.contains(QStringLiteral("event=update.check by=auto ") + installed + QLatin1Char(' ')), qPrintable(first));
        QVERIFY2(first.contains(expected), qPrintable(first));
        QVERIFY2(!first.contains(QLatin1String("https://")), qPrintable(first));   // no address in the line
        // the operator's "check now" is a line of its own
        const int before = QString::fromUtf8(readAll(log)).count(QLatin1String("event=update.check"));
        a.integration->updates()->checkNow();
        QTRY_COMPARE(QString::fromUtf8(readAll(log)).count(QLatin1String("event=update.check")), before + 1);
        QVERIFY(QString::fromUtf8(readAll(log)).contains(QLatin1String("event=update.check by=operator")));
    }

    /// The launcher's verdict on the last update (update\last-result.txt, read once at the start) is in the app log for support.
    void theLaunchersVerdictIsLogged() {
        QTemporaryDir data, install;
        seedConfig(data.path());
        QVERIFY(QDir().mkpath(install.filePath(QStringLiteral("update"))));
        writeAll(install.filePath(QStringLiteral("update/last-result.txt")), "mithnah-update-result 1\nresult rolled-back\nversion 99.0.0\nreason trial.no_healthy\n");
        App::Options o = App::defaults();
        o.integration.update.installRoot = install.path();
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QTRY_VERIFY(!QFile::exists(install.filePath(QStringLiteral("update/last-result.txt"))));   // read once
        const QByteArray log = readAll(data.filePath(QStringLiteral("logs/mithnah.log")));
        QVERIFY2(log.contains("last result 99.0.0 trial.no_healthy"), log.right(400).constData());
    }

    /// Ruling 110: the restore marker shows on the wall at the start and is looked at again whenever the settings close.
    void anUnfinishedRestoreIsOnTheWall() {
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(settings::restoreMarkerPath(data.path()), "");
        App a(full_.path(), data.path());
        QVERIFY(a.settled());
        QVERIFY(a.wall().restoreIncomplete());   // at the start
        auto& overlays = *a.win().overlays();
        QVERIFY(overlays.open(QString::fromLatin1(shell::ids::kSettings)));
        QVERIFY(QFile::remove(settings::restoreMarkerPath(data.path())));   // the restore ran again and finished
        QVERIFY(a.wall().restoreIncomplete());                               // nothing looks while the settings are open
        QVERIFY(overlays.close(QString::fromLatin1(shell::ids::kSettings)));
        QTRY_VERIFY(!a.wall().restoreIncomplete());
        QVERIFY(overlays.open(QString::fromLatin1(shell::ids::kSettings)));
        writeAll(settings::restoreMarkerPath(data.path()), "");               // a restore cut off
        QVERIFY(overlays.close(QString::fromLatin1(shell::ids::kSettings)));
        QTRY_VERIFY(a.wall().restoreIncomplete());
    }
    /// The wall keeps its own copy of the sentence; the two must not drift.
    void theWallSaysWhatTheSettingsSayAboutTheRestore() { QCOMPARE(wall::strings::restoreIncomplete(), settings::restoreIncompleteNotice()); }

    // ---- D8 (ruling 569, plan B4): the last update on the wall. The controller has kept the notice since 31bd9fe; nothing carried it to the wall. ----

    /// The whole way: the ledger of an older version, the first start of a newer one, a restart during the day, the day (counted while the row is drawn: ruling 815) and the
    /// start after it. The wall says "updated" from the first start, in its notice row, and stops after the day, also over a restart.
    /// Before the change: the wall never says it.
    void anUpdateReachesTheWallAndEndsAfterADay() {
        QTemporaryDir data;
        seedConfig(data.path());
        UpdateLedger before;
        before.lastVersion = QStringLiteral("1.0.0");
        writeAll(data.filePath(QStringLiteral("update-state.json")), renderLedger(before));
        auto wallOn = std::make_shared<std::int64_t>(0);
        {   // the first start of 1.1.0
            App a(full_.path(), data.path(), optionsRunning(Version{1, 1, 0}, wallOn));
            QVERIFY(a.settled());
            QTRY_VERIFY(a.integration->updates());
            QCOMPARE(int(a.integration->updates()->notice()), int(UpdateNotice::Updated));
            QTRY_COMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::Updated));
            QCOMPARE(int(wall::noticeRowFor(a.wall().state())), int(wall::NoticeRow::Updated));
            auto* widget = a.win().findChild<wall::WallWidget*>();
            QVERIFY(widget);
            QVERIFY2(!widget->layout().notice.isEmpty(), "the row is in the layout that is painted");
        }
        {   // a power cut during the day: the same note, not a new one, and the day is over only after a whole day of the wall being on
            *wallOn = 0;
            App a(full_.path(), data.path(), optionsRunning(Version{1, 1, 0}, wallOn));
            QVERIFY(a.settled());
            QTRY_VERIFY(a.integration->updates());
            QTRY_COMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::Updated));
            // a look a minute, as the app's own timer makes: a longer gap between two looks is not counted as shown time (ruling 815)
            for (*wallOn = 0; *wallOn <= 23 * 3600 * 1000LL; *wallOn += 60000) a.integration->updates()->tick();
            QCOMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::Updated));
            for (; *wallOn <= 25 * 3600 * 1000LL; *wallOn += 60000) a.integration->updates()->tick();
            QCOMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::None));
            auto* widget = a.win().findChild<wall::WallWidget*>();
            QVERIFY(widget);
            // the line is the default place's alone again, where the place was never set; else there is no line
            QVERIFY(wall::visibleNotice(a.wall().state()) == (a.wall().state().defaultLocation ? wall::NoticeRow::DefaultLocation : wall::NoticeRow::None));
            QCOMPARE(widget->layout().notice.isEmpty(), !a.wall().state().defaultLocation);
        }
        {   // and the start after that one says nothing
            *wallOn = 0;
            App a(full_.path(), data.path(), optionsRunning(Version{1, 1, 0}, wallOn));
            QVERIFY(a.settled());
            QTRY_VERIFY(a.integration->updates());
            QCOMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::None));
        }
    }

    /// 1.0.6: a notice whose time is over does not come back after a power cut, and the settings and the phone say what the wall shows.
    /// Before the change: every start showed the old notice again.
    void anEndedAnnouncementStaysEndedAfterARestart_data() {
        QTest::addColumn<QString>("text");
        QTest::newRow("words") << QStringLiteral("مجلس الفاتحة بعد صلاة المغرب");
        // The wall draws a telephone number with direction marks around it: the text it reports is not the saved one, letter for letter.
        QTest::newRow("a number in groups") << QStringLiteral("مجلس الفاتحة، للتواصل 055 123 4567");
        QTest::newRow("a number with +") << QStringLiteral("مجلس الفاتحة، للتواصل +966551234567");
    }
    void anEndedAnnouncementStaysEndedAfterARestart() {
        QFETCH(QString, text);
        QTemporaryDir data;
        seedConfig(data.path());
        {
            storage::DurableFiles files(storage::platformFileOps());
            common::FakeClock clock{common::UtcMs{kNow}, 10800};
            config::ConfigStore store(files, data.path(), clock);
            store.load();
            QVERIFY(store.update([&text](config::Config& c) {
                c.announcementText = text;
                c.features.announcementBanner = true;
                c.announcementAutoHideSeconds = 2;
            }).ok());
        }
        {
            App a(full_.path(), data.path());
            auto* widget = a.win().findChild<wall::WallWidget*>();
            QVERIFY(widget);
            QCOMPARE(widget->banner().text(), mithnah::text::keepPhoneNumbers(text));
            const int undoBefore = a.rt->config().undoList().size();
            QTRY_VERIFY_WITH_TIMEOUT(!widget->banner().visible(), 10000);
            QVERIFY(!a.rt->config().config().features.announcementBanner);
            QCOMPARE(a.rt->config().undoList().size(), undoBefore);   // «تراجع» does not bring it back
        }
        {
            App a(full_.path(), data.path());
            auto* widget = a.win().findChild<wall::WallWidget*>();
            QVERIFY(widget);
            QVERIFY(!widget->banner().visible());
            QCOMPARE(a.rt->config().config().announcementText, text);
        }
    }

    /// Ruling 815: while something covers the wall (the settings here; any overlay, the slideshow and the questions are the same rule) the note's day stands
    /// still, so that a person who comes to pray the day after has not missed it. Once the wall is uncovered the whole day is still due.
    /// Before the change: gone after 24 hours of the app running, under the settings or not.
    void theNoteDoesNotRunOutWhileSomethingCoversTheWall() {
        QTemporaryDir data;
        seedConfig(data.path());
        UpdateLedger before;
        before.lastVersion = QStringLiteral("1.0.0");
        writeAll(data.filePath(QStringLiteral("update-state.json")), renderLedger(before));
        auto wallOn = std::make_shared<std::int64_t>(0);
        App a(full_.path(), data.path(), optionsRunning(Version{1, 1, 0}, wallOn));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QTRY_COMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::Updated));
        auto& overlays = *a.win().overlays();
        QVERIFY(overlays.open(QString::fromLatin1(shell::ids::kSettings)));
        for (*wallOn = 0; *wallOn <= 30 * 3600 * 1000LL; *wallOn += 60000) a.integration->updates()->tick();   // thirty hours with the settings open
        QCOMPARE(int(a.integration->updates()->notice()), int(UpdateNotice::Updated));
        QCOMPARE(a.integration->updates()->ledger().noticeMinutes, kNoticeMinutes);
        QVERIFY(overlays.close(QString::fromLatin1(shell::ids::kSettings)));
        const std::int64_t from = *wallOn;
        for (; *wallOn < from + 23 * 3600 * 1000LL; *wallOn += 60000) a.integration->updates()->tick();
        QCOMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::Updated));
        for (; *wallOn <= from + 25 * 3600 * 1000LL; *wallOn += 60000) a.integration->updates()->tick();
        QCOMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::None));
    }

    /// Ruling 815, m4: a clean quit saves the shown time that the hourly save has not taken yet, so that a PC used less than an hour a day still ends the note.
    /// The signal is the one the app raises when it quits (QCoreApplication::aboutToQuit), emitted here by hand at the end of the test: the other listeners
    /// in this process are the TimeHub's save (which is harmless on this data folder) and Qt's own; nothing runs after it but the fixture's teardown.
    /// Before the hookup (integration.cpp, startUpdates) the file still says a whole day.
    void aCleanQuitSavesTheShownMinutesOfTheNote() {
        QTemporaryDir data;
        seedConfig(data.path());
        UpdateLedger before;
        before.lastVersion = QStringLiteral("1.0.0");
        const QString ledgerPath = data.filePath(QStringLiteral("update-state.json"));
        writeAll(ledgerPath, renderLedger(before));
        auto wallOn = std::make_shared<std::int64_t>(0);
        App a(full_.path(), data.path(), optionsRunning(Version{1, 1, 0}, wallOn));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QTRY_COMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::Updated));
        for (*wallOn = 0; *wallOn <= 7 * 60000; *wallOn += 60000) a.integration->updates()->tick();   // seven minutes of the row drawn: far from an hour
        const auto onDisk = [&] { return parseLedger(readAll(ledgerPath)); };
        QVERIFY(onDisk().has_value());
        QCOMPARE(onDisk()->noticeMinutes, kNoticeMinutes);   // nothing has taken them yet
        // a private signal in Qt 5 (QPrivateSignal): no test can emit it as a call, the meta object can
        QVERIFY(QMetaObject::invokeMethod(qApp, "aboutToQuit", Qt::DirectConnection));
        QVERIFY(onDisk().has_value());
        QCOMPARE(int(onDisk()->notice), int(UpdateNotice::Updated));
        QCOMPARE(onDisk()->noticeMinutes, kNoticeMinutes - 7);
    }

    /// A rollback, written to the ledger before the old version started, is on the wall at the start, below both restore warnings: an unfinished
    /// restore takes the row and gives it back when it is finished.
    void aRollbackReachesTheWallBelowTheRestoreWarnings() {
        QTemporaryDir data;
        seedConfig(data.path());
        UpdateLedger l;
        l.lastVersion = QStringLiteral("1.0.0");
        l.failedVersion = QStringLiteral("1.1.0");
        l.notice = UpdateNotice::RolledBack;
        l.noticeMinutes = 600;
        writeAll(data.filePath(QStringLiteral("update-state.json")), renderLedger(l));
        writeAll(settings::restoreMarkerPath(data.path()), "");
        auto wallOn = std::make_shared<std::int64_t>(0);
        App a(full_.path(), data.path(), optionsRunning(Version{1, 0, 0}, wallOn));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QTRY_COMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::RolledBack));
        QVERIFY(a.wall().restoreIncomplete());
        QCOMPARE(int(wall::noticeRowFor(a.wall().state())), int(wall::NoticeRow::RestoreIncomplete));
        auto& overlays = *a.win().overlays();
        QVERIFY(overlays.open(QString::fromLatin1(shell::ids::kSettings)));
        QVERIFY(QFile::remove(settings::restoreMarkerPath(data.path())));   // the restore ran again and finished
        QVERIFY(overlays.close(QString::fromLatin1(shell::ids::kSettings)));
        QTRY_VERIFY(!a.wall().restoreIncomplete());
        QCOMPARE(int(wall::noticeRowFor(a.wall().state())), int(wall::NoticeRow::RolledBack));
    }

    /// A wall that has never been updated says nothing: no ledger at all (a first install), and a ledger of the version that runs.
    /// The rows are guards; before the change they were green too.
    void aWallThatNeverUpdatedSaysNothing_data() {
        QTest::addColumn<bool>("ledger");
        QTest::newRow("no ledger: a first install") << false;
        QTest::newRow("the ledger of this very version") << true;
    }
    void aWallThatNeverUpdatedSaysNothing() {
        QFETCH(bool, ledger);
        QTemporaryDir data;
        seedConfig(data.path());
        if (ledger) {
            UpdateLedger l;
            l.lastVersion = QStringLiteral("1.1.0");
            writeAll(data.filePath(QStringLiteral("update-state.json")), renderLedger(l));
        }
        auto wallOn = std::make_shared<std::int64_t>(0);
        App a(full_.path(), data.path(), optionsRunning(Version{1, 1, 0}, wallOn));
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        QCOMPARE(int(a.integration->updates()->notice()), int(UpdateNotice::None));
        QCOMPARE(int(a.wall().state().updateNote), int(wall::UpdateNote::None));
        QVERIFY(a.wall().state().timeWarning == wall::TimeWarning::None);
    }

    /// Ruling 105: without zone rules there is no time source; the wall warns and the app never reports healthy.
    void neverHealthyWithoutATimeSource() {
        QTemporaryDir content, data;
        copyTree(QStringLiteral(MITHNAH_CONTENT_DIR "/data"), content.path() + QStringLiteral("/data"));
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_INT_PACK), content.filePath(QStringLiteral("content.pack"))));
        seedConfig(data.path());
        App a(content.path(), data.path());
        QVERIFY(a.settled());
        QTest::qWait(300);
        QCOMPARE(a.launcher->healthy, 0);
        QVERIFY2(a.integration->health()->missing().contains(QStringLiteral("time_source")), qPrintable(a.integration->health()->missing().join(' ')));
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::NoTimeSource);
    }

    /// The settings name a zone this build has no rules for, and later one it has: from then on the wall, the place card and the host go by one
    /// time source, so the card shows no times while the wall has none.
    void aTimeSourceMadeLateIsEverybodys() {
        QTemporaryDir data;
        seedConfig(data.path());
        QByteArray json = readAll(data.filePath(QStringLiteral("config.json")));
        const QString built = config::buildRegion().zone;   // the zone of this build's region: not every build is Al-Ahsa's
        QVERIFY(json.contains(built.toUtf8()));
        writeAll(data.filePath(QStringLiteral("config.json")), json.replace(built.toUtf8(), "Asia/Nowhere"));
        App::Options opt = App::defaults();
        opt.now = 1230768000000LL;
        App a(full_.path(), data.path(), std::move(opt));
        QCOMPARE(a.rt->config().config().zone, QStringLiteral("Asia/Nowhere"));
        QVERIFY(!a.rt->host().timeSource());
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::NoTimeSource);
        QVERIFY(a.settled());
        QVERIFY(!a.integration->phone());
        QVERIFY(a.rt->config().update([&built](config::Config& c) { c.zone = built; }).ok());
        QVERIFY(a.rt->host().timeSource());
        QCOMPARE(a.rt->host().timeSource(), a.integration->timeSource());
        QCOMPARE(a.wall().context().zone, &a.integration->timeSource()->zone());
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::ClockUnset);
        QVERIFY(a.rt->host().timeTrust() == time::TimeTrust::Unset);
        auto* o = qobject_cast<onboarding::LocationOverlay*>(a.win().overlays()->open(QString::fromLatin1(onboarding::ids::kLocationPicker)));
        QVERIFY(o && !o->items().isEmpty());
        o->choose(0);
        QVERIFY(o->confirmCard().clockUnset);
        QTRY_VERIFY(!a.integration->health()->missing().contains(QStringLiteral("time_source")));
        QTRY_COMPARE(a.launcher->healthy, 1);             // nothing else was missing: an update on trial is not rolled back
        QTRY_VERIFY(a.integration->phone() != nullptr);   // and the phones find the wall without a restart
    }

    void healthyOnceWithEverythingInPlace() {   // an ordinary run, with the judgement of a set clock on as the shipped app has it (M-J Phase 2)
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path(), judging());
        QCOMPARE(a.launcher->healthy, 0);   // nothing is painted yet
        QCOMPARE(a.integration->health()->missing().first(), QStringLiteral("first_paint"));
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        QVERIFY(a.integration->health()->missing().isEmpty());
        QVERIFY(a.launcher->beats > 0);
        QVERIFY(!a.notice());
        QVERIFY(a.rt->config().update([](config::Config& c) { c.hideAsr = true; }).ok());
        QTest::qWait(100);
        QCOMPARE(a.launcher->healthy, 1);
    }

    // --- M-J plan Phase 2: a set clock in the running app (judgesJumps on) -------------------------------------------------------------------

    /// Row 3 in the app: Windows set 3 hours forward under a plain wall is asked, and the jump is one line in the log.
    void aSetClockWhileTheWallRunsIsAskedAndLogged() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path(), judging());
        QVERIFY(a.settled());
        a.wall().tick();
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::None);
        a.clock.setUtc(common::UtcMs{kNow + 3 * 3600000LL});
        a.wall().tick();
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::ClockDoubt);
        QVERIFY(a.integration->timeSource()->lastJump());
        QTRY_VERIFY(appLog(data).contains(QLatin1String("event=time.jump outcome=Asked step_ms=10800000 number=1")));
    }

    /// Row 20: health does not depend on the trust. A set clock during the 60 s trial of an update, under a plain wall (Doubt) and under a phone's
    /// time (absorbed), still lets the app report healthy, so the update is not rolled back for it.
    void aJumpDuringTheTrialStillTurnsHealthy() {
        for (const bool tied : {false, true}) {
            QTemporaryDir data;
            seedConfig(data.path());
            App a(full_.path(), data.path(), judging());
            QCOMPARE(a.launcher->healthy, 0);   // on trial: nothing reported yet
            if (tied) confirmTime(a, kNow + 25 * 60000);
            a.clock.setUtc(common::UtcMs{kNow + 3 * 3600000LL});
            a.wall().tick();
            QVERIFY(a.integration->timeSource()->lastJump());
            QCOMPARE(a.launcher->healthy, 0);
            QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
            QCOMPARE(a.wall().state().timeWarning, tied ? wall::TimeWarning::None : wall::TimeWarning::ClockDoubt);
        }
    }

    /// Row 4 and D1 ii on the screen: under a phone's time the set is absorbed (the wall does not move, nothing asked), and «الوقت» shows Windows'
    /// time beside the wall's with «وقت ويندوز صحيح»: the screen of 1.0.3 for two times that differ, no new words.
    void anAbsorbedSetShowsWindowsTimeOnTheTimeTab() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path(), judging());
        QVERIFY(a.settled());
        confirmTime(a, kNow + 25 * 60000);
        a.wall().tick();
        const QString before = a.wall().state().clockTime;
        a.clock.setUtc(common::UtcMs{kNow + 3 * 3600000LL});
        a.wall().tick();
        QCOMPARE(a.wall().state().clockTime, before);
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::None);
        QVERIFY(a.integration->timeSource()->lastJump()->outcome == time::ClockJump::Outcome::Absorbed);
        QTRY_VERIFY(appLog(data).contains(QLatin1String("event=time.jump outcome=Absorbed step_ms=10800000 number=1")));
        const QString id = QString::fromLatin1(shell::ids::kSettings);
        QVERIFY(openScreen(a, id));
        auto* s = qobject_cast<settings::SettingsOverlay*>(a.win().overlays()->find(id));
        QVERIFY(s);
        s->setTab(settings::Tab::Time);
        for (const char* row : {"time.clock", "time.windowsclock", "time.confirm", "time.windows"}) QVERIFY2(s->model()->findRow(QString::fromLatin1(row)), row);
        // the 25-minute tie showed both clocks before the set too: what the set changed is the Windows row, which now carries Windows' new time,
        // three hours on, while the wall's row keeps the wall's time
        const time::TimeReading now = a.integration->timeSource()->read();
        const QString windowsRow = s->model()->findRow(QStringLiteral("time.windowsclock"))->value;   // findRow: valid until the next call
        const QString wallRow = s->model()->findRow(QStringLiteral("time.clock"))->value;
        QVERIFY(now.windowsWall);   // the row is built from it (what the wall would show after «وقت ويندوز صحيح»)
        QCOMPARE(windowsRow, s->model()->clockTimeText(*now.windowsWall));
        QCOMPARE(wallRow, s->model()->clockTimeText(now.wall));
        QVERIFY(windowsRow != wallRow);
    }

    /// Rows 10 and 10b in the app: the integration installs the power filter; Windows' sleep message holds the judgement until the pair after the
    /// resume, and a set after that is judged again.
    void aSleepWindowsReportsIsNoSetClock() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path(), judging());
        QVERIFY(a.settled());
        a.wall().tick();
        shell::PowerEvents* power = a.integration->powerEvents();
        QVERIFY(power);
        power->onPowerBroadcast(shell::PowerEvents::kApmSuspend);
        a.clock.setUtc(common::UtcMs{kNow + 3 * 3600000LL});   // three hours asleep, and neither counter of this clock saw it: only the message knows
        power->onPowerBroadcast(shell::PowerEvents::kApmResumeAutomatic);
        a.wall().tick();
        QVERIFY(!a.integration->timeSource()->lastJump());
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::None);
        a.clock.advanceMs(60000);
        a.wall().tick();
        a.clock.setUtc(common::plusMs(a.clock.nowUtc(), 3600000));
        a.wall().tick();
        QVERIFY(a.integration->timeSource()->lastJump());
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::ClockDoubt);
        QTRY_VERIFY(appLog(data).contains(QLatin1String("event=power.suspend")));
        QVERIFY(appLog(data).contains(QLatin1String("event=power.resume")));
    }

    void neverHealthyWithAPartMissing_data() {
        QTest::addColumn<QString>("part");
        QTest::addColumn<QString>("reason");
        QTest::newRow("content/data") << QStringLiteral("data") << QStringLiteral("regions.read_failed");
        for (const char* f : {"regions", "events", "cities", "marjas", "display-order", "aliases", "countries-ar", "tasbih", "auto-content"})
            QTest::newRow(f) << QStringLiteral("data/%1.json").arg(QLatin1String(f)) << QStringLiteral("data.missing:%1.json").arg(QLatin1String(f));
        QTest::newRow("content/tz") << QStringLiteral("tz") << QStringLiteral("tz.zone_unreadable");
        QTest::newRow("content.pack") << QStringLiteral("content.pack") << QStringLiteral("content.pack_io");
    }
    void neverHealthyWithAPartMissing() {
        QFETCH(QString, part);
        QFETCH(QString, reason);
        QTemporaryDir content, data;
        copyTree(full_.path(), content.path());
        const QString victim = content.filePath(part);
        QVERIFY(QFileInfo(victim).isDir() ? QDir(victim).removeRecursively() : QFile::remove(victim));
        seedConfig(data.path());
        App a(content.path(), data.path());
        QVERIFY(a.settled());
        QTest::qWait(150);
        QCOMPARE(a.launcher->healthy, 0);
        QVERIFY2(a.integration->health()->missing().contains(reason), qPrintable(a.integration->health()->missing().join(' ')));
        QVERIFY(a.launcher->beats > 0);   // the wall itself runs on
        QVERIFY(a.win().wall()->isVisible());
    }

    void aTruncatedDataFileIsNotHealthy() {
        QTemporaryDir content, data;
        copyTree(full_.path(), content.path());
        writeAll(content.filePath(QStringLiteral("data/cities.json")), readAll(content.filePath(QStringLiteral("data/cities.json"))).left(100000));
        App a(content.path(), data.path());
        QVERIFY(a.settled());
        QTest::qWait(100);
        QCOMPARE(a.launcher->healthy, 0);
    }

    // An update that cannot read the mosque's settings must roll back (the launcher then puts its snapshot of them back), not be confirmed.
    void aConfigThatHadToBeReplacedIsNotHealthy_data() {
        QTest::addColumn<bool>("backups");
        QTest::newRow("restored from a backup") << true;
        QTest::newRow("defaults") << false;
    }
    void aConfigThatHadToBeReplacedIsNotHealthy() {
        QFETCH(bool, backups);
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("config.json")), "ruined");
        writeAll(data.filePath(QStringLiteral("config.json.last-good")), "ruined");
        if (!backups) QVERIFY(QDir(data.filePath(QStringLiteral("backups"))).removeRecursively());
        {
            App a(full_.path(), data.path());
            QCOMPARE(a.rt->config().health(), backups ? config::ConfigHealth::RestoredFromBackup : config::ConfigHealth::Defaults);
            QVERIFY(a.settled());
            QTest::qWait(150);
            QCOMPARE(a.launcher->healthy, 0);
            QCOMPARE(a.integration->health()->missing(), QStringList{QStringLiteral("config")});
        }
        if (!backups) return;
        App next(full_.path(), data.path());   // the restored file is an ordinary, readable one now
        QTRY_VERIFY_WITH_TIMEOUT(next.launcher->healthy == 1, 20000);
    }

    void theOperatorsOwnBrokenFilesDoNotBlockHealthy() {
        QTemporaryDir data;
        seedConfig(data.path());
        for (const char* f : {"ui-prefs.json", "custom-content.json", "session.json", "time.json"}) writeAll(data.filePath(QLatin1String(f)), "ruined");
        App a(full_.path(), data.path());
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
    }

    void aFirstRunIsHealthyAndWritesNothing() {
        QTemporaryDir data;
        App a(full_.path(), data.path());
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        QTest::qWait(200);
        QCOMPARE(QDir(data.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList());
    }

    void theInstallersQuitEventEndsTheAppWithZeroAndSavesTheTime() {
        QTemporaryDir data;
        seedConfig(data.path());
        {
            App a(full_.path(), data.path());
            QTRY_VERIFY(a.launcher->onQuit != nullptr);
            QVERIFY(a.rt->secrets().setPin(QStringLiteral("1234"), QString()).granted());   // a PIN must not be in the way
            a.launcher->onQuit();
            QCOMPARE(a.exits, std::vector<int>{0});
            QVERIFY(a.win().overlays()->top() == nullptr);
        }
        QVERIFY(QFile::exists(data.filePath(QStringLiteral("time.json"))));
        App next(full_.path(), data.path());
        QVERIFY(next.integration->timeHub()->store().lastSeen().has_value());
        QCOMPARE(next.integration->timeHub()->store().lastSeen()->ms, kNow);
    }

    void theWallAndEveryoneElseShareOneTimeSource() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        auto* controller = a.win().findChild<wall::WallController*>();
        QVERIFY(controller);
        time::TimeSource* source = a.integration->timeSource();
        QVERIFY(source);
        const QString before = controller->state().clockTime;
        const time::TimeProposal p = source->proposeFromPhone(common::UtcMs{kNow + 25 * 60000});
        QVERIFY(source->confirmProposal(p.id).ok());
        controller->tick();
        QVERIFY(controller->state().clockTime != before);
        QVERIFY(a.rt->config().update([](config::Config& c) { c.zone = QStringLiteral("Europe/London"); }).ok());
        QCOMPARE(a.integration->timeSource(), source);
        QCOMPARE(source->read().zoneOffsetSeconds, 0);   // the wall moved the shared source to the new zone
    }

    /// The host carries two clocks of one type: the PC's and the one the wall shows. The time source must read the PC's; its own output would
    /// compile and add a confirmed correction again and again (ruling 621, B15).
    /// A pin: it passed before the change too, and keeps it from being lost.
    void theTimeSourceReadsThePcsClockAndAddsACorrectionOnce() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        time::TimeSource* source = a.integration->timeSource();
        QVERIFY(source);
        const std::int64_t off = 25 * 60000;
        confirmTime(a, kNow + off);
        for (int i = 0; i < 3; ++i) {
            const time::TimeReading r = source->read();
            QCOMPARE(r.utc.ms, kNow + off);
            QCOMPARE(r.osWall.hour, 12);   // what Windows shows, untouched
            QCOMPARE(r.osWall.minute, 0);
            QCOMPARE(r.correctionMs, off);
        }
    }

    // --- COH-W2, rulings 605 and 623: what asks for "now" gets the wall's, not the PC's -------------------------------------------------------

    void theHostsClockIsTheTimeSourcesAndItsRawClockIsThePcs() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        const std::int64_t off = -26 * 3600000LL;
        confirmTime(a, kNow + off);
        const shell::FeatureHost& host = a.rt->host();
        const time::TimeReading shown = a.integration->timeSource()->read();
        QCOMPARE(host.clock.nowUtc().ms, kNow + off);
        QVERIFY(host.clock.osWallFields().date == shown.wall.date);
        QCOMPARE(host.clock.osWallFields().hour, shown.wall.hour);
        QCOMPARE(host.clock.monotonicMs(), a.clock.monotonicMs());
        QCOMPARE(host.osClock.nowUtc().ms, kNow);
    }

    void thePlaceCardShowsTheTimesOfTheWallsDay() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        confirmTime(a, kNow + 60 * 86400000LL);   // sixty days: the sun's times are plainly others
        auto* o = qobject_cast<onboarding::LocationOverlay*>(a.win().overlays()->open(QString::fromLatin1(onboarding::ids::kLocationPicker)));
        QVERIFY(o && !o->items().isEmpty());
        o->choose(0);
        QCOMPARE(static_cast<int>(o->stage()), static_cast<int>(onboarding::LocationOverlay::Stage::Confirm));
        place_confirm::PointInput in;
        in.name = o->pending()->displayName();
        in.lat = o->pending()->lat;
        in.lng = o->pending()->lng;
        in.zone = o->pending()->zone;
        place_confirm::Sources src;
        src.regions = a.win().findChild<onboarding::OnboardingHub*>()->regions();
        const auto timesAt = [&](std::int64_t utcMs) {
            QStringList out;
            for (const place_confirm::TimeCell& c : place_confirm::buildCard(in, src, a.rt->config().config(), common::UtcMs{utcMs}, time::TimeTrust::Trusted).times) out << c.time;
            return out;
        };
        QStringList shown;
        for (const place_confirm::TimeCell& c : o->confirmCard().times) shown << c.time;
        QCOMPARE(shown.size(), 5);
        QVERIFY(timesAt(kNow) != timesAt(kNow + 60 * 86400000LL));
        QCOMPARE(shown, timesAt(kNow + 60 * 86400000LL));
        o->confirmYes();   // and the stamp of the choice is the same day
        QCOMPARE(a.rt->config().config().locationFixedAt.value_or(QString()), QStringLiteral("2027-02-10T09:00:00Z"));
    }

    void theTrackerTakesFridayAndThePrayerFromTheConfirmedTime() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        auto* controller = a.win().findChild<wall::WallController*>();
        QVERIFY(controller);
        const auto openAt = [&](std::int64_t utcMs) {
            confirmTime(a, utcMs);
            controller->tick();   // the day's prayers of that date
            return qobject_cast<tracker::TrackerOverlay*>(a.win().overlays()->open(QString::fromLatin1(shell::ids::kTracker)));
        };
        // Windows says Saturday noon (kNow); it is Friday, 13:00 on the wall
        tracker::TrackerOverlay* o = openAt(kNow - 23 * 3600000LL);
        QVERIFY(o);
        QVERIFY(o->shownPresets().contains(tracker::Prayer::Jumuah));
        QVERIFY(a.rt->state().tracker().snapshot().prayer == tracker::Prayer::Jumuah);
        QVERIFY(a.rt->state().trackerClose().applied());   // and the screen goes with it
        // the same day, 20:00 on the wall while Windows still says noon: isha, not dhuhr
        o = openAt(kNow + 8 * 3600000LL);
        QVERIFY(o);
        QVERIFY(!o->shownPresets().contains(tracker::Prayer::Jumuah));
        QVERIFY(a.rt->state().tracker().snapshot().prayer == tracker::Prayer::Isha);
    }

    /// Ruling 682: without a time the tracker chooses no prayer and offers noon and Friday both, so nobody is blocked by a date the wall
    /// does not have.
    void theTrackerChoosesNoPrayerWhileTheClockIsUnset() {
        QTemporaryDir data;
        seedConfig(data.path());
        App::Options opt = App::defaults();
        opt.now = 1230768000000LL;   // Thursday 2009-01-01, 03:00 on the wall: by the clock, yesterday's isha and no Friday
        App a(full_.path(), data.path(), std::move(opt));
        auto* controller = a.win().findChild<wall::WallController*>();
        QVERIFY(controller);
        controller->tick();
        QVERIFY(controller->state().timeWarning == wall::TimeWarning::ClockUnset);
        const auto open = [&] { return qobject_cast<tracker::TrackerOverlay*>(a.win().overlays()->open(QString::fromLatin1(shell::ids::kTracker))); };
        tracker::TrackerOverlay* o = open();
        QVERIFY(o);
        QVERIFY(!a.rt->state().tracker().snapshot().prayer.has_value());
        QVERIFY(o->shownPresets().contains(tracker::Prayer::Dhuhr));
        QVERIFY(o->shownPresets().contains(tracker::Prayer::Jumuah));
        QVERIFY(a.rt->state().trackerClose().applied());
        // the time is set: Saturday 14:00, noon is chosen and Friday is gone
        confirmTime(a, kNow + 2 * 3600000LL);
        controller->tick();
        o = open();
        QVERIFY(o);
        QVERIFY(a.rt->state().tracker().snapshot().prayer == tracker::Prayer::Dhuhr);
        QVERIFY(!o->shownPresets().contains(tracker::Prayer::Jumuah));
    }

    /// Ruling 682, the minute after: Windows is set right and F5 comes before the wall's next tick. The prayers of 2009 are all over by now, and
    /// the last of them, isha, is not the prayer of this noon.
    void theTrackerDoesNotChooseByThePrayersOfAnUnsetDay() {
        QTemporaryDir data;
        seedConfig(data.path());
        App::Options opt = App::defaults();
        opt.now = 1230768000000LL;
        App a(full_.path(), data.path(), std::move(opt));
        a.wall().tick();
        QVERIFY(a.wall().state().timeWarning == wall::TimeWarning::ClockUnset);
        QVERIFY(!a.wall().computation().maghribToday);
        a.clock.setUtc(common::UtcMs{kNow});   // Saturday noon, and no tick
        auto* o = qobject_cast<tracker::TrackerOverlay*>(a.win().overlays()->open(QString::fromLatin1(shell::ids::kTracker)));
        QVERIFY(o);
        QVERIFY(!a.rt->state().tracker().snapshot().prayer.has_value());
    }

    /// Ruling 682, the opposite minute: the clock falls to 2009 and F5 comes before the next tick. The last prayer does not stay chosen.
    void theTrackerDoesNotKeepAPrayerWhenTheClockFalls() {
        QTemporaryDir data;
        seedConfig(data.path());
        App::Options opt = App::defaults();
        opt.now = kNow + 2 * 3600000LL;   // Saturday 14:00
        App a(full_.path(), data.path(), std::move(opt));
        a.wall().tick();
        const auto open = [&] { return a.win().overlays()->open(QString::fromLatin1(shell::ids::kTracker)); };
        QVERIFY(open());
        QVERIFY(a.rt->state().tracker().snapshot().prayer == tracker::Prayer::Dhuhr);
        QVERIFY(a.rt->state().trackerClose().applied());
        a.clock.setUtc(common::UtcMs{1230768000000LL});   // and no tick
        QVERIFY(open());
        QVERIFY(!a.rt->state().tracker().snapshot().prayer.has_value());
    }

    /// Ruling 682: a time in doubt is still the wall's time: the tracker goes by it as before.
    /// A pin: it passed before the change too, and keeps it from being lost.
    void theTrackerStillChoosesWhileTheTimeIsInDoubt() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        auto* controller = a.win().findChild<wall::WallController*>();
        QVERIFY(controller);
        controller->tick();
        a.clock.setUtc(common::UtcMs{kNow - 3 * 86400000LL + 2 * 3600000LL});   // Wednesday 14:00, before a time already shown
        controller->tick();
        QVERIFY(controller->state().timeWarning == wall::TimeWarning::ClockDoubt);
        auto* o = qobject_cast<tracker::TrackerOverlay*>(a.win().overlays()->open(QString::fromLatin1(shell::ids::kTracker)));
        QVERIFY(o);
        QVERIFY(a.rt->state().tracker().snapshot().prayer == tracker::Prayer::Dhuhr);
        QVERIFY(!o->shownPresets().contains(tracker::Prayer::Jumuah));
    }

    /// Ruling 621: the time question opens without the PIN, so a phone's time confirmed at the wall must not shorten a lockout.
    /// A pin: it passed before the change too, and keeps it from being lost.
    void aConfirmedTimeDoesNotEndALockout() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        security::SecretsStore& secrets = a.rt->secrets();
        QVERIFY(secrets.setPin(QStringLiteral("1234"), QString()).granted());
        for (int i = 0; i < security::kPinMaxFailures; ++i) QVERIFY(!secrets.authorize(QStringLiteral("9999")).granted());
        QCOMPARE(secrets.pinLockedForMs(), security::kPinFailureWindowMs);
        confirmTime(a, kNow + 2 * security::kPinFailureWindowMs);
        QCOMPARE(secrets.pinLockedForMs(), security::kPinFailureWindowMs);
        QVERIFY(!secrets.authorize(QStringLiteral("1234")).granted());
        a.clock.advanceMs(security::kPinFailureWindowMs);   // real time ends it
        QVERIFY(secrets.authorize(QStringLiteral("1234")).granted());
    }

    /// The slideshow's place is kept by the PC's clock on both sides: a confirmed time hours away does not make it stale.
    /// A pin: it passed before the change too, and keeps it from being lost.
    void theSlideshowsPlaceSurvivesAConfirmedTime() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        for (const std::int64_t off : {5 * 3600000LL, -5 * 3600000LL}) {
            QVERIFY(a.rt->session().record(QStringLiteral("deck"), 3).ok());
            QVERIFY(a.rt->session().flush().ok());
            confirmTime(a, kNow + off);
            const session::ResumeDecision d = a.rt->session().resume([](const QString&) { return std::optional<int>(10); });
            QCOMPARE(static_cast<int>(d.skip), static_cast<int>(session::ResumeSkip::None));
            QCOMPARE(d.point->page, 3);
        }
    }

    void aDeadClockBatteryStillGivesARunningHealthyWall() {
        QTemporaryDir data;
        seedConfig(data.path());
        { App a(full_.path(), data.path()); a.launcher->onQuit ? a.launcher->onQuit() : a.win().quitNow(0); }
        const QByteArray stamp = readAll(data.filePath(QStringLiteral("time.json")));
        QVERIFY(!stamp.isEmpty());
        App a(full_.path(), data.path());
        a.clock.setUtc(common::UtcMs{1230768000000LL});   // 2009
        auto* controller = a.win().findChild<wall::WallController*>();
        controller->tick();
        QCOMPARE(controller->state().timeWarning, wall::TimeWarning::ClockUnset);
        QVERIFY(controller->state().prayers == wall::PrayerAvailability::ClockUnset);
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        a.win().quitNow(0);
        QCOMPARE(readAll(data.filePath(QStringLiteral("time.json"))), stamp);
    }

    /// The 1.0.3 gate, both halves (ruling 624). An Unset wall is healthy: nothing is wrong with the install, so an update is not rolled back for a
    /// dead battery. And a broken install is not healthy because the clock is unset too.
    void anUnsetWallIsHealthyFromTheFirstTick() {
        QTemporaryDir data;
        seedConfig(data.path());
        App::Options o = App::defaults();
        o.now = 1230768000000LL;   // 2009, and it never was another time in this run
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(a.wall().state().prayers == wall::PrayerAvailability::ClockUnset);
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        QVERIFY(a.wall().state().prayers == wall::PrayerAvailability::ClockUnset);
    }
    void aBrokenInstallIsNotHealthyWhileTheClockIsUnset() {
        QTemporaryDir content, data;
        copyTree(full_.path(), content.path());
        QVERIFY(QFile::remove(content.filePath(QStringLiteral("data/regions.json"))));
        seedConfig(data.path());
        App::Options o = App::defaults();
        o.now = 1230768000000LL;
        o.runtime.onConfigLoaded = [](shell::AppRuntime& rt) { QVERIFY(rt.config().update([](config::Config& c) { c.method = QStringLiteral("Auto"); }).ok()); };
        App a(content.path(), data.path(), std::move(o));
        QVERIFY(a.wall().state().timeWarning == wall::TimeWarning::ClockUnset);
        QVERIFY(a.wall().state().prayers == wall::PrayerAvailability::NoData);
        QVERIFY(a.settled());
        QTest::qWait(300);
        QCOMPARE(a.launcher->healthy, 0);
        QVERIFY2(a.integration->health()->missing().contains(QStringLiteral("prayers")), qPrintable(a.integration->health()->missing().join(' ')));
    }

    /// UX-D26: the saved time is damaged, the date may be right: the wall asks for the time to be confirmed and never calls the date old.
    void aDamagedTimeFileAsksForTheTimeAndDoesNotBlameTheDate() {
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("time.json")), "ruined");
        App a(full_.path(), data.path());
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::ClockDoubt);
        QCOMPARE(wall::timeWarningText(a.wall().state().timeWarning), wall::strings::clockDoubtWarning());
        QVERIFY(!wall::timeWarningText(a.wall().state().timeWarning).contains(QStringLiteral("تاريخ")));
        QVERIFY(a.wall().state().prayers == wall::PrayerAvailability::Available);   // the times stay
        QCOMPARE(a.wall().state().countdown, wall::strings::timeUnconfirmed());
        QVERIFY(a.integration->timeSource()->acknowledgeClock().ok());
        a.wall().tick();
        QCOMPARE(a.wall().state().timeWarning, wall::TimeWarning::None);
        QVERIFY(a.wall().state().countdown != wall::strings::timeUnconfirmed());
    }

    /// COH-W2: the place card shows no times the wall would not show; choosing the place still works.
    void thePlaceCardSaysTheClockIsNotSet() {
        QTemporaryDir data;
        seedConfig(data.path());
        App::Options opt = App::defaults();
        opt.now = 1230768000000LL;
        App a(full_.path(), data.path(), std::move(opt));
        auto* o = qobject_cast<onboarding::LocationOverlay*>(a.win().overlays()->open(QString::fromLatin1(onboarding::ids::kLocationPicker)));
        QVERIFY(o && !o->items().isEmpty());
        o->choose(0);
        QCOMPARE(static_cast<int>(o->stage()), static_cast<int>(onboarding::LocationOverlay::Stage::Confirm));
        QVERIFY(o->confirmCard().clockUnset);
        QVERIFY(o->confirmCard().times.isEmpty());
        const QString name = o->pending()->displayName();
        o->confirmYes();
        QCOMPARE(a.rt->config().config().location.name, name);
        QCOMPARE(place_confirm::str(place_confirm::Str::ClockUnset), wall::strings::clockUnsetSentence());   // one sentence, two tables
    }

    /// The first-run question stands while somebody sets the clock: its card gets the day's times then.
    void theRegionCardFollowsAClockThatIsSet() {
        QTemporaryDir data;
        App::Options opt = App::defaults();
        opt.now = 1230768000000LL;
        App a(full_.path(), data.path(), std::move(opt));
        auto* o = qobject_cast<onboarding::LocationOverlay*>(a.win().overlays()->open(QString::fromLatin1(shell::ids::kOnboarding)));
        QVERIFY(o);
        QCOMPARE(static_cast<int>(o->stage()), static_cast<int>(onboarding::LocationOverlay::Stage::Region));
        QVERIFY(o->regionCard().clockUnset);
        QVERIFY(o->regionCard().times.isEmpty());
        a.clock.setUtc(common::UtcMs{kNow});
        QTRY_VERIFY(!o->regionCard().clockUnset);
        QCOMPARE(o->regionCard().times.size(), 5);
    }

    /// Ruling 94 through the app's own wiring: when the settings are read, the warning is already on disk, whether load() itself wrote
    /// the backup or the defaults (ruling 96) or not.
    void theWarningIsOnDiskBeforeTheSettingsAreRead_data() {
        QTest::addColumn<bool>("backups");
        QTest::newRow("restored from a backup") << true;
        QTest::newRow("every copy damaged") << false;
    }
    void theWarningIsOnDiskBeforeTheSettingsAreRead() {
        QFETCH(bool, backups);
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("config.json")), "ruined");
        writeAll(data.filePath(QStringLiteral("config.json.last-good")), "ruined");
        if (!backups) QVERIFY(QDir(data.filePath(QStringLiteral("backups"))).removeRecursively());
        App::Options o = App::defaults();
        bool onDisk = false, saved = false;
        o.runtime.onConfigLoaded = [&](shell::AppRuntime& rt) {   // the integration runs its own part after this one
            saved = rt.config().foreignSaved();
            onDisk = readAll(data.filePath(QStringLiteral("session.json"))).contains("restoreNotice");
        };
        App a(full_.path(), data.path(), std::move(o));
        QVERIFY(saved);
        QVERIFY(onDisk);
        QVERIFY(a.notice());
    }

    void aRestoredConfigWarnsOnTheWallUntilTheSettingsAreOpened_data() {
        QTest::addColumn<bool>("pin");
        QTest::newRow("without a PIN") << false;
        QTest::newRow("with a PIN") << true;
    }
    void aRestoredConfigWarnsOnTheWallUntilTheSettingsAreOpened() {
        QFETCH(bool, pin);
        QTemporaryDir data;
        seedConfig(data.path());
        writeAll(data.filePath(QStringLiteral("config.json")), "ruined");
        writeAll(data.filePath(QStringLiteral("config.json.last-good")), "ruined");
        { App a(full_.path(), data.path()); QCOMPARE(a.notice(), true); }   // and the power goes
        App a(full_.path(), data.path());
        QCOMPARE(a.rt->config().health(), config::ConfigHealth::Normal);
        QTRY_COMPARE_WITH_TIMEOUT(a.notice(), true, 20000);
        if (qEnvironmentVariableIsSet("MITHNAH_SHOT_DIR")) a.win().grab().save(qEnvironmentVariable("MITHNAH_SHOT_DIR") + QStringLiteral("/restore-notice.png"));
        if (pin) {
            QVERIFY(a.rt->secrets().setPin(QStringLiteral("1234"), QString()).granted());
            QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
            a.win().overlays()->forceClose(QString::fromLatin1(shell::ids::kSettings));
            QCOMPARE(a.notice(), true);   // a passer-by without the PIN changed nothing
            QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
            auto* settings = qobject_cast<settings::SettingsOverlay*>(a.win().overlays()->top());
            settings->submitGatePin(QStringLiteral("1234"));
            QTRY_VERIFY(settings->gateStatus().open());   // checked off the UI thread
            a.win().overlays()->forceClose(QString::fromLatin1(shell::ids::kSettings));
        } else {
            QVERIFY(a.win().overlays()->open(QString::fromLatin1(shell::ids::kSettings)));
        }
        QCOMPARE(a.notice(), false);
        QVERIFY(!readAll(data.filePath(QStringLiteral("session.json"))).contains("restoreNotice"));
    }

    void everyTextHasItsGlyphs() {
        for (const QString& s : strings::all()) QCOMPARE(text::layoutText(s, text::uiStyle(30), 2000).stats().missing, 0);
    }
    /// Ruling 155: one name for the PIN on every screen, «الرقم السري».
    void thePinHasOneName() {
        for (const QString& s : strings::all()) QVERIFY2(!s.contains(QString::fromUtf8("\xd8\xb1\xd9\x85\xd8\xb2")), qPrintable(s));   // «رمز»
        const QString pin = QString::fromUtf8("\xd8\xa7\xd9\x84\xd8\xb1\xd9\x82\xd9\x85 \xd8\xa7\xd9\x84\xd8\xb3\xd8\xb1\xd9\x8a");   // «الرقم السري»
        for (const QString& s : {strings::usbResetTitle(), strings::usbResetBody(true), strings::usbResetBody(false), strings::resetDoneTitle()}) QVERIFY2(s.contains(pin), qPrintable(s));
    }

    void theOldAppsSettingsAreOnTheFirstFrame() {
        QTemporaryDir data;
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/fixtures/legacy/prayer-config/typical-v2.input.json"), data.filePath(QStringLiteral("prayer-config.json"))));
        App a(full_.path(), data.path());
        auto* controller = a.win().findChild<wall::WallController*>();
        QCOMPARE(controller->state().mosqueName, QStringLiteral("حسينية الإمام الحسن"));   // before any event loop ran
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        QTRY_COMPARE(a.win().toasts()->currentKey(), QStringLiteral("legacy-import"));
        QVERIFY(!a.win().overlays()->isOpen(QString::fromLatin1(shell::ids::kOnboarding)));
        QVERIFY(!readAll(data.filePath(QStringLiteral("prayer-config.json"))).contains("settingsPinHash"));
    }

    void anIdleWallDoesNotRepaint() {
        QTemporaryDir data;
        seedConfig(data.path());
        App a(full_.path(), data.path());
        QTRY_VERIFY_WITH_TIMEOUT(a.launcher->healthy == 1, 20000);
        QTest::qWait(300);
        struct Counter : QObject {
            int paints = 0;
            bool eventFilter(QObject*, QEvent* e) override {
                if (e->type() == QEvent::Paint) ++paints;
                return false;
            }
        } counter;
        a.win().wall()->installEventFilter(&counter);
        QTest::qWait(500);   // 25 heartbeats
        QCOMPARE(counter.paints, 0);
    }

    /// Ruling 716: with the advanced tab open, the line about a prepared update follows the switch of the automatic updates at once.
    /// On 626bbfa: it promises "a quiet moment" with the switch off too.
    void theUpdateLineFollowsTheSwitch() {
        using S = settings::Str;
        QTemporaryDir data, install;
        auto app = nightApp(data.path(), install.path(), /*staged=*/true);
        QVERIFY(app);
        App& a = *app;
        QVERIFY(a.settled());
        QTRY_VERIFY(a.integration->updates());
        const QString id = QString::fromLatin1(shell::ids::kSettings);
        QVERIFY(openScreen(a, id));
        auto* s = qobject_cast<settings::SettingsOverlay*>(a.win().overlays()->find(id));
        QVERIFY(s);
        s->setTab(settings::Tab::Advanced);
        const QString version = text::ltrIsolate(QStringLiteral("99.0.0"));
        for (const bool on : {true, false, true}) {
            if (on != a.rt->config().config().updateAuto) s->activateRow(QStringLiteral("update.auto"));
            QCOMPARE(a.rt->config().config().updateAuto, on);
            const settings::Row* status = s->model()->findRow(QStringLiteral("update.status"));
            QVERIFY(status);
            QCOMPARE(status->hint, settings::str(on ? S::UpdReady : S::UpdReadyHeld).arg(version));
            QCOMPARE(s->model()->findRow(QStringLiteral("update.wait")) == nullptr, on);
            QVERIFY(s->model()->findRow(QStringLiteral("update.install")));
        }
        QCOMPARE(a.exits, std::vector<int>());
    }
};

QTEST_MAIN(TestIntApp)
#include "test_int_app.moc"
