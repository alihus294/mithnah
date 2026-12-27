// Screenshot goldens of the settings screen: every tab, the PIN gate (also after a wrong PIN) and a choice list.
#include <QTest>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "security/rate_limit.h"
#include "settings/dialogs.h"
#include "settings/pin_help_overlay.h"
#include "shell/quit_dialog.h"
#include "settings/strings_ar.h"
#include "settings/time_confirm.h"
#include "settings/time_set_dialog.h"
#include "settings/time_port.h"
#include "time/time_source.h"
#include "time/zone.h"
#include "settings_fixture.h"

using namespace mithnah;
using namespace mithnah::settings;
using testutil::SettingsFixture;

namespace {
void settle(SettingsFixture& f) {
    QCoreApplication::processEvents();
    f.win().repaint();
}

// A reading that does not move: what the time tab shows is a pure function of it, so the picture is the same on every run. (The real TimeSource
// gives neither ZoneChanged nor wallBeforeChange yet, and a doubt with two different times needs a correction in force.)
class ScenePort final : public TimePort {
public:
    explicit ScenePort(time::TimeReading r) : reading(std::move(r)) {}
    time::TimeReading read() override { return reading; }
    common::Status acknowledgeClock() override { return common::Status(); }
    common::Status useWindowsTime() override { return common::Status(); }
    // the date and time typed at the wall: held as typed, with the warning the scene asks for
    time::WallEntryAnswer beginWallEntry(const common::CivilDateTime& wall) override {
        time::WallEntryAnswer a;
        a.entry.id = 1;
        a.entry.wall = wall;
        a.entry.olderThanLastSeen = older;
        held.emplace(a.entry);
        return a;
    }
    std::optional<time::WallEntry> wallEntry() override { return held; }
    void cancelWallEntry() override { held.reset(); }
    bool older = false;
    std::optional<time::WallEntry> held;
    time::TimeReading reading;
};

common::CivilDateTime at(int day, int hour, int minute) { return common::CivilDateTime{{2025, 10, day}, hour, minute, 0}; }

time::TimeReading reading(const common::CivilDateTime& wall, unsigned warnings, time::TimeQuestion q, std::optional<common::CivilDateTime> windows = std::nullopt,
                          std::optional<common::CivilDateTime> before = std::nullopt) {
    time::TimeReading r;
    r.wall = wall;
    r.warnings = warnings;
    r.question = q;
    r.windowsWall = windows;
    r.wallBeforeChange = before;
    return r;
}

constexpr unsigned kDoubt = time::kTimeWarningBeforeLastSeen | time::kTimeWarningCorrectionUnconfirmed;

class ScenePanelBackend final : public TimeProposalBackend {
public:
    std::optional<TimeProposalInfo> current() const override { return info; }
    common::Status confirm(std::uint64_t) override { return common::Status(); }
    void decline(std::uint64_t) override {}
    std::optional<TimeProposalInfo> info;
};

QString sizeTag(const QSize& size) { return size == QSize(1280, 720) ? QString() : QStringLiteral("-%1x%2").arg(size.width()).arg(size.height()); }
/// An update panel in a given state.
class HeldUpdate : public UpdateBackend {
public:
    UpdateStatus status() const override { return st; }
    UpdateStatus st;
    void checkNow() override {}
    void installNow() override {}
};
}  // namespace

class TestSettingsGolden : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        MITHNAH_SKIP_GOLDEN_ON_WINDOWS();
        qputenv("MITHNAH_CONTENT_DIR", QByteArrayLiteral(MITHNAH_CONTENT_DIR));   // the zone rules the place section reads (shell::place::defaultTzDir)
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    void tabs() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) {
                    c.mosqueName = QStringLiteral("مسجد الإمام علي");
                    c.imamList = QStringList{QStringLiteral("الشيخ أحمد"), QStringLiteral("الشيخ علي")};
                    c.imamName = QStringLiteral("الشيخ أحمد");
                    c.supportContact = QStringLiteral("0770 123 4567");
                    c.features.announcementBanner = true;
                    c.announcementText = QStringLiteral("صلاة العيد بعد طلوع الشمس");
                }).ok());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-mosque");
        s->setTab(Tab::Screen);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-screen");
        s->setTab(Tab::Prayer);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-prayer");
        s->setTab(Tab::Place);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-place");
        s->setTab(Tab::Update);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-update");
        s->setTab(Tab::Phones);
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-phones");
        s->setTab(Tab::Backup);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-backup");
        // 1.0.6, S-4: a stored announcement that is switched off (its time is over): the row says that the wall does not show it
        QVERIFY(f.cfg().update([](config::Config& c) { c.features.announcementBanner = false; }).ok());
        s->setTab(Tab::Mosque);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-mosque-announcement-off");
        // 1.0.6, S-3 and row 37: the imam list, with the line that says what a press on a name does and «إغلاق» under it
        s->activateRow(QStringLiteral("imam.list"));
        auto* imams = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(imams);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(imams->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-imam-list");
    }

    // Rulings 629, 630: the rows that draw typed text, with a telephone number in it, in the typed order. One picture per ROW, cropped to the row:
    // compareGolden allows 1 pixel in 1000 of the whole picture (921 at 1280x720), and a reversed number at the rows' size is only some hundreds
    // of pixels, so a full-screen picture could stay green with settings_overlay.cpp's call reverted. The crop shrinks the allowance to about 90
    // pixels, and the test asserts it stays below 200. Every branch of SettingsOverlay::shownValue has a row: Text (mosque name, announcement,
    // place name), the imam's Choice row, and the support contact (digits in the wall's script). The lists and the removal question are held by
    // a unit test (theImamListsAndTheRemovalQuestionShowTheKeptForm).
    void typedTextRowsWithANumber() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) {
                    c.mosqueName = QStringLiteral("للتواصل 055 123 4567");
                    c.imamList = QStringList{QStringLiteral("الشيخ 055 123 4567")};
                    c.imamName = QStringLiteral("الشيخ 055 123 4567");
                    c.supportContact = QStringLiteral("أبو أحمد 055 123 4567");
                    c.features.announcementBanner = true;
                    c.announcementText = QStringLiteral("اتصلوا 055 123 4567");
                    c.location.name = QStringLiteral("حي 055 123 4567");
                }).ok());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        settle(f);
        // scrolls `id` into view (the paint does that for the focused row), then moves the focus to another row that is wholly in view, so no focus
        // ring is on the row under test; returns the picture of the row alone
        auto rowPicture = [&](const QString& id, QImage* out) {
            s->focusRow(id);
            settle(f);
            const QRect view = s->rowsViewport();
            for (const Row& r : s->currentRows())
                if (r.id != id && r.focusable() && view.contains(s->rowRect(r.id))) {
                    s->focusRow(r.id);
                    break;
                }
            settle(f);
            const QRect rr = s->rowRect(id);
            QVERIFY2(!rr.isNull() && view.contains(rr), qPrintable(id + QStringLiteral(": the row is not wholly in view")));
            *out = s->grab().toImage().copy(rr);
            QVERIFY2(qint64(out->width()) * out->height() / 1000 < 200, qPrintable(id + QStringLiteral(": the allowance of the crop is too wide to see a reversed number")));
        };
        const QString dir = QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR);
        struct Shot {
            Tab tab;
            QString id;
            QString name;
        };
        const QVector<Shot> shots = {
            {Tab::Mosque, QStringLiteral("mosqueName"), QStringLiteral("settings-row-mosque-name-number")},
            {Tab::Mosque, QStringLiteral("imamName"), QStringLiteral("settings-row-imam-number")},
            {Tab::Mosque, QStringLiteral("announcementText"), QStringLiteral("settings-row-announcement-number")},
            {Tab::Place, QStringLiteral("location.name"), QStringLiteral("settings-row-place-name-number")},
            {Tab::Backup, QStringLiteral("supportContact"), QStringLiteral("settings-row-contact-number")},
        };
        for (const Shot& shot : shots) {
            s->setTab(shot.tab);
            QImage img;
            rowPicture(shot.id, &img);
            QVERIFY(!img.isNull());
            const QString why = testutil::compareGolden(img, dir, shot.name);
            QVERIFY2(why.isEmpty(), qPrintable(why));
        }
    }

    // Ruling 85: the PC's date and time large, the question, one yes button, the steps to fix the Windows clock; and the same with the
    // dead-battery warning showing.
    void timeTab() {
        SettingsFixture f;
        f.startSettings();
        common::CivilDateTime build;
        build.date = common::CivilDate{2025, 1, 1};
        common::Result<time::Zone> zone = time::loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Baghdad"));
        QVERIFY(zone.ok());
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, zone.value(), common::utcMsFromUtcFields(build), store);
        f.rt->host().setTimeSource(&ts);
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-time");
        store.setLastSeen(common::UtcMs{f.clock.read().utc.ms + 3 * 3600LL * 1000});
        s->refreshClock();
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-time-warning");
    }

    // The other two window sizes of the wall PCs (the screen follows the window; the fixture opens 1280x720).
    void otherSizes() {
        for (const QSize size : {QSize(1366, 768), QSize(1920, 1080)}) {
            SettingsFixture f;
            f.startSettings();
            f.win().resize(size);
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            const QString tag = QStringLiteral("%1x%2").arg(size.width()).arg(size.height());
            settle(f);
            QCOMPARE(s->size(), size);
            QString why = testutil::compareGolden(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QStringLiteral("settings-mosque-") + tag);
            QVERIFY2(why.isEmpty(), qPrintable(why));
            s->setTab(Tab::Update);
            settle(f);
            why = testutil::compareGolden(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QStringLiteral("settings-update-") + tag);
            QVERIFY2(why.isEmpty(), qPrintable(why));

            QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
            // the time tab, with the warning: the clock, the question, the yes button and the way down to the steps
            common::CivilDateTime build;
            build.date = common::CivilDate{2025, 1, 1};
            common::Result<time::Zone> zone = time::loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Baghdad"));
            QVERIFY(zone.ok());
            time::MemoryTimeStore store;
            time::TimeSource ts(f.clock, zone.value(), common::utcMsFromUtcFields(build), store);
            f.rt->host().setTimeSource(&ts);
            store.setLastSeen(common::UtcMs{f.clock.read().utc.ms + 3 * 3600LL * 1000});
            s->setTab(Tab::Time);
            s->refreshClock();
            settle(f);
            why = testutil::compareGolden(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QStringLiteral("settings-time-warning-") + tag);
            QVERIFY2(why.isEmpty(), qPrintable(why));
        }
    }

    // M-G5 Phase 3 (ruling 640): what a person asked about the time sees, at the three sizes of the wall PCs: the two-times question, the zone changed
    // with the time before it, a warning about the zone alone, and the doubt about one time (settings-time-warning, above) with its line.
    // Windows' own date and time button is in every one of them that has a way to mend the time.
    void timeScenes() {
        struct Scene { const char* name; time::TimeReading reading; };
        const QVector<Scene> scenes = {
            {"settings-time-two", reading(at(9, 12, 0), kDoubt, time::TimeQuestion::Confirm, at(9, 12, 40))},
            {"settings-time-two-days", reading(at(9, 23, 50), kDoubt, time::TimeQuestion::Confirm, at(10, 0, 30))},
            // the zone warning alone shows the same tab whatever Windows' time says (ruling 690: no button; the tab has no Windows line there either), so there is one scene of it, not one per
            // Windows time (test_settings_ui: aZoneWarningAloneShowsTheSameTabWhateverWindowsTimeSays)
            {"settings-time-zone", reading(at(9, 12, 0), time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::None)},
            {"settings-time-zonechanged", reading(at(9, 12, 0), kDoubt, time::TimeQuestion::ZoneChanged, std::nullopt, at(9, 9, 0))},
            {"settings-time-zonechanged-two", reading(at(9, 12, 0), kDoubt, time::TimeQuestion::ZoneChanged, at(9, 12, 40), at(9, 9, 0))},
            // rulings 675-677: no line about the time before the change (after a restart, or when Windows' UTC moved): the same question without it
            {"settings-time-zonechanged-nobefore", reading(at(9, 12, 0), kDoubt, time::TimeQuestion::ZoneChanged)},
            {"settings-time-zonechanged-two-nobefore", reading(at(9, 12, 0), kDoubt, time::TimeQuestion::ZoneChanged, at(9, 12, 40))},
            {"settings-time-correction-in-force", reading(at(9, 12, 0), 0, time::TimeQuestion::None, at(9, 11, 0))},
        };
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const Scene& sc : scenes) {
                SettingsFixture f;
                f.startSettings();
                f.win().resize(size);
                ScenePort port(sc.reading);
                QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
                SettingsOverlay* s = f.openSettings();
                QVERIFY(s);
                s->model()->setTimePort(&port);
                s->setTab(Tab::Time);
                s->refreshClock();
                settle(f);
                const QString why = testutil::compareGolden(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QString::fromLatin1(sc.name) + sizeTag(size));
                QVERIFY2(why.isEmpty(), qPrintable(why));
            }
    }

    // A date before the build is Unset: no yes, no no; the clock, the danger line, the battery hint, the phone step, the launcher and its note (real source).
    // With no paired phone the step is the button «إقران الجوال» (1.0.6, E-5): settings-time-unset-nophone.
    void timeTabUnset() {
        for (const bool paired : {true, false})
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            SettingsFixture f;
            f.startSettings();
            f.win().resize(size);
            common::Result<time::Zone> zone = time::loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Baghdad"));
            QVERIFY(zone.ok());
            common::CivilDateTime build;
            build.date = common::CivilDate{2026, 1, 1};   // the fixture's clock is in October 2025
            time::MemoryTimeStore store;
            time::TimeSource ts(f.clock, zone.value(), common::utcMsFromUtcFields(build), store);
            f.rt->host().setTimeSource(&ts);
            if (paired) QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            s->setTab(Tab::Time);
            settle(f);
            const QString name = paired ? QStringLiteral("settings-time-unset") : QStringLiteral("settings-time-unset-nophone");
            const QString why = testutil::compareGolden(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), name + sizeTag(size));
            QVERIFY2(why.isEmpty(), qPrintable(why));
        }
    }

    // «ضبط التاريخ والوقت» (1.0.6, E-1b): the boxes empty (the clock is not set) and filled, the review, and the review of a time older than the last one seen.
    void timeSetScreens_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QString>("textSize");
        QTest::newRow("720p") << QSize(1280, 720) << QString();
        QTest::newRow("1366x768") << QSize(1366, 768) << QString();
        QTest::newRow("720p x-large") << QSize(1280, 720) << QStringLiteral("x-large");
    }
    void timeSetScreens() {
        QFETCH(QSize, size);
        QFETCH(QString, textSize);
        struct Scene { const char* name; bool filled, review, older; };
        const Scene scenes[] = {
            {"settings-timeset-entry-empty", false, false, false},
            {"settings-timeset-entry-filled", true, false, false},
            {"settings-timeset-review", true, true, false},
            {"settings-timeset-review-older", true, true, true},
        };
        const QString tag = sizeTag(size) + (textSize.isEmpty() ? QString() : QLatin1Char('-') + textSize);
        for (const Scene& sc : scenes) {
            common::CivilDateTime wall;
            wall.date = common::CivilDate{2027, 3, 15};
            wall.hour = 12;
            // if and else, not a conditional between two readings: GCC 8 takes that for a use of an uninitialised value
            time::TimeReading shown;
            if (sc.filled) shown = reading(wall, kDoubt, time::TimeQuestion::Confirm);
            else shown = reading(wall, time::kTimeWarningBeforeBuild, time::TimeQuestion::BeforeBuild);
            ScenePort port(shown);
            port.older = sc.older;
            SettingsFixture f;
            f.startSettings();
            f.win().resize(size);
            if (!textSize.isEmpty()) QVERIFY(f.cfg().update([&](config::Config& c) { c.textSize = textSize; }).ok());
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            TimeSetDialog* d = s->openTimeSet();
            QVERIFY(d);
            settle(f);
            d->grab();   // the guard of the step counts from its first paint
            if (sc.filled) {
                // a doubted date is not filled in: 15/3/2027 is typed
                for (const int key : {int(Qt::Key_1), int(Qt::Key_5), int(Qt::Key_Left), int(Qt::Key_3), int(Qt::Key_Left), int(Qt::Key_2), int(Qt::Key_0), int(Qt::Key_2), int(Qt::Key_7), int(Qt::Key_Left)}) f.key(key);
                f.key(Qt::Key_9);
                f.key(Qt::Key_Left);
                f.key(Qt::Key_0);
                f.key(Qt::Key_5);
                f.key(Qt::Key_Left);
                f.key(Qt::Key_Up);
                f.key(Qt::Key_Left);
            }
            if (sc.review) f.key(Qt::Key_Return);
            settle(f);
            QCOMPARE(int(d->flow().step()), int(sc.review ? TimeSetFlow::Step::Review : TimeSetFlow::Step::Entry));
            const QString why = testutil::compareGolden(d->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QString::fromLatin1(sc.name) + tag);
            QVERIFY2(why.isEmpty(), qPrintable(why));
        }
    }

    // The panel of a phone's proposal: a correction with the difference and the seconds left, and the question of a phone that only agrees.
    void timeConfirmPanels() {
        struct Scene { const char* name; bool ackOnly; std::int64_t offsetMs; };
        const QVector<Scene> scenes = {{"time-confirm-panel", false, 190 * 60000LL}, {"time-confirm-panel-ahead", false, -125 * 60000LL}, {"time-confirm-ack", true, 40000}};
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            QImage behindPicture;   // the first scene's picture: «الشاشة متأخرة»; the second must not be the same picture
            for (const Scene& sc : scenes) {
                SettingsFixture f;
                f.startSettings();
                f.win().resize(size);
                ScenePanelBackend backend;
                f.hub->setTimeProposalBackend(&backend);
                TimeProposalInfo info;
                info.id = 4;
                info.deviceName = QStringLiteral("جوال الإمام");
                info.ackOnly = sc.ackOnly;
                info.offsetMs = sc.offsetMs;
                info.expiresInMs = 45000;
                info.currentWall = common::CivilDateTime{{2025, 10, 9}, 12, 0, 0};
                // the proposed time is the wall's plus the offset (the panel counts its difference from the two times): a negative offset is a phone BEHIND the wall,
                // «الشاشة متقدمة». (Every scene stays inside the day.)
                const std::int64_t proposedSeconds = (info.currentWall.hour * 3600 + info.currentWall.minute * 60 + info.currentWall.second) + sc.offsetMs / 1000;
                QVERIFY(proposedSeconds >= 0 && proposedSeconds < 86400);
                info.proposedWall = common::CivilDateTime{info.currentWall.date, static_cast<int>(proposedSeconds / 3600), static_cast<int>(proposedSeconds / 60 % 60),
                                                          static_cast<int>(proposedSeconds % 60)};
                backend.info = info;
                emit backend.changed();
                auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
                QVERIFY(p);
                settle(f);
                if (!sc.ackOnly) {   // the line says which way: ahead or behind, with the distance the offset names
                    const std::int64_t away = sc.offsetMs < 0 ? -sc.offsetMs : sc.offsetMs;
                    QCOMPARE(p->texts().difference, str(sc.offsetMs < 0 ? Str::TimeDiffAhead : Str::TimeDiffBehind).arg(durationText(away)));
                }
                const QImage picture = p->grab().toImage();
                if (sc.offsetMs > 0 && !sc.ackOnly) behindPicture = picture;
                else if (sc.offsetMs < 0) QVERIFY2(picture != behindPicture, "the «ahead» panel is the same picture as the «behind» one");
                const QString why = testutil::compareGolden(picture, QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QString::fromLatin1(sc.name) + sizeTag(size));
                QVERIFY2(why.isEmpty(), qPrintable(why));
            }
        }
    }

    /// The end of the advanced tab. R9: the two lines that say why the update does not install by itself, and the button under them; ruling 716: the same with
    /// automatic updates off. D12: asked for, the
    /// line in the button's place. D8: the version that failed here.
    void theUpdatePanel_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("phase");
        QTest::addColumn<int>("wait");
        QTest::addColumn<QString>("failed");
        QTest::addColumn<QString>("focus");   // the list scrolls to it
        using P = UpdateStatus::Phase;
        using W = UpdateStatus::Wait;
        QTest::newRow("unset clock") << QStringLiteral("settings-update-clock-unset") << int(P::Ready) << int(W::ClockUnset) << QString()
                                     << QStringLiteral("update.install");
        QTest::newRow("lost at restart") << QStringLiteral("settings-update-clock-lost") << int(P::Ready) << int(W::ClockLostAtRestart) << QString()
                                         << QStringLiteral("update.install");   // at 1280x720 only (ruling 760): theUpdateLinesFitAtEveryTextSize has the rest
        QTest::newRow("automatic updates off") << QStringLiteral("settings-update-auto-off") << int(P::Ready) << int(W::AutoOff) << QString()
                                               << QStringLiteral("update.install");
        QTest::newRow("waits for the settings") << QStringLiteral("settings-update-waiting") << int(P::Ready) << int(W::CloseSettings) << QString()
                                               << QStringLiteral("update.install");   // just pressed: its place is the line now
        QTest::newRow("failed here") << QStringLiteral("settings-update-failed-version") << int(P::UpToDate) << int(W::None) << QStringLiteral("1.0.4")
                                     << QStringLiteral("update.action");
    }
    void theUpdatePanel() {
        QFETCH(QString, name);
        QFETCH(int, phase);
        QFETCH(int, wait);
        QFETCH(QString, failed);
        QFETCH(QString, focus);
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            if (wait == int(UpdateStatus::Wait::ClockLostAtRestart) && size.width() != 1280) continue;
            SettingsFixture f;
            f.startSettings();
            if (wait == int(UpdateStatus::Wait::AutoOff)) QVERIFY(f.cfg().update([](config::Config& c) { c.updateAuto = false; }).ok());   // the switch above it
            HeldUpdate held;
            held.st.phase = UpdateStatus::Phase(phase);
            held.st.wait = UpdateStatus::Wait(wait);
            held.st.currentVersion = QStringLiteral("1.0.3");
            held.st.version = QStringLiteral("1.0.4");
            held.st.failedVersion = failed;
            f.hub->setUpdateBackend(&held);
            f.win().resize(size);
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            s->setTab(Tab::Update);
            s->focusRow(focus);
            settle(f);
            QCOMPARE(s->size(), size);
            const QString why = testutil::compareGolden(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR),
                                                        QStringLiteral("%1-%2x%3").arg(name).arg(size.width()).arg(size.height()));
            QVERIFY2(why.isEmpty(), qPrintable(why));
            f.hub->setUpdateBackend(nullptr);   // before `held` goes
        }
    }

    void gateAndDialogs() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-gate");
        s->submitGatePin(QStringLiteral("1111"));
        QVERIFY(s->gatePanel()->checking());   // painted before the answer comes (nothing is processed between the call and the grab)
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-gate-checking");
        QTRY_VERIFY_WITH_TIMEOUT(!s->gatePanel()->checking(), 20000);
        s->submitGatePin(QStringLiteral("2468"));
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLocked(), 20000);
        s->setTab(Tab::Prayer);
        s->activateRow(QStringLiteral("method"));
        auto* d = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(d);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(d->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-choice-list");
    }

    // UX-D22 (ruling 818): the «تم الحفظ» toast with its second line, which names the undo row by its label and its tab: the whole window, at the three
    // sizes of the wall PCs, and at 720p with the largest text, where the room is least.
    void theUndoToast_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QString>("textSize");
        QTest::newRow("720p") << QSize(1280, 720) << QString();
        QTest::newRow("1366x768") << QSize(1366, 768) << QString();
        QTest::newRow("1080p") << QSize(1920, 1080) << QString();
        QTest::newRow("720p x-large") << QSize(1280, 720) << QStringLiteral("x-large");
    }
    void theUndoToast() {
        QFETCH(QSize, size);
        QFETCH(QString, textSize);
        const QString tag = QStringLiteral("-%1x%2").arg(size.width()).arg(size.height()) + (textSize.isEmpty() ? QString() : QLatin1Char('-') + textSize);
        SettingsFixture f;
        f.startSettings();
        // through the config: the save that brings the toast sets the theme's size from it, so a size given to the theme alone would be gone
        if (!textSize.isEmpty()) QVERIFY(f.cfg().update([&](config::Config& c) { c.textSize = textSize; }).ok());
        f.win().resize(size);
        QCoreApplication::processEvents();
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        QVERIFY(s->model()->toggle(QStringLiteral("feature.maghribPivot")).ok());
        QVERIFY(f.win().toasts()->isShowing());
        QVERIFY(f.win().rect().contains(f.win().toasts()->geometry()));
        settle(f);
        const QString why = testutil::compareGolden(f.win().grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QStringLiteral("settings-undo-toast") + tag);
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }

    // UX-D10: the card of the forgotten PIN in its two ends (a usable store, no stick, a contact; a lockout, a stick without the name, no contact),
    // the gate and the quit dialog with their third button, and the gate that cannot read the store. At the three sizes, and at 720p with the
    // largest text, where the room is least.
    void theForgottenPin_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QString>("textSize");
        QTest::newRow("720p") << QSize(1280, 720) << QString();
        QTest::newRow("1366x768") << QSize(1366, 768) << QString();
        QTest::newRow("1080p") << QSize(1920, 1080) << QString();
        QTest::newRow("720p x-large") << QSize(1280, 720) << QStringLiteral("x-large");
    }
    void theForgottenPin() {
        QFETCH(QSize, size);
        QFETCH(QString, textSize);
        const QString tag = QStringLiteral("-%1x%2").arg(size.width()).arg(size.height()) + (textSize.isEmpty() ? QString() : QLatin1Char('-') + textSize);
        QStringList wrong;   // every picture is looked at (and, when asked, written) before the test fails
        auto shot = [&](SettingsFixture& f, QWidget* w, const char* name) {
            settle(f);
            const QString why = testutil::compareGolden(w->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QString::fromLatin1(name) + tag);
            if (!why.isEmpty()) wrong << why;
        };
        auto look = [&](SettingsFixture& f) {
            if (!textSize.isEmpty()) f.rt->host().theme.setTextSize(textSize);
            f.win().resize(size);
            QCoreApplication::processEvents();
        };
        const QString cardId = QString::fromLatin1(shell::ids::kPinHelp);
        {
            SettingsFixture f;
            f.startSettings();
            QVERIFY(f.cfg().update([](config::Config& c) { c.supportContact = QStringLiteral("أبو أحمد 055 123 4567"); }).ok());
            QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
            look(f);
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            if (!tag.endsWith(QLatin1String("-1280x720"))) shot(f, s, "settings-gate");   // that one is "settings-gate" of gateAndDialogs
            shell::Overlay* card = f.ov().open(cardId);
            QVERIFY(card);
            shot(f, card, "pin-help");
            f.ov().closeTop();
            f.ov().closeTop();
            f.win().close();
            auto* quit = qobject_cast<shell::QuitDialog*>(f.ov().top());
            QVERIFY(quit);
            shot(f, quit, "quit-pin");
        }
        {
            SettingsFixture f;
            f.startSettings();
            QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
            for (int i = 0; i < security::kPinMaxFailures; ++i) QVERIFY(!f.secrets().authorize(QStringLiteral("1357")).granted());
            look(f);
            QVERIFY(f.openSettings());
            shell::Overlay* card = f.ov().open(cardId);
            QVERIFY(card);
            f.hub->setPinStick(PinStick::NoName);
            shot(f, card, "pin-help-locked-no-name");
        }
        {
            SettingsFixture f;
            f.start({{"settings", &mithnah::app::registerFeature_settings}}, [](const QString& dir) {
                QFile file(dir + QStringLiteral("/secrets.json"));
                QVERIFY(file.open(QIODevice::WriteOnly));
                file.write("{ this is not json");
            });
            look(f);
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            shot(f, s, "settings-gate-unavailable");
            // UX-D1: the quit dialog on the same unreadable store: the title, the hint, the support code and whom to call, in its own panel
            f.ov().closeTop();
            f.win().close();
            auto* quit = qobject_cast<shell::QuitDialog*>(f.ov().top());
            QVERIFY(quit);
            QCOMPARE(quit->mode(), shell::QuitDialog::Mode::Unavailable);
            shot(f, quit, "quit-unavailable");
        }
        {
            // UX-D1: a wrong PIN at the gate and at the quit dialog: the title with the attempts left, then what to do (the answer comes from the worker)
            SettingsFixture f;
            f.startSettings();
            QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
            look(f);
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            s->submitGatePin(QStringLiteral("1357"));
            QTRY_VERIFY_WITH_TIMEOUT(!s->gatePanel()->checking(), 20000);
            shot(f, s, "settings-gate-wrong");
            f.ov().closeTop();
            f.win().close();
            auto* quit = qobject_cast<shell::QuitDialog*>(f.ov().top());
            QVERIFY(quit);
            quit->submitPin(QStringLiteral("1357"));
            QTRY_VERIFY_WITH_TIMEOUT(!quit->checking(), 20000);
            shot(f, quit, "quit-pin-wrong");
        }
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join(QLatin1Char('\n'))));
    }
};

QTEST_MAIN(TestSettingsGolden)
#include "test_settings_golden.moc"
