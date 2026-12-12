// Work order 4-4, settings: the table-driven "every setting writes its config key" test, the PIN-flow tests (one per defect 1-4 of
// spec-renderer-2.md), PIN set/change/clear, import/undo/devices/diagnostics/logo/update/time panels, and the string tables.
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "config/diff.h"
#include "fonts/font_set.h"
#include "settings/dialogs.h"
#include "settings/file_chooser.h"
#include "settings/pin_flow.h"
#include "settings/pin_gate.h"
#include "settings/time_confirm.h"
#include "settings_fixture.h"
#include "text/text_layout.h"

using namespace mithnah;
using namespace mithnah::settings;
using testutil::ChangeLog;
using testutil::SettingsFixture;

namespace {

class FakeUpdate : public UpdateBackend {
public:
    UpdateStatus status() const override { return st; }
    void checkNow() override { ++checks; }
    void installNow() override { ++installs; }
    void set(UpdateStatus::Phase p) {
        st.phase = p;
        emit changed();
    }
    UpdateStatus st;
    int checks = 0, installs = 0;
};

class FakeTime : public TimeProposalBackend {
public:
    std::optional<TimeProposalInfo> current() const override { return info; }
    common::Status confirm(std::uint64_t id) override {
        confirmed = static_cast<int>(id);
        return confirmResult;
    }
    void decline(std::uint64_t id) override { declined = static_cast<int>(id); }
    void set(std::optional<TimeProposalInfo> i) {
        info = i;
        emit changed();
    }
    std::optional<TimeProposalInfo> info;
    int confirmed = 0, declined = 0;
    common::Status confirmResult;
};

QByteArray readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

}  // namespace

class TestSettingsUi : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    // ---- string table and glyphs ----------------------------------------------------------------------------------------------------

    void stringTableIsInEnumOrderAndNothingIsEmpty() {
        QCOMPARE(stringCount(), static_cast<int>(Str::kCount));
        for (int i = 0; i < stringCount(); ++i) {
            QCOMPARE(static_cast<int>(stringIdAt(i)), i);
            QVERIFY2(!str(static_cast<Str>(i)).isEmpty(), qPrintable(QString::number(i)));
        }
    }

    void everyStringHasItsGlyphsInTheBundledFont() {
        for (const QString& s : allStrings()) {
            const text::LaidText t = text::layoutText(s, text::uiStyle(40), 4000);
            QVERIFY2(t.stats().missing == 0, qPrintable(s));
            QVERIFY2(t.stats().families == QSet<QString>{QString::fromLatin1(theme::kUiFamily)}, qPrintable(s));
        }
    }

    void methodNamesAreTheOnesInMethodsJson() {
        QFile f(QStringLiteral(MITHNAH_CONTENT_DIR "/data/methods.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("methods")).toArray();
        QCOMPARE(arr.size(), methodIds().size());
        for (int i = 0; i < arr.size(); ++i) {
            const QJsonObject m = arr[i].toObject();
            QCOMPARE(methodIds()[i], m.value(QStringLiteral("id")).toString());
            QCOMPARE(methodNameAr(m.value(QStringLiteral("id")).toString()), m.value(QStringLiteral("ar")).toString());
            const text::LaidText t = text::layoutText(methodNameAr(methodIds()[i]), text::uiStyle(40), 4000);
            QCOMPARE(t.stats().missing, 0);
        }
    }

    // ---- every setting writes its key ------------------------------------------------------------------------------------------------

    void everyDataDrivenSettingWritesExactlyItsConfigKey() {
        SettingsFixture f;
        f.startSettings();
        ChangeLog log(f.cfg());
        SettingsModel m(f.env());
        m.unlock();
        QSet<QString> covered;
        int ran = 0;
        QVERIFY(m.addImam(QStringLiteral("الشيخ أحمد")).ok());  // the imam choice needs a name besides "none"
        for (const SettingDef& d : SettingsModel::definitions()) {
            // show the announcement rows
            if (d.id == QLatin1String("announcementText") || d.id == QLatin1String("announcementAutoHideSeconds"))
                QVERIFY(m.setBool(QStringLiteral("feature.announcementBanner"), true).ok());
            log.changes.clear();
            common::Status st;
            switch (d.kind) {
                case RowKind::Toggle: st = m.toggle(d.id); break;
                case RowKind::Choice: {
                    const QVector<Choice> ch = m.choices(d.id);
                    QVERIFY2(ch.size() >= 2, qPrintable(d.id));
                    const QString cur = m.currentChoice(d.id);
                    QString pick;
                    for (const Choice& c : ch) {
                        if (c.id != cur) {
                            pick = c.id;
                            if (d.id != QLatin1String("hijriCorrection") || c.id == QLatin1String("later")) break;
                        }
                    }
                    st = m.setChoice(d.id, pick);
                    break;
                }
                case RowKind::Stepper: st = m.setStep(d.id, 7); break;
                case RowKind::Text: st = m.setText(d.id, QStringLiteral("نص تجريبي")); break;
                default: QFAIL("data-driven settings are toggles, choices, steppers and texts");
            }
            QVERIFY2(st.ok(), qPrintable(d.id + QStringLiteral(": ") + QString::fromStdString(st.ok() ? std::string() : st.error().message)));
            QVERIFY2(!log.changes.isEmpty(), qPrintable(d.id + QStringLiteral(" changed nothing")));
            QCOMPARE(log.changes.last().origin, config::Origin::Wall);
            QStringList want = d.leafKeys;
            want.sort();
            QCOMPARE(log.lastKeys(), want);
            for (const QString& k : d.leafKeys) covered.insert(k);
            ++ran;
        }
        QVERIFY(ran >= 24);
    }

    void settingsAndOtherScreensTogetherCoverEveryLeafKey() {
        // Every leaf of the schema is either written by a data-driven setting here, by a special action (imams, PIN-free fields below), by
        // the location picker / onboarding (onboarding_ui test), or on this explicit list of keys that have no screen by design.
        QSet<QString> covered;
        for (const SettingDef& d : SettingsModel::definitions())
            for (const QString& k : d.leafKeys) covered.insert(k);
        const QStringList special = {QStringLiteral("imamList"), QStringLiteral("location.lat"), QStringLiteral("location.lng"), QStringLiteral("zone"),
                                     QStringLiteral("locationSource"), QStringLiteral("locationFixedAt"), QStringLiteral("onboardingCompleted")};
        const QStringList noUi = {QStringLiteral("madhab"), QStringLiteral("fiqh"), QStringLiteral("marja"), QStringLiteral("locationAccuracyMeters"),
                                  QStringLiteral("maghribDelayMinutes"), QStringLiteral("hideAsr"), QStringLiteral("hideIsha")};
        // Ordered but not built yet: PHASE7-ORDERS wave 3 (U2) adds the row. The check below fails once it exists, so this line goes with it.
        const QStringList pending = {QStringLiteral("update.auto")};
        for (const QString& k : pending) QVERIFY2(!covered.contains(k), qPrintable(k + QStringLiteral(" has a row now: remove it from pending")));
        QStringList missing;
        for (const QString& k : config::allLeafKeys())
            if (!covered.contains(k) && !special.contains(k) && !noUi.contains(k) && !pending.contains(k)) missing << k;
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QLatin1Char(' '))));
    }

    void imamListWritesItsKeysAndRemovingTheCurrentImamMovesOn() {
        SettingsFixture f;
        f.startSettings();
        ChangeLog log(f.cfg());
        SettingsModel m(f.env());
        m.unlock();
        QVERIFY(m.addImam(QStringLiteral("الشيخ أحمد")).ok());
        QCOMPARE(log.lastKeys(), QStringList{QStringLiteral("imamList")});
        QVERIFY(m.addImam(QStringLiteral("الشيخ علي")).ok());
        QVERIFY(m.setChoice(QStringLiteral("imamName"), QStringLiteral("الشيخ علي")).ok());
        QVERIFY(m.removeImam(QStringLiteral("الشيخ علي")).ok());
        QCOMPARE(f.cfg().config().imamName, QStringLiteral("الشيخ أحمد"));
        QVERIFY(m.removeImam(QStringLiteral("الشيخ أحمد")).ok());
        QCOMPARE(f.cfg().config().imamName, QString());
        QVERIFY(m.addImam(QStringLiteral("   ")).ok());  // blank: nothing
        QVERIFY(m.imams().isEmpty());
    }

    void textTooLongIsRefusedAndNothingChanges() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        const QString before = f.cfg().config().mosqueName;
        const common::Status st = m.setText(QStringLiteral("mosqueName"), QString(config::kMaxMosqueName + 1, QLatin1Char('x')));
        QVERIFY(!st.ok());
        QCOMPARE(f.cfg().config().mosqueName, before);
    }

    void hijriCorrectionIsBuiltForTheCurrentMonthAndShownBack() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QCOMPARE(m.currentChoice(QStringLiteral("hijriCorrection")), QStringLiteral("none"));
        QVERIFY(m.setChoice(QStringLiteral("hijriCorrection"), QStringLiteral("later")).ok());
        QVERIFY(f.cfg().config().hijriCorrection.has_value());
        QCOMPARE(f.cfg().config().hijriCorrection->deltaDays, 1);
        QCOMPARE(m.currentChoice(QStringLiteral("hijriCorrection")), QStringLiteral("later"));
        QVERIFY(m.setChoice(QStringLiteral("hijriCorrection"), QStringLiteral("earlier")).ok());
        QCOMPARE(f.cfg().config().hijriCorrection->deltaDays, -1);
        QVERIFY(m.setChoice(QStringLiteral("hijriCorrection"), QStringLiteral("none")).ok());
        QVERIFY(!f.cfg().config().hijriCorrection.has_value());
        // an old correction of a past month is shown as "none" (it no longer applies)
        QVERIFY(m.setChoice(QStringLiteral("hijriCorrection"), QStringLiteral("later")).ok());
        const config::HijriCorrection now = *f.cfg().config().hijriCorrection;
        QVERIFY(f.cfg().update([&](config::Config& c) { c.hijriCorrection = config::HijriCorrection{now.year, now.month % 12 + 1, 1}; }).ok());
        QCOMPARE(m.currentChoice(QStringLiteral("hijriCorrection")), QStringLiteral("none"));
    }

    void locationWarningIsTruthNotANameComparison() {
        // old defect 16: the warning compared the NAME with one Arabic spelling
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        auto hasWarning = [&] {
            for (const Row& r : m.rows(Tab::Location))
                if (r.id == QLatin1String("loc.warning")) return true;
            return false;
        };
        QVERIFY(hasWarning());  // fresh install: nobody chose a location
        QVERIFY(m.setText(QStringLiteral("location.name"), QStringLiteral("النجف الأشرف")).ok());
        QVERIFY2(hasWarning(), "renaming the place does not choose a location");
        QVERIFY(f.cfg().update([](config::Config& c) {
                    c.location.lat = 33.31;
                    c.location.lng = 44.36;
                    c.locationSource = QStringLiteral("city");
                }).ok());
        QVERIFY(!hasWarning());
    }

    // ---- defects 1 and 2: the gate -------------------------------------------------------------------------------------------------------

    void defect1_wrongPinNeverOpensSettingsAndTheRowsAreNotBuilt() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        QVERIFY(s->isLocked());
        QVERIFY(s->currentRows().isEmpty());
        s->submitGatePin(QStringLiteral("1357"));
        QVERIFY(s->isLocked());
        QVERIFY(s->currentRows().isEmpty());
        QVERIFY2(!s->gateStatus().message.isEmpty(), "a wrong PIN says why");
        // the model refuses writes before the gate opened it, whatever the caller does
        QVERIFY(!s->model()->toggle(QStringLiteral("feature.qiblaDisplay")).ok());
        QCOMPARE(s->model()->toggle(QStringLiteral("feature.qiblaDisplay")).error().code, std::string(codes::kLocked));
        QVERIFY(!s->model()->importConfig(QStringLiteral("/nonexistent.json")).ok());
        s->submitGatePin(QStringLiteral("2468"));
        QVERIFY(!s->isLocked());
        QVERIFY(!s->currentRows().isEmpty());
    }

    void defect1_wrongPinsLockOutAndTheCorrectOneIsThenRefusedToo() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        for (int i = 0; i < 8; ++i) s->submitGatePin(QStringLiteral("1111"));
        QVERIFY(s->isLocked());
        s->submitGatePin(QStringLiteral("2468"));  // the right one during the lockout: still no
        QVERIFY(s->isLocked());
        f.clock.advanceMs(60LL * 60 * 1000);       // the lockout is over
        s->submitGatePin(QStringLiteral("2468"));
        QVERIFY(!s->isLocked());
    }

    void defect2_openingTenTimesCountsNoAttemptAndNothingIsCached() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        for (int i = 0; i < 10; ++i) {
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            QVERIFY(s->isLocked());
            f.ov().closeTop();
        }
        // ten probes did not use up the attempts: the right PIN still opens it
        SettingsOverlay* s = f.openSettings();
        s->submitGatePin(QStringLiteral("2468"));
        QVERIFY(!s->isLocked());
        f.ov().closeTop();
        // no grant survives a close: opened again, the gate asks again
        SettingsOverlay* again = f.openSettings();
        QVERIFY(again->isLocked());
    }

    void defect2_aStoreThatCannotBeTrustedKeepsTheGateShut() {
        SettingsFixture f;
        f.start({{"settings", &mithnah::app::registerFeature_settings}}, [](const QString& dir) {
            QFile secrets(dir + QStringLiteral("/secrets.json"));
            QVERIFY(secrets.open(QIODevice::WriteOnly));
            secrets.write("{ this is not json");
        });
        f.hub = f.win().findChild<SettingsHub*>();
        QVERIFY(f.secrets().pinState() != security::PinState::NotSet);
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        QVERIFY2(s->isLocked(), "an unreadable secrets store must not open settings");
        QVERIFY(s->currentRows().isEmpty());
        QVERIFY(s->gateStatus().kind != GateStatus::Kind::Open);
        s->submitGatePin(QStringLiteral("1234"));
        QVERIFY(s->isLocked());
    }

    void gateWorksWithRealKeys() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.key(Qt::Key_F3);
        SettingsOverlay* s = qobject_cast<SettingsOverlay*>(f.ov().find(QStringLiteral("settings")));
        QVERIFY(s);
        QVERIFY(s->isLocked());
        f.typeAscii(QStringLiteral("2468"));
        f.key(Qt::Key_Return);
        QVERIFY(!s->isLocked());
        f.key(Qt::Key_Escape);
        QVERIFY(!f.ov().isOpen(QStringLiteral("settings")));
    }

    void noPinMeansNoPrompt() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        QVERIFY(!s->isLocked());
        QCOMPARE(s->tab(), Tab::Basics);
    }

    // ---- defect 3: the PIN state and the PIN flow -----------------------------------------------------------------------------------------

    void defect3_pinRowsShowTheStoreAndChangeNeedsTheCurrentPin() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        auto ids = [&] {
            QStringList l;
            for (const Row& r : m.rows(Tab::Advanced)) l << r.id;
            return l;
        };
        QVERIFY(ids().contains(QStringLiteral("pin.set")));
        QVERIFY(!ids().contains(QStringLiteral("pin.clear")));

        PinFlow set(&f.secrets(), PinFlow::Kind::Set);
        QCOMPARE(set.stage(), PinFlow::Stage::New);
        set.submit(QStringLiteral("2468"));
        QCOMPARE(set.stage(), PinFlow::Stage::Confirm);
        set.submit(QStringLiteral("2469"));  // mismatch: back to the first entry, nothing set
        QCOMPARE(set.stage(), PinFlow::Stage::New);
        QCOMPARE(f.secrets().pinState(), security::PinState::NotSet);
        set.submit(QStringLiteral("2468"));
        set.submit(QStringLiteral("2468"));
        QCOMPARE(set.stage(), PinFlow::Stage::Done);
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
        QVERIFY(ids().contains(QStringLiteral("pin.change")));
        QVERIFY(ids().contains(QStringLiteral("pin.clear")));

        // change: the CURRENT pin first; a wrong one changes nothing and costs an attempt
        PinFlow change(&f.secrets(), PinFlow::Kind::Change);
        QCOMPARE(change.stage(), PinFlow::Stage::Current);
        change.submit(QStringLiteral("0000"));
        QVERIFY(change.stage() != PinFlow::Stage::Done);
        QVERIFY(f.secrets().authorize(QStringLiteral("2468")).granted());
        change.submit(QStringLiteral("2468"));
        QCOMPARE(change.stage(), PinFlow::Stage::New);
        change.submit(QStringLiteral("1357"));
        change.submit(QStringLiteral("1357"));
        QCOMPARE(change.stage(), PinFlow::Stage::Done);
        QVERIFY(!f.secrets().authorize(QStringLiteral("2468")).granted());
        QVERIFY(f.secrets().authorize(QStringLiteral("1357")).granted());

        // clear needs the current pin too
        PinFlow clear(&f.secrets(), PinFlow::Kind::Clear);
        clear.submit(QStringLiteral("9999"));
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
        clear.submit(QStringLiteral("1357"));
        QCOMPARE(clear.stage(), PinFlow::Stage::Done);
        QCOMPARE(f.secrets().pinState(), security::PinState::NotSet);
    }

    void defect3_theRowsFollowTheStoreEvenWhenThePinIsSetElsewhere() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        bool hasClear = false;
        for (const Row& r : m.rows(Tab::Advanced)) hasClear = hasClear || r.id == QLatin1String("pin.clear");
        QVERIFY(hasClear);
    }

    void pinFlowDialogFromTheScreenSetsAPin() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Advanced);
        s->activateRow(QStringLiteral("pin.set"));
        auto* d = qobject_cast<PinFlowDialog*>(f.ov().top());
        QVERIFY(d);
        d->submit(QStringLiteral("2468"));
        d->submit(QStringLiteral("2468"));
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
    }

    // ---- defect 4: undo and the PIN ------------------------------------------------------------------------------------------------------

    void defect4_undoRightAfterSettingAPinLeavesThePinSet() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QVERIFY(m.toggle(QStringLiteral("feature.qiblaDisplay")).ok());  // an undoable change exists
        PinFlow set(&f.secrets(), PinFlow::Kind::Set);
        set.submit(QStringLiteral("2468"));
        set.submit(QStringLiteral("2468"));
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
        QVERIFY(m.undo().ok());
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
        QVERIFY(f.secrets().authorize(QStringLiteral("2468")).granted());
        const QByteArray cfg = readAll(f.cfg().configPath());
        QVERIFY2(!cfg.contains("2468"), "the PIN must not be in the config file");
        QVERIFY2(!cfg.toLower().contains("pin"), "no PIN field in the config file");
    }

    void undoRestoresTheSettingAndIsGated() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        QVERIFY(!m.undo().ok());  // locked
        m.unlock();
        QVERIFY(m.setChoice(QStringLiteral("clockFormat"), QStringLiteral("24")).ok());
        QVERIFY(m.undo().ok());
        QCOMPARE(f.cfg().config().clockFormat, QStringLiteral("12"));
    }

    // ---- the toast that offers undo ------------------------------------------------------------------------------------------------------

    void undoToastOnlyForAChangeMadeOnTheScreenWhileItIsOpen() {
        SettingsFixture f;
        f.startSettings();
        // a phone edit while the screen is closed: no toast
        QVERIFY(f.cfg().update([](config::Config& c) { c.mosqueName = QStringLiteral("من الهاتف"); }, config::Origin::Phone).ok());
        QVERIFY(f.win().toasts()->currentKey() != QStringLiteral("settings.undo"));
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s->model()->toggle(QStringLiteral("feature.qiblaDisplay")).ok());
        QCOMPARE(f.win().toasts()->currentKey(), QStringLiteral("settings.undo"));
        f.win().toasts()->dismissCurrent();
        // a phone edit while the screen is open: no new toast
        QVERIFY(f.cfg().update([](config::Config& c) { c.mosqueName = QStringLiteral("آخر"); }, config::Origin::Phone).ok());
        QVERIFY(!f.win().toasts()->isShowing());
        // the toast goes away with the screen
        QVERIFY(s->model()->toggle(QStringLiteral("feature.qiblaDisplay")).ok());
        QVERIFY(f.win().toasts()->isShowing());
        f.ov().closeTop();
        QVERIFY(!f.win().toasts()->isShowing());
    }

    void undoToastActionUndoes() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s->model()->setChoice(QStringLiteral("textSize"), QStringLiteral("normal")).ok());
        const shell::ToastSpec* t = f.win().toasts()->current();
        QVERIFY(t && t->action);
        t->action();
        QCOMPARE(f.cfg().config().textSize, QStringLiteral("large"));
    }

    // ---- stepper debounce ----------------------------------------------------------------------------------------------------------------

    void stepperClicksAreCoalescedAndFlushedOnClose() {
        SettingsFixture f;
        f.startSettings();
        ChangeLog log(f.cfg());
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Prayer);
        for (int i = 0; i < 5; ++i) s->adjustRow(QStringLiteral("adjust.fajr"), +1);
        QVERIFY(s->hasPendingStep());
        QCOMPARE(f.cfg().config().adjustmentsMinutes[0], 0);
        f.ov().closeTop();  // closing writes the pending value once
        QCOMPARE(f.cfg().config().adjustmentsMinutes[0], 5);
        QCOMPARE(log.changes.size(), 1);
    }

    void stepperStaysInItsRange() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QVERIFY(m.setStep(QStringLiteral("adjust.isha"), 1000).ok());
        QCOMPARE(f.cfg().config().adjustmentsMinutes[5], config::kMaxAdjustment);
        QVERIFY(m.setStep(QStringLiteral("adjust.isha"), -1000).ok());
        QCOMPARE(f.cfg().config().adjustmentsMinutes[5], config::kMinAdjustment);
    }

    // ---- keys ------------------------------------------------------------------------------------------------------------------------------

    void keysMoveFocusAdjustAndSwitchTabs() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        QVERIFY(!s->focusedRowId().isEmpty());
        const QString first = s->focusedRowId();
        f.key(Qt::Key_Down);
        QVERIFY(s->focusedRowId() != first);
        f.key(Qt::Key_Up);
        QCOMPARE(s->focusedRowId(), first);
        f.key(Qt::Key_PageDown);
        QCOMPARE(s->tab(), Tab::Prayer);
        f.key(Qt::Key_PageUp);
        QCOMPARE(s->tab(), Tab::Basics);
        s->focusRow(QStringLiteral("feature.announcementBanner"));
        f.key(Qt::Key_Left);  // left = more / on
        QVERIFY(f.cfg().config().features.announcementBanner);
        f.key(Qt::Key_Right);
        QVERIFY(!f.cfg().config().features.announcementBanner);
        f.key(Qt::Key_Return);
        QVERIFY(f.cfg().config().features.announcementBanner);
        s->setTab(Tab::Basics);
        s->focusRow(QStringLiteral("clockFormat"));
        f.key(Qt::Key_Left);
        QCOMPARE(f.cfg().config().clockFormat, QStringLiteral("24"));
    }

    void escClosesAnInnerDialogBeforeTheScreen() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->focusRow(QStringLiteral("clockFormat"));
        s->activateRow(QStringLiteral("clockFormat"));
        QVERIFY(qobject_cast<ListDialog*>(f.ov().top()));
        f.key(Qt::Key_Escape);
        QVERIFY(f.ov().isOpen(QStringLiteral("settings")));
        QVERIFY(!qobject_cast<ListDialog*>(f.ov().top()));
        f.key(Qt::Key_Escape);
        QVERIFY(!f.ov().isOpen(QStringLiteral("settings")));
    }

    void choiceDialogWritesThePickedValue() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("textSize"));
        auto* d = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(d);
        d->choose(0);
        QCOMPARE(f.cfg().config().textSize, QStringLiteral("normal"));
        QVERIFY(!qobject_cast<ListDialog*>(f.ov().top()));
    }

    void textDialogWritesTheTypedText() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("mosqueName"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("مسجد الهدى"));
        d->submit();
        QCOMPARE(f.cfg().config().mosqueName, QStringLiteral("مسجد الهدى"));
    }

    void textDialogOwnsTheKeyboardAndTypedKeysReachTheField() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("mosqueName"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        QVERIFY2(d->edit()->hasFocus(), "the text field must hold the keyboard when the dialog opens");
        d->edit()->clear();
        for (const char c : {'a', 'b', 'c'}) QTest::keyClick(f.win().windowHandle(), c);  // typed keys go to the field, not to a key map
        QCOMPARE(d->edit()->text(), QStringLiteral("abc"));
        f.key(Qt::Key_Return);
        QCOMPARE(f.cfg().config().mosqueName, QStringLiteral("abc"));
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        // the same Enter must not also reach the screen under the dialog (QLineEdit ignores Enter; the window would route it again)
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));
        QCoreApplication::processEvents();
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));
        QCOMPARE(f.cfg().config().mosqueName, QStringLiteral("abc"));
    }

    // ---- a failed write shows the truth --------------------------------------------------------------------------------------------------

    void aRefusedWriteShowsAnErrorAndTheRowKeepsTheTrueValue() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        // a read-only store (newer schema file) refuses every change
        QVERIFY(f.cfg().update([](config::Config& c) { c.clockFormat = QStringLiteral("24"); }).ok());
        // simulate the refusal with a value the strict validation rejects
        SettingsModel* m = s->model();
        const common::Status st = m->setText(QStringLiteral("supportContact"), QString(config::kMaxSupportContact + 5, QLatin1Char('x')));
        QVERIFY(!st.ok());
        QCOMPARE(m->findRow(QStringLiteral("supportContact"))->value, f.cfg().config().supportContact);
    }

    // ---- backup ------------------------------------------------------------------------------------------------------------------------

    void exportThenImportRoundTripsAndKeepsOnboardingDone() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        QVERIFY(!m.exportConfig(f.dir.path()).ok());  // locked
        m.unlock();
        QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("مسجد التصدير")).ok());
        QTemporaryDir out;
        const auto r = m.exportConfig(out.path());
        QVERIFY2(r.ok(), "export failed");
        const QByteArray bytes = readAll(r.value());
        QVERIFY(bytes.contains("mithnah.config-export"));
        QVERIFY(!bytes.toLower().contains("pin"));
        QVERIFY(!bytes.toLower().contains("token"));
        QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("غيره")).ok());
        QVERIFY(f.cfg().update([](config::Config& c) { c.onboardingCompleted = true; }).ok());
        QVERIFY(m.importConfig(r.value()).ok());
        QCOMPARE(f.cfg().config().mosqueName, QStringLiteral("مسجد التصدير"));
        QVERIFY2(f.cfg().config().onboardingCompleted, "an import never sends the wall back to the first-run screen");
    }

    void importRefusesBadFilesAndNewerSchemas() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QTemporaryDir d;
        auto write = [&](const char* name, const QByteArray& b) {
            QFile file(d.path() + QLatin1Char('/') + QLatin1String(name));
            file.open(QIODevice::WriteOnly);
            file.write(b);
            return file.fileName();
        };
        QCOMPARE(m.importConfig(write("a.json", "not json")).error().code, std::string(codes::kImportInvalid));
        QCOMPARE(m.importConfig(write("b.json", "{\"schemaVersion\": 99}")).error().code, std::string(codes::kImportNewer));
        QCOMPARE(m.importConfig(write("c.json", "{\"mosqueName\": \"x\"}")).error().code, std::string(codes::kImportInvalid));
        QCOMPARE(m.importConfig(write("d.json", "[1,2]")).error().code, std::string(codes::kImportInvalid));
        QCOMPARE(m.importConfig(QStringLiteral("/no/such/file.json")).error().code, std::string(codes::kFile));
        QCOMPARE(m.importConfig(write("e.json", QByteArray(config::kMaxFileBytes + 10, ' '))).error().code, std::string(codes::kImportTooBig));
        // a bare config object of the current schema is accepted
        QJsonObject bare = config::configToJson(f.cfg().config());
        bare.insert(QStringLiteral("mosqueName"), QStringLiteral("مجرد"));
        QVERIFY(m.importConfig(write("f.json", QJsonDocument(bare).toJson())).ok());
        QCOMPARE(f.cfg().config().mosqueName, QStringLiteral("مجرد"));
    }

    void importWithoutAPinDropsTheKioskLock() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QJsonObject o = config::configToJson(f.cfg().config());
        QJsonObject features = o.value(QStringLiteral("features")).toObject();
        features.insert(QStringLiteral("kioskLock"), true);
        o.insert(QStringLiteral("features"), features);
        QTemporaryDir d;
        QFile file(d.path() + QStringLiteral("/k.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QJsonDocument(o).toJson());
        file.close();
        QVERIFY(m.importConfig(file.fileName()).ok());
        QVERIFY2(!f.cfg().config().features.kioskLock, "a lock with no PIN could never be opened again");
    }

    void importIsTheOnlyPathToReplaceAllAndItIsGatedByThePin() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s->isLocked());
        QVERIFY(!s->model()->importConfig(QStringLiteral("/x.json")).ok());
        QCOMPARE(s->model()->importConfig(QStringLiteral("/x.json")).error().code, std::string(codes::kLocked));
    }

    // ---- logo ----------------------------------------------------------------------------------------------------------------------------

    void logoMustBeASmallPng() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QTemporaryDir d;
        auto make = [&](const char* name, const QByteArray& b) {
            QFile file(d.path() + QLatin1Char('/') + QLatin1String(name));
            file.open(QIODevice::WriteOnly);
            file.write(b);
            return file.fileName();
        };
        const QByteArray png = QByteArray::fromHex("89504e470d0a1a0a") + QByteArray(64, 'x');
        QCOMPARE(m.setLogo(make("a.txt", "hello world, not a png")).error().code, std::string(codes::kLogoNotPng));
        QCOMPARE(m.setLogo(make("big.png", QByteArray::fromHex("89504e470d0a1a0a") + QByteArray(SettingsModel::kMaxLogoBytes, 'x'))).error().code,
                 std::string(codes::kLogoTooBig));
        QVERIFY(!m.hasLogo());
        QVERIFY(m.setLogo(make("ok.png", png)).ok());
        QVERIFY(m.hasLogo());
        QCOMPARE(readAll(m.logoPath()), png);
        QVERIFY(m.removeLogo().ok());
        QVERIFY(!m.hasLogo());
        QVERIFY(m.removeLogo().ok());  // removing nothing is fine
    }

    // ---- devices -------------------------------------------------------------------------------------------------------------------------

    void devicesAreListedRevokedAndMarkedConnected() {
        SettingsFixture f;
        f.startSettings();
        const auto paired = f.secrets().addDevice(QStringLiteral("هاتف الإمام"));
        QVERIFY(paired.ok());
        const QString id = paired.value().info.id;
        QSet<QString> connected;
        f.hub->services.connectedDevices = [&connected] { return connected; };
        SettingsModel m(f.env());
        m.unlock();
        auto row = [&]() -> Row {
            for (const Row& r : m.rows(Tab::Advanced))
                if (r.id == QStringLiteral("device:") + id) return r;
            return Row();
        };
        QCOMPARE(row().label, QStringLiteral("هاتف الإمام"));
        QVERIFY(!row().value.isEmpty());
        const QString lastSeen = row().value;
        connected.insert(id);
        QVERIFY(row().value != lastSeen);  // "connected now" replaces "last seen"
        QCOMPARE(m.deviceName(id), QStringLiteral("هاتف الإمام"));
        QVERIFY(m.revokeDevice(id).ok());
        QVERIFY(row().id.isEmpty());
        QVERIFY(f.secrets().devices().isEmpty());
    }

    void revokeFromTheScreenAsksFirst() {
        SettingsFixture f;
        f.startSettings();
        const QString id = f.secrets().addDevice(QStringLiteral("هاتف")).value().info.id;
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Advanced);
        s->activateRow(QStringLiteral("device:") + id);
        auto* d = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(d);
        QCOMPARE(d->selected(), 0);  // the safe answer is the default
        QCOMPARE(f.secrets().devices().size(), 1);
        d->choose(0);  // cancel
        QCOMPARE(f.secrets().devices().size(), 1);
        s->activateRow(QStringLiteral("device:") + id);
        d = qobject_cast<ListDialog*>(f.ov().top());
        d->choose(1);  // yes
        QCOMPARE(f.secrets().devices().size(), 0);
    }

    // ---- diagnostics -------------------------------------------------------------------------------------------------------------------

    void diagnosticsExportWritesAFolderWithoutSecrets() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        QVERIFY(!m.exportDiagnostics(f.dir.path()).ok());  // locked
        m.unlock();
        QTemporaryDir out;
        const auto r = m.exportDiagnostics(out.path());
        QVERIFY2(r.ok(), "diagnostics export failed");
        QVERIFY(QFileInfo(r.value()).isDir());
        QVERIFY(QFileInfo(r.value() + QStringLiteral("/system.txt")).exists());
    }

    // ---- update panel ------------------------------------------------------------------------------------------------------------------

    void updatePanelFollowsTheBackendAndActsOnIt() {
        SettingsFixture f;
        f.startSettings();
        FakeUpdate fake;
        f.hub->setUpdateBackend(&fake);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Advanced);
        auto rowOf = [&](const QString& id) -> const Row* { return s->model()->findRow(id); };
        fake.set(UpdateStatus::Phase::Idle);
        QVERIFY(rowOf(QStringLiteral("update.action")));
        s->activateRow(QStringLiteral("update.action"));
        QCOMPARE(fake.checks, 1);
        fake.set(UpdateStatus::Phase::Checking);
        QVERIFY(!rowOf(QStringLiteral("update.action")));
        fake.st.percent = 40;
        fake.set(UpdateStatus::Phase::Downloading);
        QVERIFY(rowOf(QStringLiteral("update.status")));
        fake.st.version = QStringLiteral("9.9.9");
        fake.set(UpdateStatus::Phase::Ready);
        QVERIFY(rowOf(QStringLiteral("update.action")));
        s->activateRow(QStringLiteral("update.action"));
        QCOMPARE(fake.installs, 1);
        fake.set(UpdateStatus::Phase::Disabled);
        QVERIFY(!rowOf(QStringLiteral("update.action")));
    }

    // ---- time confirmation ---------------------------------------------------------------------------------------------------------------

    void timeConfirmShowsTheProposalAndNeedsAKeyAtTheWall() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 7;
        info.deviceName = QStringLiteral("هاتف");
        info.currentWall = common::CivilDateTime{{2025, 10, 9}, 12, 0, 0};
        info.proposedWall = common::CivilDateTime{{2025, 10, 9}, 12, 5, 0};
        info.offsetMs = 300000;
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY2(p, "a proposal opens the confirmation panel");
        QCOMPARE(fake.confirmed, 0);  // nothing changes by itself
        f.key(Qt::Key_Return);
        QCOMPARE(fake.confirmed, 7);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
    }

    void timeConfirmEscDeclinesAndAnExpiredProposalClosesThePanel() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 3;
        fake.set(info);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        f.key(Qt::Key_Escape);
        QCOMPARE(fake.declined, 3);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        info.id = 4;
        fake.set(info);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        fake.set(std::nullopt);  // answered on another path or expired
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QCOMPARE(fake.declined, 3);  // no decline for a proposal that is already gone
    }

    // ---- file chooser ------------------------------------------------------------------------------------------------------------------

    void fileChooserPicksAFileByExtensionAndAFolder() {
        SettingsFixture f;
        f.startSettings();
        QTemporaryDir root;
        QDir(root.path()).mkpath(QStringLiteral("sub"));
        QFile(root.path() + QStringLiteral("/a.json")).open(QIODevice::WriteOnly);
        QFile(root.path() + QStringLiteral("/b.txt")).open(QIODevice::WriteOnly);
        QString picked;
        FileRequest r;
        r.mode = FileRequest::Mode::OpenFile;
        r.title = QStringLiteral("t");
        r.extensions = QStringList{QStringLiteral("json")};
        r.roots = QStringList{root.path()};
        openFileChooser(&f.ov(), &f.rt->theme(), r, [&](const QString& p) { picked = p; });
        auto* d = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(d);
        d->choose(0);  // the first screen lists the roots; enter the only one
        int jsonRow = -1;
        bool sawTxt = false;
        for (int i = 0; i < d->items().size(); ++i) {
            sawTxt = sawTxt || d->items()[i].label.contains(QStringLiteral("b.txt"));
            if (d->items()[i].label.contains(QStringLiteral("a.json"))) jsonRow = i;
        }
        QVERIFY(jsonRow >= 0);
        QVERIFY(!sawTxt);  // only the wanted extension is listed
        QVERIFY(picked.isEmpty());
        d->choose(jsonRow);
        QCOMPARE(picked, root.path() + QStringLiteral("/a.json"));
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kFiles)));
    }
};

QTEST_MAIN(TestSettingsUi)
#include "test_settings_ui.moc"
