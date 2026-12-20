// Screenshot goldens of the settings screen: every tab, the PIN gate (also after a wrong PIN) and a choice list.
#include <QTest>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "settings/dialogs.h"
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
        qputenv("MITHNAH_CONTENT_DIR", QByteArrayLiteral(MITHNAH_CONTENT_DIR));   // the zone rules the location tab reads (shell::place::defaultTzDir)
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
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-basics");
        s->setTab(Tab::Prayer);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-prayer");
        s->setTab(Tab::Location);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-location-default-warning");
        s->setTab(Tab::Advanced);
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-advanced");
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
            {Tab::Basics, QStringLiteral("mosqueName"), QStringLiteral("settings-row-mosque-name-number")},
            {Tab::Basics, QStringLiteral("imamName"), QStringLiteral("settings-row-imam-number")},
            {Tab::Basics, QStringLiteral("announcementText"), QStringLiteral("settings-row-announcement-number")},
            {Tab::Location, QStringLiteral("location.name"), QStringLiteral("settings-row-place-name-number")},
            {Tab::Advanced, QStringLiteral("supportContact"), QStringLiteral("settings-row-contact-number")},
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
            QString why = testutil::compareGolden(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QStringLiteral("settings-basics-") + tag);
            QVERIFY2(why.isEmpty(), qPrintable(why));
            s->setTab(Tab::Advanced);
            settle(f);
            why = testutil::compareGolden(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QStringLiteral("settings-advanced-") + tag);
            QVERIFY2(why.isEmpty(), qPrintable(why));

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
            s->setTab(Tab::Advanced);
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
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-gate-wrong");
        s->submitGatePin(QStringLiteral("2468"));
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLocked(), 20000);
        s->setTab(Tab::Prayer);
        s->activateRow(QStringLiteral("method"));
        auto* d = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(d);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(d->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-choice-list");
    }
};

QTEST_MAIN(TestSettingsGolden)
#include "test_settings_golden.moc"
