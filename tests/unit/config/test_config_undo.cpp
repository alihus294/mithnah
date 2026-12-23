// Work order 3A: undo (10 entries, field-level, security and onboarding fields excluded, 2 s coalescing, no phantom entries) and
// the Arabic diff summaries (old labels byte for byte except the ten of ruling 858, a label for every leaf).
#include <QtTest>

#include <QFile>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QVector>

#include <algorithm>

#include "config_test_support.h"

using namespace mithnah;
using namespace mithnah::config;
using namespace configtest;
using storage::MemoryFileOps;

namespace {

struct Loaded {
    MemoryFileOps fs;
    common::FakeClock clk{common::UtcMs{kT0}, 3 * 3600};
    std::unique_ptr<Rig> rig;
    Loaded() {
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("الأصل"))));
        rig = std::make_unique<Rig>(fs, clk);
        rig->store.load();
    }
    ConfigStore& store() { return rig->store; }
    bool set(const std::function<void(Config&)>& f) { return store().update(f).ok(); }
};

}  // namespace

class TestConfigUndo : public QObject {
    Q_OBJECT
private slots:
    void undoRestoresTheChangedFieldsOnly() {
        Loaded t;
        QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("أ"); }));
        t.clk.advanceMs(5000);
        QVERIFY(t.set([](Config& c) { c.adjustmentsMinutes[0] = 2; }));
        QCOMPARE(t.store().undoList().size(), 2);
        QSignalSpy spy(&t.store(), &ConfigStore::changed);
        const auto r = t.store().undo();
        QVERIFY(r.ok());
        QCOMPARE(r.value().origin, Origin::Undo);
        QCOMPARE(t.store().config().adjustmentsMinutes[0], 0);
        QCOMPARE(t.store().config().mosqueName, QStringLiteral("أ"));
        QCOMPARE(spy.count(), 1);
        QVERIFY(t.store().undo().ok());
        QCOMPARE(t.store().config().mosqueName, QStringLiteral("الأصل"));
        QCOMPARE(codeOf(t.store().undo()), std::string(kErrNothingToUndo));
        // Undo is a normal saved change: a fresh store reads the undone state.
        Rig reread(t.fs, t.clk);
        reread.store.load();
        QCOMPARE(reread.store.config().mosqueName, QStringLiteral("الأصل"));
    }

    // 1.0.6: a notice whose time is over is switched off in the saved settings, so that a restart does not bring it back; it is nobody's edit, so «تراجع»
    // never brings it back either.
    void anEndedAnnouncementIsSwitchedOffWithoutAnUndoEntry() {
        Loaded t;
        const QString text = QStringLiteral("مجلس الفاتحة بعد صلاة المغرب");
        QVERIFY(t.set([&text](Config& c) {
            c.announcementText = text;
            c.features.announcementBanner = true;
            c.announcementAutoHideSeconds = 3600;
        }));
        const int undoBefore = t.store().undoList().size();
        QSignalSpy spy(&t.store(), &ConfigStore::changed);
        const auto r = t.store().endAnnouncement(text);
        QVERIFY(r.ok());
        QCOMPARE(r.value().origin, Origin::Timer);
        QCOMPARE(r.value().fields.size(), 1);
        QVERIFY(r.value().touches(QStringLiteral("features.announcementBanner")));
        QCOMPARE(spy.count(), 1);
        QVERIFY(!t.store().config().features.announcementBanner);
        QCOMPARE(t.store().config().announcementText, text);   // the words stay for the next time
        QCOMPARE(t.store().config().announcementAutoHideSeconds, 3600);
        QCOMPARE(t.store().undoList().size(), undoBefore);
        Rig reread(t.fs, t.clk);
        reread.store.load();
        QVERIFY(!reread.store.config().features.announcementBanner);
        // a second end changes nothing and writes nothing
        const auto again = t.store().endAnnouncement(text);
        QVERIFY(again.ok() && again.value().fields.isEmpty());
        QCOMPARE(spy.count(), 1);
    }

    void anEndedAnnouncementNeverTouchesAnotherText() {
        Loaded t;
        QVERIFY(t.set([](Config& c) {
            c.announcementText = QStringLiteral("إعلان جديد");
            c.features.announcementBanner = true;
        }));
        QSignalSpy spy(&t.store(), &ConfigStore::changed);
        const auto r = t.store().endAnnouncement(QStringLiteral("إعلان قديم"));
        QVERIFY(r.ok() && r.value().fields.isEmpty());
        QVERIFY(t.store().config().features.announcementBanner);
        QCOMPARE(spy.count(), 0);
    }

    void anEndedAnnouncementThatCannotBeSavedChangesNothing() {
        Loaded t;
        const QString text = QStringLiteral("إعلان");
        QVERIFY(t.set([&text](Config& c) {
            c.announcementText = text;
            c.features.announcementBanner = true;
        }));
        t.fs.injectFailure(MemoryFileOps::Op::Replace, kConfig, storage::kErrIo, 1);
        QVERIFY(!t.store().endAnnouncement(text).ok());
        QVERIFY(t.store().config().features.announcementBanner);
    }

    // A backup that is shown and could not be saved yet: a timer must not be what writes it over the damaged file.
    void anEndedAnnouncementDoesNotSaveARestore() {
        MemoryFileOps fs;
        const common::FakeClock clk{common::UtcMs{kT0}, 3 * 3600};
        const QString text = QStringLiteral("إعلان");
        {
            Rig rig(fs, clk);
            rig.store.load();
            QVERIFY(rig.store.update([&text](Config& c) {
                c = namedConfig(QStringLiteral("الأصل"));
                c.announcementText = text;
                c.features.announcementBanner = true;
            }).ok());   // the day's backup is taken with it
        }
        fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
        fs.putDurable(storage::DurableFiles::lastGoodPath(kConfig), QByteArrayLiteral("{torn too"));
        fs.injectFailure(MemoryFileOps::Op::Replace, kConfig, storage::kErrNoSpace, 1);
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::RestoredFromBackup);
        QCOMPARE(rig.store.config().announcementText, text);
        const QByteArray before = fs.readAll(kConfig).valueOr(QByteArray());
        QSignalSpy spy(&rig.store, &ConfigStore::changed);
        const auto r = rig.store.endAnnouncement(text);
        QVERIFY(r.ok() && r.value().fields.isEmpty());
        QCOMPARE(fs.readAll(kConfig).valueOr(QByteArray()), before);
        QVERIFY(rig.store.config().features.announcementBanner);
        QCOMPARE(spy.count(), 0);
    }

    void noOpsAndFailedSavesLeaveNoPhantomEntry() {
        Loaded t;
        QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("الأصل"); }));  // same value
        QVERIFY(t.set([](Config&) {}));
        QVERIFY(!t.store().canUndo());
        t.fs.injectFailure(MemoryFileOps::Op::Replace, kConfig, storage::kErrIo, 1);
        QVERIFY(!t.set([](Config& c) { c.mosqueName = QStringLiteral("لن يحفظ"); }));
        QVERIFY2(!t.store().canUndo(), "a failed save must not leave an undo entry (old defect 8)");
        QVERIFY(!t.set([](Config& c) { c.maghribDelayMinutes = 99; }));  // invalid
        QVERIFY(!t.store().canUndo());
    }

    void failedUndoSaveKeepsTheEntry() {
        Loaded t;
        QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("أ"); }));
        QSignalSpy spy(&t.store(), &ConfigStore::changed);
        t.fs.injectFailure(MemoryFileOps::Op::Replace, kConfig, storage::kErrIo, 1);
        QCOMPARE(codeOf(t.store().undo()), std::string(kErrSaveFailed));
        QVERIFY(t.store().canUndo());
        QCOMPARE(t.store().config().mosqueName, QStringLiteral("أ"));
        QCOMPARE(spy.count(), 0);
        QVERIFY(t.store().undo().ok());
        QCOMPARE(t.store().config().mosqueName, QStringLiteral("الأصل"));
    }

    void coalescesTheSameFieldWithinTwoSeconds() {
        Loaded t;
        for (const char* s : {"م", "مس", "مسج", "مسجد"}) {
            QVERIFY(t.set([s](Config& c) { c.mosqueName = QString::fromUtf8(s); }));
            t.clk.advanceMs(1500);  // sliding window: each keystroke within 2 s of the last
        }
        QCOMPARE(t.store().undoList().size(), 1);
        QCOMPARE(t.store().undoList().at(0).summariesAr, QStringList{QStringLiteral("اسم المسجد: من الأصل إلى مسجد")});
        t.clk.advanceMs(2001);
        QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("مسجد الكوفة"); }));
        QCOMPARE(t.store().undoList().size(), 2);
        // A different field never coalesces.
        QVERIFY(t.set([](Config& c) { c.imamName = QStringLiteral("الشيخ"); }));
        QCOMPARE(t.store().undoList().size(), 3);
    }

    void coalescingBackToTheStartDropsTheEntry() {
        Loaded t;
        QVERIFY(t.set([](Config& c) { c.adjustmentsMinutes[4] = 1; }));
        t.clk.advanceMs(300);
        QVERIFY(t.set([](Config& c) { c.adjustmentsMinutes[4] = 0; }));
        QVERIFY2(!t.store().canUndo(), "+1 then -1 within the window is no change: no phantom entry");
    }

    /// The two seconds are real time (ruling 621, B8): setting the PC's clock between two keystrokes neither splits an entry nor joins two.
    void settingThePcsClockDoesNotMoveTheWindow() {
        for (const std::int64_t jump : {std::int64_t(-60000), 3000 * common::kMsPerDay}) {
            Loaded t;
            QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("أ"); }));
            t.clk.setUtc(common::UtcMs{kT0 + jump});
            t.clk.advanceMs(1500);
            QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("ب"); }));
            QCOMPARE(t.store().undoList().size(), 1);
            t.clk.advanceMs(2001);
            t.clk.setUtc(common::UtcMs{kT0 + jump + 1500});   // the clock says no time has passed
            QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("ج"); }));
            QCOMPARE(t.store().undoList().size(), 2);
        }
    }

    void depthIsTen() {
        Loaded t;
        for (int i = 1; i <= 13; ++i) {
            t.clk.advanceMs(3000);
            QVERIFY(t.set([i](Config& c) { c.announcementAutoHideSeconds = i; }));
        }
        QCOMPARE(t.store().undoList().size(), kUndoDepth);
        for (int i = 0; i < kUndoDepth; ++i) QVERIFY(t.store().undo().ok());
        QCOMPARE(t.store().config().announcementAutoHideSeconds, 3);  // the 10 newest were undone, 1..3 were dropped
        QVERIFY(!t.store().canUndo());
    }

    // Undo never touches the security and onboarding fields (old defect 8: undo restored the PIN hash and the kiosk lock).
    void securityAndOnboardingFieldsAreNeverUndone() {
        Loaded t;
        QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("أ"); }));
        t.clk.advanceMs(5000);
        // Only excluded fields: no entry at all.
        QVERIFY(t.set([](Config& c) { c.features.kioskLock = true; }));
        QVERIFY(t.set([](Config& c) { c.onboardingCompleted = false; }));
        QCOMPARE(t.store().undoList().size(), 1);
        // A mixed change records the undoable part only.
        t.clk.advanceMs(5000);
        QVERIFY(t.set([](Config& c) {
            c.features.kioskLock = false;
            c.hideAsr = true;
        }));
        QCOMPARE(t.store().undoList().size(), 2);
        QCOMPARE(t.store().undoList().at(0).summariesAr, QStringList{QStringLiteral("إخفاء العصر: من معطَّل إلى مُفعَّل")});
        QVERIFY(t.set([](Config& c) { c.features.kioskLock = true; }));
        // Undo everything: the lock stays on, onboarding stays as set.
        QVERIFY(t.store().undo().ok());
        QVERIFY(t.store().undo().ok());
        QVERIFY(!t.store().config().hideAsr);
        QCOMPARE(t.store().config().mosqueName, QStringLiteral("الأصل"));
        QVERIFY(t.store().config().features.kioskLock);
        QVERIFY(!t.store().config().onboardingCompleted);
        QVERIFY(!t.store().canUndo());
    }

    void undoIsNeverCoalescedIntoAfterwards() {
        Loaded t;
        QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("أ"); }));
        t.clk.advanceMs(500);
        QVERIFY(t.set([](Config& c) { c.imamName = QStringLiteral("ب"); }));
        QVERIFY(t.store().undo().ok());
        t.clk.advanceMs(100);
        QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("ج"); }));
        QCOMPARE(t.store().undoList().size(), 2);
        QVERIFY(t.store().undo().ok());
        QCOMPARE(t.store().config().mosqueName, QStringLiteral("أ"));
    }

    void replaceAllClearsUndo() {
        Loaded t;
        QVERIFY(t.set([](Config& c) { c.mosqueName = QStringLiteral("أ"); }));
        QVERIFY(t.store().replaceAll(namedConfig(QStringLiteral("مستورد"))).ok());
        QVERIFY(!t.store().canUndo());
    }

    // --- Arabic summaries ---
    void oldLabelsAreKeptByteForByte() {
        // The old labels, frozen byte for byte in tests/fixtures/legacy-src (a copy of the old app's prayer-times/index.js; see its README.md).
        // The change list is not stored: UndoListItem::summariesAr is built from the live labels when the screen asks (config_store.h), so no file an older version
        // wrote needs an old label, and this is a parity pin, not a compatibility contract. Ruling 858 (lane S1, rows 11.1-11.10) deliberately changed TEN of the
        // old labels to the glossary's words; they are listed here with the old text (which the fixture must still hold) and the new one (which fieldLabelAr must give).
        // Every other old label stays byte for byte, and a label may leave this table only by being changed back.
        struct Changed {
            QString key, legacy, now;
        };
        const QVector<Changed> changed = {
            {QStringLiteral("location.name"), QStringLiteral("الموقع"), QStringLiteral("اسم الموقع")},
            {QStringLiteral("clockFormat"), QStringLiteral("صيغة الساعة"), QStringLiteral("نظام عرض الساعة")},
            {QStringLiteral("announcementText"), QStringLiteral("نصّ الإعلان"), QStringLiteral("نص الإعلان")},
            {QStringLiteral("announcementAutoHideSeconds"), QStringLiteral("مدّة الإعلان"), QStringLiteral("إخفاء الإعلان تلقائياً")},
            {QStringLiteral("supportContact"), QStringLiteral("جهة الدعم"), QStringLiteral("الدعم")},
            {QStringLiteral("features.announcementBanner"), QStringLiteral("شريط الإعلانات"), QStringLiteral("شريط الإعلان")},
            {QStringLiteral("features.maghribPivot"), QStringLiteral("محور المغرب"), QStringLiteral("احتساب المناسبات من المغرب إلى المغرب")},
            {QStringLiteral("features.autoContentToday"), QStringLiteral("فتح دعاء اليوم تلقائياً"), QStringLiteral("إظهار بطاقة دعاء اليوم في المكتبة")},
            {QStringLiteral("features.kioskLock"), QStringLiteral("قفل العرض"), QStringLiteral("قفل الشاشة")},
            {QStringLiteral("features.configBackup"), QStringLiteral("النسخ الاحتياطي"), QStringLiteral("النسخ الاحتياطي للإعدادات")},
        };
        int changedSeen = 0;
        // The Electron-era src/ tree is never read. A missing fixture FAILS: this guarantee must never turn into a silent skip.
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/fixtures/legacy-src/main/prayer-times/index.js"));
        QVERIFY2(f.open(QIODevice::ReadOnly), "tests/fixtures/legacy-src/main/prayer-times/index.js is missing: the old-label guarantee cannot be checked");
        const QString js = QString::fromUtf8(f.readAll());
        const QRegularExpression re(QStringLiteral("(?:^|[\\s,{])'?([A-Za-z.]+)'?:\\s*'([^']*)'"), QRegularExpression::MultilineOption);
        const int start = js.indexOf(QStringLiteral("const FIELD_LABELS_AR"));
        const int end = js.indexOf(QStringLiteral("function formatVal"));
        QVERIFY(start > 0 && end > start);
        auto it = re.globalMatch(js.mid(start, end - start));
        int checked = 0;
        const int prayers = js.indexOf(QStringLiteral("const PRAYER_LABELS_AR"), start) - start;
        const int features = js.indexOf(QStringLiteral("const FEATURE_LABELS_AR"), start) - start;
        while (it.hasNext()) {
            const auto m = it.next();
            QString k = m.captured(1);
            if (k == QLatin1String("hijriShift") || k == QLatin1String("settingsPin") || k == QLatin1String("largeText")) continue;
            if (m.capturedStart() > features) k = QStringLiteral("features.") + k;
            if (m.capturedStart() > prayers && m.capturedStart() < features) {
                QCOMPARE(fieldLabelAr(QStringLiteral("adjustmentsMinutes.") + k), QStringLiteral("تعديل ") + m.captured(2));
            } else {
                const auto c = std::find_if(changed.cbegin(), changed.cend(), [&k](const Changed& x) { return x.key == k; });
                if (c != changed.cend()) {
                    QCOMPARE(m.captured(2), c->legacy);   // the frozen fixture still says what the old app said
                    QCOMPARE(fieldLabelAr(k), c->now);
                    ++changedSeen;
                } else {
                    QCOMPARE(fieldLabelAr(k), m.captured(2));
                }
            }
            ++checked;
        }
        qInfo("old labels compared: %d (%d of them changed by ruling 858)", checked, changedSeen);
        QVERIFY(checked >= 20);
        QCOMPARE(changedSeen, static_cast<int>(changed.size()));   // every entry of the table met its old label in the fixture
    }

    void everyLeafHasALabelAndANonEmptySummary() {
        const QStringList keys = allLeafKeys();
        QVERIFY(keys.size() >= 40);
        for (const QString& k : keys) {
            QVERIFY2(!fieldLabelAr(k).isEmpty(), qPrintable(k));
            QVERIFY(!summarizeChangeAr(FieldChange{k, QJsonValue(1), QJsonValue(2)}).startsWith(k));
        }
        // A coordinate change with the same name is visible (the old table showed nothing for it).
        Config a = defaultConfig();
        a.location.lat = 32.0256;
        Config b = a;
        b.location.lat = 26.2;
        const auto d = diffConfigs(a, b);
        QCOMPARE(d.size(), 1);
        QCOMPARE(summarizeChangeAr(d.at(0)), QStringLiteral("خط العرض: من 32.0256 إلى 26.2"));
    }

    /// Row 74: the names in the change list, written out here (never read from the shared table). Only the six prayers with an adjustment have a label.
    void thePrayerNamesAreTheseWords() {
        const auto label = [](const char* key) { return fieldLabelAr(QStringLiteral("adjustmentsMinutes.") + QLatin1String(key)); };
        QCOMPARE(label("fajr"), QStringLiteral("تعديل الفجر"));
        QCOMPARE(label("sunrise"), QStringLiteral("تعديل الشروق"));
        QCOMPARE(label("dhuhr"), QStringLiteral("تعديل الظهر"));
        QCOMPARE(label("asr"), QStringLiteral("تعديل العصر"));
        QCOMPARE(label("maghrib"), QStringLiteral("تعديل المغرب"));
        QCOMPARE(label("isha"), QStringLiteral("تعديل العشاء"));
        for (const char* other : {"midnight", "jumuah", "x"}) QVERIFY2(label(other).isEmpty(), other);
    }

    void summaryFormats() {
        QCOMPARE(summarizeChangeAr(FieldChange{QStringLiteral("adjustmentsMinutes.fajr"), QJsonValue(0), QJsonValue(2)}),
                 QStringLiteral("تعديل الفجر: من 0 إلى 2 د"));
        QCOMPARE(summarizeChangeAr(FieldChange{QStringLiteral("features.qiblaDisplay"), QJsonValue(false), QJsonValue(true)}),
                 QStringLiteral("عرض القبلة: من معطَّل إلى مُفعَّل"));
        QCOMPARE(summarizeChangeAr(FieldChange{QStringLiteral("announcementText"), QJsonValue(QString()), QJsonValue(QStringLiteral("أهلاً"))}),
                 QStringLiteral("نص الإعلان: من (فارغ) إلى أهلاً"));
        QCOMPARE(summarizeChangeAr(FieldChange{QStringLiteral("textSize"), QJsonValue(QStringLiteral("large")), QJsonValue(QStringLiteral("x-large"))}),
                 QStringLiteral("حجم الخط: من كبير إلى كبير جداً"));
        QCOMPARE(summarizeChangeAr(FieldChange{QStringLiteral("hijriCorrection"), QJsonValue(QJsonValue::Null),
                                               QJsonObject{{"year", 1447}, {"month", 9}, {"deltaDays", 1}}}),
                 QStringLiteral("تصحيح الشهر الهجري الحالي: من (فارغ) إلى +1 (1447/9)"));
    }
};

QTEST_GUILESS_MAIN(TestConfigUndo)
#include "test_config_undo.moc"
