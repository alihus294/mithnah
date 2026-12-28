// Work order 4-4, settings: the table-driven "every setting writes its config key" test, the PIN-flow tests (one per defect 1-4 of
// spec-renderer-2.md), PIN set/change/clear, import/undo/devices/diagnostics/logo/update/time panels, and the string tables.
#include <QDir>
#include <QHash>
#include <QFile>
#include <QFontMetricsF>
#include <QRegularExpression>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
#include <QPointer>
#include <QSignalSpy>
#include <QFileInfo>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTest>
#include <QTextLayout>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "config/diff.h"
#include "library/library_dialogs.h"
#include "library/library_service.h"
#include "errors/catalogue.h"
#include "security/rate_limit.h"
#include "shell/error_presenter.h"
#include "shell/secrets_status.h"
#include "shell/strings_ar.h"
#include "storage/memory_file_ops.h"
#include "time/time_source.h"
#include "time/zone.h"
#include "wall/wall_strings.h"
#include "fonts/font_set.h"
#include "settings/dialogs.h"
#include "settings/file_chooser.h"
#include "shell/place_text.h"
#include "shell/quit_dialog.h"
#include "settings/pin_flow.h"
#include "settings/pin_help_overlay.h"
#include "settings/pin_gate.h"
#include "settings/restore_marker.h"
#include "settings/time_confirm.h"
#include "settings/time_port.h"
#include "settings/time_set_dialog.h"
#include "settings_fixture.h"
#include "time_tab_support.h"
#include "settings/kit.h"
#include "text/arabic_digits.h"
#include "text/ink.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "theme/tokens.h"
#include "visual_order.h"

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
        const common::Status r = confirmResult;
        if (changedOnAnswer) set(std::nullopt);   // the real backend says `changed` when a proposal ends
        return r;
    }
    void decline(std::uint64_t id) override {
        declined = static_cast<int>(id);
        if (changedOnAnswer) set(std::nullopt);
    }
    bool changedOnAnswer = false;
    void set(std::optional<TimeProposalInfo> i) {
        info = i;
        emit changed();
    }
    std::optional<TimeProposalInfo> info;
    int confirmed = 0, declined = 0;
    common::Status confirmResult;
};

/// The PIN check runs on a worker (phase 7 rulings 67, 68): the screen shows "checking", then the answer comes back on the UI thread.
void submitGate(SettingsOverlay* s, const QString& pin) {
    s->submitGatePin(pin);
    QTRY_VERIFY_WITH_TIMEOUT(!s->gatePanel()->checking(), 20000);
}
/// The open card of the forgotten PIN (UX-D10), or null.
PinHelpOverlay* helpCard(SettingsFixture& f) { return qobject_cast<PinHelpOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kPinHelp))); }
/// One step of a PinFlow, through the worker like the screen does it: returns when `done` has come back on this thread.
void submitFlow(PinFlow& flow, const QString& pin) {
    bool answered = false;
    flow.submitAsync(pin, [&answered](PinFlow::Stage) { answered = true; });
    QTRY_VERIFY_WITH_TIMEOUT(answered, 20000);
}
void submitDialog(PinFlowDialog* d, const QString& pin) {
    QPointer<PinFlowDialog> guard(d);   // the last step closes the dialog, which is deleted while the test waits
    d->submit(pin);
    QTRY_VERIFY_WITH_TIMEOUT(guard.isNull() || !guard->panel()->checking(), 20000);
}

QString writeFileAt(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return QString();
    file.write(bytes);
    return path;
}

/// The content folder of the repository: its data/cities.json and data/marjas.json are what the old-app import reads.
library::ContentPaths repoContent() {
    library::ContentPaths p;
    p.dir = QStringLiteral(MITHNAH_CONTENT_DIR);
    return p;
}


time::Zone baghdad() {
    common::Result<time::Zone> z = time::loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Baghdad"));
    if (!z.ok()) qFatal("zone");
    return std::move(z).value();
}

common::UtcMs utcAt(int y, int m, int d, int hh, int mi) {
    common::CivilDateTime f;
    f.date = common::CivilDate{y, m, d};
    f.hour = hh;
    f.minute = mi;
    return common::utcMsFromUtcFields(f);
}


/// A card over the whole window that closes on its first press, as the USB card's «لا» does (the overlay manager's closed(id) is what the tab listens to).
class ClosingCard : public shell::Overlay {
public:
    ClosingCard() : shell::Overlay(QStringLiteral("test.card"), shell::level::kCritical - 1, nullptr) {}
    bool isModal() const override { return true; }

protected:
    void paintEvent(QPaintEvent*) override {}
    void mousePressEvent(QMouseEvent*) override { emit closeRequested(); }
};

QByteArray readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

static QString pngFile(const QTemporaryDir& d, const char* name, char fill) {
    QFile file(d.path() + QLatin1Char('/') + QLatin1String(name));
    if (!file.open(QIODevice::WriteOnly)) qFatal("png");
    file.write(QByteArray::fromHex("89504e470d0a1a0a") + QByteArray(64, fill));
    return file.fileName();
}

struct BackupRig {
    SettingsFixture f;
    QTemporaryDir out;
    library::LibraryService* lib = nullptr;
    void start(storage::FileOps* ops = nullptr) {
        f.startSettingsWithLibrary(repoContent(), ops);
        lib = library::LibraryService::find(&f.win());
    }
    QString addItem(int tab, const char* title) {
        const auto r = lib->addCustom(tab, QString::fromUtf8(title), QStringLiteral("مصدر"), QStringLiteral("نص الدعاء"));
        if (!r.ok()) qFatal("add");
        return r.value().id;
    }
    void favouriteFirstOwn(int tab) {
        for (const library::Row& r : lib->rows(tab, QString()))
            if (r.customTab >= 0) {
                if (!lib->isFavourite(r)) QVERIFY(lib->toggleFavourite(r).ok());
                return;
            }
    }
    QStringList titles(int tab) {
        QStringList t;
        for (const content::CustomItem& i : lib->custom().items(static_cast<content::CustomTab>(tab))) t << i.title;
        return t;
    }
};


}  // namespace

/// The place of the value in force in the list of a choice row.
static int choiceIndex(const SettingsModel& m, const QString& rowId) {
    const QVector<Choice> all = m.choices(rowId);
    const QString current = m.currentChoice(rowId);
    for (int i = 0; i < all.size(); ++i)
        if (all[i].id == current) return i;
    return 0;
}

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

    /// Row 74: the names of the six adjustment rows, written out here (never read from the shared table).
    void thePrayerNamesAreTheseWords() {
        QCOMPARE(str(Str::Fajr), QStringLiteral("الفجر"));
        QCOMPARE(str(Str::Sunrise), QStringLiteral("الشروق"));
        QCOMPARE(str(Str::Dhuhr), QStringLiteral("الظهر"));
        QCOMPARE(str(Str::Asr), QStringLiteral("العصر"));
        QCOMPARE(str(Str::Maghrib), QStringLiteral("المغرب"));
        QCOMPARE(str(Str::Isha), QStringLiteral("العشاء"));
        QCOMPARE(weekdayName(5), QStringLiteral("الجمعة"));   // the weekday is the settings' own list, not a prayer's name
    }

    void everyStringHasItsGlyphsInTheBundledFont() {
        for (const QString& s : allStrings()) {
            const text::LaidText t = text::layoutText(s, text::uiStyle(40), 4000);
            QVERIFY2(t.stats().missing == 0, qPrintable(s));
            QVERIFY2(t.stats().families == QSet<QString>{QString::fromLatin1(theme::kUiFamily)}, qPrintable(s));
        }
    }

    void methodNamesAreTheOnesInMethodsJson() {
        const QString kAutoMethodId = QStringLiteral("Auto");   // the one method whose screen name differs from methods.json on purpose
        QFile f(QStringLiteral(MITHNAH_CONTENT_DIR "/data/methods.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("methods")).toArray();
        QCOMPARE(arr.size(), methodIds().size());
        for (int i = 0; i < arr.size(); ++i) {
            const QJsonObject m = arr[i].toObject();
            QCOMPARE(methodIds()[i], m.value(QStringLiteral("id")).toString());
            const QString id = m.value(QStringLiteral("id")).toString();
            // the one documented exception (ruling 155): methods.json keeps «GPS» for the old app's data, the screen says the mosque's place
            // and «JafariWide» loses «(الفجر الفلكي ١٨°)», which is shown only among the location details (rulings 204, 894)
            QString expected = id == kAutoMethodId ? QStringLiteral("تلقائي — حسب موقع المسجد") : m.value(QStringLiteral("ar")).toString();
            if (id == QLatin1String("JafariWide")) expected = QStringLiteral("الجعفري — تقويم الأحساء والقطيف");
            QCOMPARE(methodNameAr(id), expected);
            QVERIFY2(!methodNameAr(id).contains(QLatin1String("GPS")) && !methodNameAr(id).contains(QStringLiteral("°")), "no GPS, no degree sign in a method's name");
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
            // the announcement is on (saving its text while it is off switches it on too: aTextSavedAfterAnAnnouncementEndedShowsItAgain)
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
        QCOMPARE(ran, static_cast<int>(SettingsModel::definitions().size()));   // every one of them, none skipped
        QVERIFY(ran >= 20);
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
                                  QStringLiteral("maghribDelayMinutes"), QStringLiteral("hideAsr"), QStringLiteral("hideIsha"),
                                  // decision 3: reserved keys of schema 3, inert, no row on the wall or the phone page
                                  QStringLiteral("features.autoLaunch"), QStringLiteral("features.kioskLock"), QStringLiteral("features.qiblaDisplay"),
                                  QStringLiteral("features.ramadanCountdown")};
        QVERIFY2(covered.contains(QStringLiteral("update.auto")), "decision 4: the automatic update has its row");
        QStringList missing;
        for (const QString& k : config::allLeafKeys())
            if (!covered.contains(k) && !special.contains(k) && !noUi.contains(k)) missing << k;
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QLatin1Char(' '))));
    }

    /// The help page (F1) says what the left and right keys do since 1.0.6: they move the minutes of a stepper and open a list; they switch nothing on or off
    /// and pick no value. Before the change: «زيادة القيمة أو تفعيلها أو القيمة التالية».
    void theHelpSaysWhatTheLeftAndRightKeysDo() {
        QString more, less;
        for (const shell::KeyBinding& b : SettingsOverlay::helpKeys().bindings()) {
            if (b.key == Qt::Key_Left) more = b.descriptionAr;
            if (b.key == Qt::Key_Right) less = b.descriptionAr;
        }
        QCOMPARE(more, QStringLiteral("زيادة الدقائق، أو فتح قائمة الصف"));
        QCOMPARE(less, QStringLiteral("إنقاص الدقائق، أو فتح قائمة الصف"));
    }

    // Decision 3: the four toggles are gone from the screen and from the model; the reserved keys keep their values untouched.
    void decision3_theFourTogglesHaveNoRowAndTheirKeysStayReserved() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        for (const char* gone : {"feature.autoLaunch", "feature.kioskLock", "feature.qiblaDisplay", "feature.ramadanCountdown"}) {
            for (int t = 0; t < kTabCount; ++t)
                for (const Row& r : m.rows(static_cast<Tab>(t))) QVERIFY2(r.id != QLatin1String(gone), gone);
            QVERIFY(!m.toggle(QString::fromLatin1(gone)).ok());
        }
        const config::Features before = f.cfg().config().features;
        QVERIFY(m.toggle(QStringLiteral("feature.autoContentToday")).ok());
        QCOMPARE(f.cfg().config().features.autoLaunch, before.autoLaunch);
        QCOMPARE(f.cfg().config().features.kioskLock, before.kioskLock);
        QCOMPARE(f.cfg().config().features.qiblaDisplay, before.qiblaDisplay);
        QCOMPARE(f.cfg().config().features.ramadanCountdown, before.ramadanCountdown);
        // the one that stays says what it does, in plain words
        const Row* r = m.findRow(QStringLiteral("feature.autoContentToday"));
        QVERIFY(r);
        QCOMPARE(r->label, QStringLiteral("إظهار بطاقة دعاء اليوم في المكتبة"));
    }

    // UX-D24 (ruling 858 point 6): while the backup feature is off, one sentence says why the two buttons are grey, and it sits below the toggle it names.
    void backupOffSaysWhyTheTwoButtonsAreGrey() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        auto ids = [&m] {
            QStringList out;
            for (const Row& r : m.rows(Tab::Backup)) out << r.id;
            return out;
        };
        QVERIFY(f.cfg().config().features.configBackup);
        QVERIFY(!ids().contains(QStringLiteral("backup.off")));
        QVERIFY(m.toggle(QStringLiteral("feature.configBackup")).ok());
        QVERIFY(!f.cfg().config().features.configBackup);
        const QStringList off = ids();
        QVERIFY(off.contains(QStringLiteral("backup.off")));
        QVERIFY(off.indexOf(QStringLiteral("feature.configBackup")) < off.indexOf(QStringLiteral("backup.off")));
        QVERIFY(off.indexOf(QStringLiteral("backup.off")) < off.indexOf(QStringLiteral("backup.export")));
        QCOMPARE(m.findRow(QStringLiteral("backup.off"))->hint, str(Str::BackupOffNote));
        QVERIFY(str(Str::BackupOffNote).contains(QStringLiteral("أعلاه")));
        QVERIFY(m.toggle(QStringLiteral("feature.configBackup")).ok());
        QVERIFY(!ids().contains(QStringLiteral("backup.off")));
    }

    // Decision 4: one row for the automatic update, on by default, writing exactly update.auto.
    void decision4_oneRowForTheAutomaticUpdate() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        int n = 0;
        bool on = false;
        for (const Row& r : m.rows(Tab::Update))
            if (r.id == QLatin1String("update.auto")) {
                ++n;
                QCOMPARE(r.kind, RowKind::Toggle);
                on = r.on;
            }
        QCOMPARE(n, 1);
        QVERIFY2(on, "the default is on");
        ChangeLog log(f.cfg());
        QVERIFY(m.toggle(QStringLiteral("update.auto")).ok());
        QVERIFY(!f.cfg().config().updateAuto);
        QCOMPARE(log.lastKeys(), QStringList{QStringLiteral("update.auto")});
        QVERIFY(m.toggle(QStringLiteral("update.auto")).ok());
        QVERIFY(f.cfg().config().updateAuto);
    }

    // The orders: the list shows the last ten changes (it showed five).
    void undoListShowsTenChanges() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        int made = 0;
        for (const char* k : config::kPrayerKeys) {
            QVERIFY(m.setStep(QStringLiteral("adjust.") + QString::fromLatin1(k), 3 + made).ok());
            ++made;
        }
        QVERIFY(m.setChoice(QStringLiteral("clockFormat"), QStringLiteral("24")).ok());
        QVERIFY(m.setChoice(QStringLiteral("textSize"), QStringLiteral("large")).ok());
        QVERIFY(m.toggle(QStringLiteral("feature.maghribPivot")).ok());
        QVERIFY(m.toggle(QStringLiteral("feature.announcementBanner")).ok());
        QVERIFY(m.toggle(QStringLiteral("update.auto")).ok());
        QVERIFY(f.cfg().undoList().size() >= 10);
        int items = 0;
        for (const Row& r : m.rows(Tab::Backup))
            if (r.id.startsWith(QLatin1String("undo.item."))) ++items;
        QCOMPARE(items, 10);
    }

    void imamListWritesItsKeysAndRemovingTheCurrentImamMovesOn() {
        SettingsFixture f;
        f.startSettings();
        ChangeLog log(f.cfg());
        SettingsModel m(f.env());
        m.unlock();
        QVERIFY(m.addImam(QStringLiteral("الشيخ أحمد")).ok());
        QCOMPARE(log.lastKeys(), (QStringList{QStringLiteral("imamList"), QStringLiteral("imamName")}));   // a name added is the name shown (1.0.6, S-3)
        QVERIFY(m.addImam(QStringLiteral("الشيخ علي")).ok());
        QCOMPARE(f.cfg().config().imamName, QStringLiteral("الشيخ علي"));
        QVERIFY(m.removeImam(QStringLiteral("الشيخ علي")).ok());
        QCOMPARE(f.cfg().config().imamName, QStringLiteral("الشيخ أحمد"));
        QVERIFY(m.removeImam(QStringLiteral("الشيخ أحمد")).ok());
        QCOMPARE(f.cfg().config().imamName, QString());
        QVERIFY(m.addImam(QStringLiteral("   ")).ok());  // blank: nothing
        QVERIFY(m.imams().isEmpty());
    }

    /// 1.0.6, S-3: a name is added because it is the imam's name now: it is selected in the same change, so one undo takes both back. A name that is in the list
    /// already (in any letter case) is selected as the list has it. Before the change: the wall went on showing the old name.
    void anAddedImamIsSelectedInTheSameChange() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QVERIFY(m.addImam(QStringLiteral("Ahmad")).ok());
        f.clock.advanceMs(config::kUndoCoalesceMs + 1);   // two names within 2 s would be one undo entry (core/config/undo.h)
        ChangeLog log(f.cfg());
        QVERIFY(m.addImam(QStringLiteral("  الشيخ علي ")).ok());
        QCOMPARE(log.changes.size(), 1);
        QCOMPARE(f.cfg().config().imamList, (QStringList{QStringLiteral("Ahmad"), QStringLiteral("الشيخ علي")}));
        QCOMPARE(f.cfg().config().imamName, QStringLiteral("الشيخ علي"));
        QVERIFY(m.undo().ok());
        QCOMPARE(f.cfg().config().imamList, QStringList{QStringLiteral("Ahmad")});
        QCOMPARE(f.cfg().config().imamName, QStringLiteral("Ahmad"));
        QVERIFY(m.addImam(QStringLiteral("الشيخ علي")).ok());
        QVERIFY(m.addImam(QStringLiteral("AHMAD")).ok());
        QCOMPARE(f.cfg().config().imamList.size(), 2);
        QCOMPARE(f.cfg().config().imamName, QStringLiteral("Ahmad"));   // a name of the list, never one that only looks like it
    }

    /// Row 37: the 41st name is refused in words, and nothing changes. The person is told before he types a name, and the list stays open so that he can delete
    /// one. Before the change: the name was dropped without a word.
    void aFullImamListSaysSo() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) {
                    for (int i = 0; i < config::kMaxImamList; ++i) c.imamList << QStringLiteral("الشيخ %1").arg(i);
                    c.imamName = c.imamList.first();
                }).ok());
        const QStringList full = f.cfg().config().imamList;
        QCOMPARE(int(full.size()), int(config::kMaxImamList));
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        ChangeLog log(f.cfg());
        const common::Status refused = s->model()->addImam(QStringLiteral("الشيخ الجديد"));
        QVERIFY(!refused.ok());
        const QString words = QStringLiteral("القائمة ممتلئة. احذف اسماً ثم أضف الاسم الجديد.");
        QCOMPARE(SettingsOverlay::errorToast(refused.error(), QString()).title, words);
        QVERIFY(log.changes.isEmpty());
        s->activateRow(QStringLiteral("imam.list"));
        auto* list = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(list);
        list->choose(0);   // «إضافة إمام»
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(list));   // no name is typed for nothing
        const shell::ToastSpec* t = f.win().toasts()->current();
        QVERIFY(t);
        QCOMPARE(t->title, words);
        QCOMPARE(f.cfg().config().imamList, full);
        // a name that is there already needs no room: it is selected
        QVERIFY(s->model()->addImam(full.last()).ok());
        QCOMPARE(f.cfg().config().imamName, full.last());
    }

    /// The imam list says what a press on a name does, and its button closes it: nothing there is cancelled, every change is saved already. Other lists keep «إلغاء».
    void theImamListSaysWhatAPressDoesAndItsButtonCloses() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        s->activateRow(QStringLiteral("imam.list"));
        auto* list = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(list);
        QCOMPARE(list->cancelLabel(), QStringLiteral("إغلاق"));
        QCOMPARE(list->footer(), QString());   // no name to press yet
        list->choose(0);
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("الشيخ أحمد"));
        // a projector that comes and goes meanwhile takes the dialog to the other window and back, and the next letter still joins what is typed (ruling 902)
        QWidget operators;
        operators.resize(900, 600);
        operators.show();
        for (QWidget* place : {&operators, static_cast<QWidget*>(nullptr)}) {
            d->edit()->deselect();
            f.ov().setDesk(place);
            QVERIFY(d->isVisible());
            QVERIFY(!d->edit()->hasSelectedText());
        }
        d->submit();
        QCOMPARE(list->footer(), QStringLiteral("اضغط على اسم لحذفه من القائمة"));
        list->choose(1);
        auto* question = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(question && question != list);
        QCOMPARE(question->cancelLabel(), QStringLiteral("إلغاء"));
        question->choose(1);
        QVERIFY(f.cfg().config().imamList.isEmpty());
        QCOMPARE(list->footer(), QString());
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

    // ---- UX-D9 part one (rulings 645, 662): what stands under a text field --------------------------------------------------------------
    /// Every text field says how to switch to Arabic; only the announcement sends a person to the phone (the phone sets nothing else, README 4.1);
    /// nothing names the on-screen keys, which do not exist in part one. Before the change: the hint was empty everywhere.
    void everyTextFieldSaysHowToSwitchToArabicAndOnlyTheAnnouncementSendsToThePhone() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        const QStringList phoneLines{str(Str::PhoneHintConnected), str(Str::PhoneHintNone), str(Str::PhoneHintOffline)};
        for (const char* id : {"mosqueName", "announcementText", "location.name", "supportContact"}) {
            const TextSpec spec = m.textSpec(QString::fromLatin1(id));
            const bool announcement = QByteArray(id) == "announcementText";
            QVERIFY2(spec.hint.startsWith(str(Str::TypeHint)), id);
            QVERIFY2(spec.hintLatin.startsWith(str(Str::TypeHintLatin)), id);
            QVERIFY2(!spec.hint.contains(str(Str::TypeHintLatin)) && !spec.hintLatin.contains(str(Str::TypeHint)), id);   // one layout line at a time
            int phone = 0;
            for (const QString& line : phoneLines) phone += spec.hint.contains(line) ? 1 : 0;
            QCOMPARE(phone, announcement ? 1 : 0);
            QCOMPARE(spec.hint.contains(QLatin1Char('\n')), announcement);
            QVERIFY2(!spec.hint.contains(QStringLiteral("لوحة الحروف")) && !spec.hintLatin.contains(QStringLiteral("لوحة الحروف")), id);
            QCOMPARE(spec.emptyMessage.isEmpty(), QByteArray(id) != "mosqueName");
        }
        const TextSpec imam = m.imamAddSpec();
        QCOMPARE(imam.hint, str(Str::TypeHint));
        QCOMPARE(imam.hintLatin, str(Str::TypeHintLatin));
        QCOMPARE(imam.maxChars, config::kMaxImamName);
        QVERIFY(imam.emptyMessage.isEmpty());
    }

    /// The announcement's phone line is the phone's real state: none paired, paired and none connected, one connected.
    void theAnnouncementsPhoneLineFollowsThePhonesRealState() {
        SettingsFixture f;
        f.startSettings();
        QSet<QString> connected;
        f.hub->services.connectedDevices = [&connected] { return connected; };
        SettingsModel m(f.env());
        m.unlock();
        const auto phoneLine = [&] { return m.textSpec(QStringLiteral("announcementText")).hint.section(QLatin1Char('\n'), 1); };
        QCOMPARE(phoneLine(), str(Str::PhoneHintNone));
        const auto paired = f.secrets().addDevice(QStringLiteral("هاتف الإمام"));
        QVERIFY(paired.ok());
        const QString id = paired.value().info.id;
        QCOMPARE(phoneLine(), str(Str::PhoneHintOffline));
        connected.insert(QStringLiteral("another-phone"));   // a connection that is not a paired phone of this list
        QCOMPARE(phoneLine(), str(Str::PhoneHintOffline));
        connected.insert(id);
        QCOMPARE(phoneLine(), str(Str::PhoneHintConnected));
        f.hub->services.connectedDevices = nullptr;           // no server wired: nobody is connected
        QCOMPARE(phoneLine(), str(Str::PhoneHintOffline));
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

    // ---- ruling 152: a place is written for the operator, never as an id, a code or Latin digits --------------------------------------------

    void aNamedPlaceShowsItsNameOnlyAndTheZoneAndAngleLiveUnderThePlace() {   // rulings 152 and 204
        qputenv("MITHNAH_CONTENT_DIR", QByteArrayLiteral(MITHNAH_CONTENT_DIR));
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) {
                    c.location.lat = 32.0256;
                    c.location.lng = 44.3269;
                    c.zone = QStringLiteral("Asia/Baghdad");
                    c.method = QStringLiteral("JafariWide");
                    c.locationSource = QStringLiteral("city");
                }).ok());
        SettingsModel m(f.env());
        m.unlock();
        auto find = [&](Tab t, const char* id) -> const Row* {
            static QVector<Row> keep;
            keep = m.rows(t);
            for (const Row& r : keep)
                if (r.id == QLatin1String(id)) return &r;
            return nullptr;
        };
        QVERIFY2(!find(Tab::Place, "loc.coords"), "a named place shows no coordinates");
        QVERIFY2(!find(Tab::Phones, "loc.zone") && !find(Tab::Backup, "loc.zone") && !find(Tab::Update, "loc.zone"), "the zone is under the place only");
        for (const Row& r : m.rows(Tab::Prayer)) QVERIFY2(!r.value.contains(QStringLiteral("°")) && !r.label.contains(QStringLiteral("°")), qPrintable(r.id));
        const Row* zone = find(Tab::Place, "loc.zone");
        QVERIFY(zone);
        QCOMPARE(zone->label, QStringLiteral("المنطقة الزمنية"));
        QVERIFY2(zone->value.contains(QStringLiteral("غرينتش")) && zone->value.contains(QStringLiteral("٣")), qPrintable(zone->value));
        const Row* angle = find(Tab::Place, "method.angle");
        QVERIFY(angle);
        QVERIFY2(angle->value.contains(QStringLiteral("١٨°")), qPrintable(angle->value));
        for (const Row& r : m.rows(Tab::Place)) {
            QVERIFY2(!r.value.contains(QLatin1String("Asia/")) && !r.value.contains(QLatin1String("Baghdad")), qPrintable(r.id));
            if (r.id == QLatin1String("loc.zone"))
                for (QChar ch : r.value) QVERIFY2(!(ch.unicode() >= '0' && ch.unicode() <= '9') && !(ch.unicode() >= 'A' && ch.unicode() <= 'z'), qPrintable(r.value));
        }
        // a place typed in by hand shows its coordinates, written by the one shared writer
        QVERIFY(f.cfg().update([](config::Config& c) { c.locationSource = QStringLiteral("manual"); }).ok());
        const Row* coords = find(Tab::Place, "loc.coords");
        QVERIFY(coords);
        QCOMPARE(coords->value, shell::place::coordinatesText(32.0256, 44.3269));
        // a zone the rules do not know leaves the row out: the id is never the fallback
        QVERIFY(f.cfg().update([](config::Config& c) { c.zone = QStringLiteral("Nowhere/Atlantis"); }).ok());
        QVERIFY2(!find(Tab::Place, "loc.zone"), "no zone row without readable rules");
    }

    void locationWarningIsTruthNotANameComparison() {
        // old defect 16: the warning compared the NAME with one Arabic spelling
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        auto hasWarning = [&] {
            for (const Row& r : m.rows(Tab::Place))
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
        submitGate(s, QStringLiteral("1357"));
        QVERIFY(s->isLocked());
        QVERIFY(s->currentRows().isEmpty());
        QVERIFY2(!s->gateStatus().message.isEmpty(), "a wrong PIN says why");
        // the model refuses writes before the gate opened it, whatever the caller does
        QVERIFY(!s->model()->toggle(QStringLiteral("feature.maghribPivot")).ok());
        QCOMPARE(s->model()->toggle(QStringLiteral("feature.maghribPivot")).error().code, std::string(codes::kLocked));
        QVERIFY(!s->model()->importConfig(QStringLiteral("/nonexistent.json")).ok());
        submitGate(s, QStringLiteral("2468"));
        QVERIFY(!s->isLocked());
        QVERIFY(!s->currentRows().isEmpty());
    }

    void defect1_wrongPinsLockOutAndTheCorrectOneIsThenRefusedToo() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        for (int i = 0; i < 8; ++i) submitGate(s, QStringLiteral("1111"));
        QVERIFY(s->isLocked());
        submitGate(s, QStringLiteral("2468"));  // the right one during the lockout: still no
        QVERIFY(s->isLocked());
        f.clock.advanceMs(60LL * 60 * 1000);       // the lockout is over
        submitGate(s, QStringLiteral("2468"));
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
        submitGate(s, QStringLiteral("2468"));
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
        // the reason is asked of the store without any PIN attempt (the old authorize(QString()) could count an empty PIN as wrong)
        const QString reason = unusableStoreMessage(&f.secrets(), QString());
        QVERIFY(!reason.isEmpty());
        QCOMPARE(s->gateStatus().message, reason);
        submitGate(s, QStringLiteral("1234"));
        QVERIFY(s->isLocked());
        QCOMPARE(s->gateStatus().message, reason);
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
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLocked(), 20000);
        f.key(Qt::Key_Escape);
        QVERIFY(!f.ov().isOpen(QStringLiteral("settings")));
    }

    /// The chosen section lies on a ground of its own in the list and its name is bold: told by more than the colour of its words.
    void theChosenSectionLiesOnItsOwnGround() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        // how many pixels of a name are nearer to the colour of its words than to its ground: the bold name has more of them
        const auto inkOf = [](const QImage& img, const QRect& r, const QColor& ground, const QColor& words) {
            const auto away = [](const QColor& a, const QColor& b) { return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()); };
            int n = 0;
            for (int y = r.top(); y <= r.bottom(); ++y)
                for (int x = r.left() + r.height() / 2; x <= r.right() - r.height() / 4; ++x)
                    if (const QColor c = img.pixelColor(x, y); away(c, words) < away(c, ground)) ++n;
            return n;
        };
        QVector<int> boldInk, plainInk(kTabCount);
        for (int t = 0; t < kTabCount; ++t) {
            s->setTab(static_cast<Tab>(t));
            const QImage img = s->grab().toImage();
            const QRect name = s->tabRect(static_cast<Tab>(t));
            boldInk << inkOf(img, name, f.rt->host().theme.palette().bgSurface, f.rt->host().theme.palette().accent);
            const QRect other = s->tabRect(static_cast<Tab>((t + 1) % kTabCount));
            plainInk[(t + 1) % kTabCount] = inkOf(img, other, f.rt->host().theme.palette().bgInset, f.rt->host().theme.palette().textSecondary);
            const QColor chosen = f.rt->host().theme.palette().bgSurface, list = f.rt->host().theme.palette().bgInset;
            for (int i = 0; i < kTabCount; ++i) {
                const QRect r = s->tabRect(static_cast<Tab>(i));
                QVERIFY(!r.isEmpty());
                const QColor px = img.pixelColor(r.left() + 10, r.center().y());
                const QColor want = i == t ? chosen : list;
                QVERIFY2(std::abs(px.red() - want.red()) <= 3 && std::abs(px.green() - want.green()) <= 3 && std::abs(px.blue() - want.blue()) <= 3,
                         qPrintable(QStringLiteral("item %1, chosen %2: %3 where %4 was wanted").arg(i).arg(t).arg(px.name(), want.name())));
            }
        }
        for (int t = 0; t < kTabCount; ++t)
            QVERIFY2(boldInk[t] * 100 > plainInk[t] * 105, qPrintable(QStringLiteral("item %1: bold %2, plain %3").arg(t).arg(boldInk[t]).arg(plainInk[t])));
    }

    // ---- the shape of the eight sections ---------------------------------------------------------------------------------------------------

    /// Every row the five tabs had (the time tab's own aside) stands in one section, and in no other. Two states bring out the rows that are there only
    /// sometimes.
    void everyRowOfTheOldTabsStandsInExactlyOneSection() {
        qputenv("MITHNAH_CONTENT_DIR", QByteArrayLiteral(MITHNAH_CONTENT_DIR));
        QMap<QString, Tab> seen;
        const auto take = [&seen](const SettingsModel& m) {
            QSet<QString> now;
            for (int t = 0; t < kTabCount; ++t) {
                if (static_cast<Tab>(t) == Tab::Time) continue;
                for (const Row& r : m.rows(static_cast<Tab>(t))) {
                    if (r.kind == RowKind::Header) continue;
                    QVERIFY2(!now.contains(r.id), qPrintable(r.id + QStringLiteral(" stands twice")));
                    now.insert(r.id);
                    seen.insert(r.id, static_cast<Tab>(t));
                }
            }
        };
        QString device;
        {   // as installed: the default place, no PIN, no phone, nothing to undo, nothing to install
            SettingsFixture f;
            f.startSettings();
            FakeUpdate fake;
            f.hub->setUpdateBackend(&fake);
            fake.set(UpdateStatus::Phase::Idle);
            SettingsModel m(f.env());
            m.unlock();
            take(m);
            QVERIFY(m.toggle(QStringLiteral("feature.configBackup")).ok());
            take(m);
        }
        {   // everything set
            SettingsFixture f;
            f.startSettings();
            FakeUpdate fake;
            f.hub->setUpdateBackend(&fake);
            fake.st.version = QStringLiteral("9.9.9");
            fake.st.currentVersion = QStringLiteral("1.0.9");
            fake.set(UpdateStatus::Phase::Ready);
            QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
            const auto paired = f.secrets().addDevice(QStringLiteral("هاتف الإمام"));
            QVERIFY(paired.ok());
            device = QStringLiteral("device:") + paired.value().info.id;
            QVERIFY(f.cfg().update([](config::Config& c) {
                        c.features.announcementBanner = true;
                        c.announcementText = QStringLiteral("مجلس عزاء الليلة");
                        c.method = QStringLiteral("JafariWide");
                        c.zone = QStringLiteral("Asia/Baghdad");
                        c.locationSource = QStringLiteral("manual");
                    }).ok());
            SettingsModel m(f.env());
            m.unlock();
            QTemporaryDir pictures;
            QVERIFY(m.setLogo(pngFile(pictures, "logo.png", 'a')).ok());
            QVERIFY(m.toggle(QStringLiteral("feature.autoContentToday")).ok());   // a change to undo
            take(m);
        }
        QMap<QString, Tab> wanted;
        const auto in = [&wanted](Tab t, std::initializer_list<const char*> ids) {
            for (const char* id : ids) wanted.insert(QString::fromLatin1(id), t);
        };
        in(Tab::Mosque, {"announcementText", "feature.announcementBanner", "announcementAutoHideSeconds", "mosqueName", "logo.choose", "logo.remove", "imamName", "imam.list"});
        in(Tab::Screen, {"textSize", "clockFormat", "occasionOverride", "feature.autoContentToday", "screens.choose", "screens.note"});
        in(Tab::Prayer, {"method", "calendar", "hijriCorrection", "hijri.hint", "feature.maghribPivot", "adjust.fajr", "adjust.sunrise", "adjust.dhuhr",
                         "adjust.asr", "adjust.maghrib", "adjust.isha"});
        in(Tab::Place, {"loc.warning", "location.name", "loc.coords", "loc.pick", "loc.hint", "loc.zone", "method.angle"});
        in(Tab::Phones, {"pin.set", "pin.status", "pin.change", "pin.clear", "pin.hint", "devices.none"});
        in(Tab::Update, {"update.auto", "update.version", "update.status", "update.action", "update.install"});
        in(Tab::Backup, {"feature.configBackup", "backup.off", "backup.export", "backup.import", "undo.none", "undo.item.1", "undo.last", "supportContact", "diag.hint",
                         "diag.export"});
        QVERIFY(!device.isEmpty());
        wanted.insert(device, Tab::Phones);
        for (auto it = wanted.cbegin(); it != wanted.cend(); ++it) {
            QVERIFY2(seen.contains(it.key()), qPrintable(it.key() + QStringLiteral(" is in no section")));
            QVERIFY2(seen.value(it.key()) == it.value(), qPrintable(it.key() + QStringLiteral(" is in another section")));
        }
    }

    /// The six prayers' minutes stand in two columns filled by column, the first at the right; Up and Down keep the order of the rows.
    void theMinutesStandInTwoColumnsFilledByColumn() {
        SettingsFixture f;
        f.startSettings();
        f.win().resize(1920, 1080);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Prayer);
        s->grab();
        const auto at = [s](const char* id) { return s->rowRect(QStringLiteral("adjust.") + QString::fromLatin1(id)); };
        const QRect right[] = {at("fajr"), at("sunrise"), at("dhuhr")}, left[] = {at("asr"), at("maghrib"), at("isha")};
        for (int i = 0; i < 3; ++i) {
            QVERIFY(!right[i].isEmpty() && !left[i].isEmpty());
            QCOMPARE(right[i].top(), left[i].top());
            QVERIFY(left[i].right() < right[i].left());
            QCOMPARE(right[i].left(), right[0].left());
            QCOMPARE(left[i].left(), left[0].left());
            if (i) QVERIFY(right[i].top() > right[i - 1].bottom());
        }
        // «+» at the left, as the Left key adds and as in the form of the date and time (finding 4): a click on the button at the row's left end adds
        const kit::Look look(&f.rt->host().theme, f.win().size());
        const QRect fajr = at("fajr");
        const int plusX = fajr.left() + look.px(28) + look.textPx(84) / 2, minusX = plusX + look.textPx(84) + look.textPx(67);
        const auto minutes = [s] {
            for (const Row& r : s->currentRows())
                if (r.id == QLatin1String("adjust.fajr")) return r.step;
            return -99;
        };
        const int before = minutes();
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, QPoint(plusX, fajr.center().y()));
        QCOMPARE(minutes(), before + 1);
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, QPoint(minusX, fajr.center().y()));
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, QPoint(minusX, fajr.center().y()));
        QCOMPARE(minutes(), before - 1);

        s->focusRow(QStringLiteral("adjust.dhuhr"));
        f.key(Qt::Key_Down);
        QCOMPARE(s->focusedRowId(), QStringLiteral("adjust.asr"));
        f.key(Qt::Key_Up);
        QCOMPARE(s->focusedRowId(), QStringLiteral("adjust.dhuhr"));
    }

    /// The list of sections and the rows beside it at the two small windows of the order and every text size: each section's item whole and on its own, its
    /// name on one line, the key line (where there is room) under the last, and no row over the list or over another row.
    void theListOfSectionsAndTheRowsFitTheSmallWindows() {
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768)})
            for (const char* textSize : {"normal", "large", "x-large"}) {
                SettingsFixture f;
                f.startSettings();
                f.win().resize(size);
                f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                SettingsOverlay* s = f.openSettings();
                const QString where = QStringLiteral("%1x%2 %3").arg(size.width()).arg(size.height()).arg(QLatin1String(textSize));
                const kit::Look look(&f.rt->host().theme, size);
                for (int i = 0; i < kTabCount; ++i) {
                    const QRect r = s->tabRect(static_cast<Tab>(i));
                    QVERIFY2(!r.isEmpty() && s->rect().contains(r), qPrintable(where));
                    for (int j = 0; j < i; ++j) QVERIFY2(!r.intersects(s->tabRect(static_cast<Tab>(j))), qPrintable(where));
                    const text::TextStyle smallest = kit::titleStyle(look, 24, look.pal.textPrimary);
                    const int inner = r.width() - 2 * look.px(24);
                    QVERIFY2(kit::blockHeight(str(tabStr(static_cast<Tab>(i))), smallest, inner) <= kit::blockHeight(QStringLiteral("ا"), smallest, inner),
                             qPrintable(where + QStringLiteral(": a name does not stand on one line, section %1").arg(i)));
                }
                const QRect key = s->footerRect();
                if (!key.isEmpty()) QVERIFY2(key.top() > s->tabRect(Tab::Backup).bottom() && s->rect().contains(key), qPrintable(where));
                for (int t = 0; t < kTabCount; ++t) {
                    s->setTab(static_cast<Tab>(t));
                    s->grab();
                    const QVector<SettingsOverlay::RowReport> reports = s->rowReports();
                    for (int i = 0; i < reports.size(); ++i) {
                        const QString row = where + QStringLiteral(" section %1 row ").arg(t) + reports[i].id;
                        QVERIFY2(reports[i].rect.right() < s->tabRect(Tab::Mosque).left() && reports[i].rect.left() >= 0, qPrintable(row));
                        for (int j = 0; j < i; ++j) QVERIFY2(!reports[i].rect.intersects(reports[j].rect), qPrintable(row + QStringLiteral(" over ") + reports[j].id));
                    }
                }
                f.ov().closeTop();
            }
    }

    /// Rows 16 and 18 (addendum section 4.2, first choice): where the list goes on below the view, its clip ends on a whole line. No row is cut through: a row
    /// either shows whole or is left for the scroll, and a wrapped sentence (an information row) may end only after one of its lines (its pitch from its top), so
    /// no letters are cut in half (the hint «... المدير.» of settings-time-unset, the help lines of the time tab). The scroll mark still says more lies below.
    void whereTheListGoesOnItsClipEndsOnAWholeLine() {
        int cut = 0;
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const char* textSize : {"normal", "large", "x-large"}) {
                SettingsFixture f;
                f.startSettings();
                f.win().resize(size);
                f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                SettingsOverlay* s = f.openSettings();
                for (int t = 0; t < kTabCount; ++t) {
                    s->setTab(static_cast<Tab>(t));
                    if (!s->moreLiesBelow()) continue;
                    const QRect clip = s->listClip();
                    const QRect view = s->rowsViewport();
                    QVERIFY(clip.top() >= view.top() && clip.bottom() <= view.bottom() && clip.height() > 0);   // the top edge has its own test
                    if (clip.bottom() < view.bottom()) {   // what the owner sees: nothing of a row is painted below the clip, and nothing there can be pressed
                        const QImage img = s->grab().toImage();
                        const QRect band(view.left() + 12, clip.bottom() + 1, view.width() - 24, view.bottom() - clip.bottom());   // clear of the scroll mark at the left edge
                        const QRgb ground = img.pixel(band.right(), band.top());
                        int painted = 0;
                        for (int y = band.top(); y <= band.bottom(); ++y)
                            for (int x = band.left(); x <= band.right(); ++x)
                                if (img.pixel(x, y) != ground) ++painted;
                        QVERIFY2(painted == 0, qPrintable(QStringLiteral("%1x%2 %3 tab %4: %5 pixels painted below the clip").arg(size.width()).arg(size.height())
                                                              .arg(QLatin1String(textSize)).arg(t).arg(painted)));
                        const QString before = s->focusedRowId();
                        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, band.center());
                        QCOMPARE(s->focusedRowId(), before);
                    }
                    for (const SettingsOverlay::RowReport& r : s->rowReports()) {
                        if (r.rect.top() > clip.bottom() || r.rect.bottom() <= clip.bottom()) continue;   // wholly below the clip, or wholly in it
                        if (r.rect.top() <= clip.top()) continue;                                           // a row taller than the view: nothing better
                        if (r.id == s->focusedRowId()) continue;                                            // the focused row is never hidden
                        ++cut;
                        const QString where = QStringLiteral("%1x%2 %3 tab %4 row %5: rows %6..%7, clip ends %8").arg(size.width()).arg(size.height())
                                                  .arg(QLatin1String(textSize)).arg(t).arg(r.id).arg(r.rect.top()).arg(r.rect.bottom()).arg(clip.bottom());
                        QVERIFY2(r.linePitch > 0, qPrintable(where + QStringLiteral(": a row that is not a wrapped sentence is cut")));
                        QVERIFY2((clip.bottom() + 1 - (r.rect.top() + 4)) % r.linePitch == 0, qPrintable(where + QStringLiteral(": the sentence is cut inside a line")));
                    }
                }
            }
        qInfo("%d sentences end on a whole line at the clip", cut);
    }

    /// The same at the top edge (the 1.0.4 goldens: settings-update-waiting-1366x768 showed the foot of a hint under the tab bar, settings-update-failed-version
    /// -1920x1080 a row cut flush under it, as 1.0.3 did): when the list is scrolled, a row cut by the top of the view is left for the scroll, and a wrapped
    /// sentence starts at one of its whole lines. Nothing is painted above the clip, and nothing there can be pressed. Scrolled by focusing each tab's last row.
    void whereTheListIsScrolledItsClipStartsOnAWholeLine() {
        int cut = 0, scrolled = 0;
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const char* textSize : {"normal", "large", "x-large"}) {
                SettingsFixture f;
                f.startSettings();
                f.win().resize(size);
                f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                SettingsOverlay* s = f.openSettings();
                for (int t = 0; t < kTabCount; ++t) {
                    s->setTab(static_cast<Tab>(t));
                    if (!s->moreLiesBelow()) continue;
                    QString last;
                    for (const Row& row : s->currentRows())
                        if (row.focusable()) last = row.id;
                    if (last.isEmpty()) continue;
                    s->focusRow(last);
                    s->grab();   // the paint follows the focus
                    const QRect clip = s->listClip();
                    const QRect view = s->rowsViewport();
                    QVERIFY(clip.top() >= view.top() && clip.bottom() <= view.bottom() && clip.height() > 0);
                    const QString at = QStringLiteral("%1x%2 %3 tab %4").arg(size.width()).arg(size.height()).arg(QLatin1String(textSize)).arg(t);
                    if (clip.top() > view.top()) {
                        ++scrolled;
                        const QImage img = s->grab().toImage();
                        const QRect band(view.left() + 12, view.top(), view.width() - 24, clip.top() - view.top());   // clear of the scroll mark at the left edge
                        const QRgb ground = img.pixel(band.right(), band.bottom());
                        int painted = 0;
                        for (int y = band.top(); y <= band.bottom(); ++y)
                            for (int x = band.left(); x <= band.right(); ++x)
                                if (img.pixel(x, y) != ground) ++painted;
                        QVERIFY2(painted == 0, qPrintable(at + QStringLiteral(": %1 pixels painted above the clip").arg(painted)));
                        const QString before = s->focusedRowId();
                        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, band.center());
                        QCOMPARE(s->focusedRowId(), before);
                    }
                    for (const SettingsOverlay::RowReport& r : s->rowReports()) {
                        if (r.rect.bottom() < clip.top() || r.rect.top() >= clip.top()) continue;   // wholly above the clip, or wholly in it
                        if (r.rect.bottom() >= clip.bottom()) continue;                              // a row taller than the view: nothing better
                        if (r.id == s->focusedRowId()) continue;                                     // the focused row is never hidden
                        ++cut;
                        const QString where = at + QStringLiteral(" row %1: rows %2..%3, clip starts %4").arg(r.id).arg(r.rect.top()).arg(r.rect.bottom()).arg(clip.top());
                        QVERIFY2(r.linePitch > 0, qPrintable(where + QStringLiteral(": a row that is not a wrapped sentence is cut")));
                        QVERIFY2((clip.top() - (r.rect.top() + 4)) % r.linePitch == 0, qPrintable(where + QStringLiteral(": the sentence is cut inside a line")));
                    }
                }
            }
        qInfo("%d tabs scrolled, %d sentences start on a whole line at the clip", scrolled, cut);
        QVERIFY2(scrolled > 0, "no tab scrolled far enough to move the clip's top: the checks above tested nothing");
    }

    void noPinMeansNoPrompt() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        QVERIFY(!s->isLocked());
        QCOMPARE(s->tab(), Tab::Mosque);
    }

    // ---- defect 3: the PIN state and the PIN flow -----------------------------------------------------------------------------------------

    void defect3_pinRowsShowTheStoreAndChangeNeedsTheCurrentPin() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        auto ids = [&] {
            QStringList l;
            for (const Row& r : m.rows(Tab::Phones)) l << r.id;
            return l;
        };
        QVERIFY(ids().contains(QStringLiteral("pin.set")));
        QVERIFY(!ids().contains(QStringLiteral("pin.clear")));

        PinFlow set(&f.secrets(), PinFlow::Kind::Set);
        QCOMPARE(set.stage(), PinFlow::Stage::New);
        submitFlow(set, QStringLiteral("2468"));
        QCOMPARE(set.stage(), PinFlow::Stage::Confirm);
        submitFlow(set, QStringLiteral("2469"));  // mismatch: back to the first entry, nothing set
        QCOMPARE(set.stage(), PinFlow::Stage::New);
        QCOMPARE(f.secrets().pinState(), security::PinState::NotSet);
        submitFlow(set, QStringLiteral("2468"));
        submitFlow(set, QStringLiteral("2468"));
        QCOMPARE(set.stage(), PinFlow::Stage::Done);
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
        QVERIFY(ids().contains(QStringLiteral("pin.change")));
        QVERIFY(ids().contains(QStringLiteral("pin.clear")));

        // change: the CURRENT pin first; a wrong one changes nothing and costs an attempt
        PinFlow change(&f.secrets(), PinFlow::Kind::Change);
        QCOMPARE(change.stage(), PinFlow::Stage::Current);
        submitFlow(change, QStringLiteral("0000"));
        QVERIFY(change.stage() != PinFlow::Stage::Done);
        QVERIFY(f.secrets().authorize(QStringLiteral("2468")).granted());
        submitFlow(change, QStringLiteral("2468"));
        QCOMPARE(change.stage(), PinFlow::Stage::New);
        submitFlow(change, QStringLiteral("1357"));
        submitFlow(change, QStringLiteral("1357"));
        QCOMPARE(change.stage(), PinFlow::Stage::Done);
        QVERIFY(!f.secrets().authorize(QStringLiteral("2468")).granted());
        QVERIFY(f.secrets().authorize(QStringLiteral("1357")).granted());

        // clear needs the current pin too
        PinFlow clear(&f.secrets(), PinFlow::Kind::Clear);
        submitFlow(clear, QStringLiteral("9999"));
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
        submitFlow(clear, QStringLiteral("1357"));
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
        for (const Row& r : m.rows(Tab::Phones)) hasClear = hasClear || r.id == QLatin1String("pin.clear");
        QVERIFY(hasClear);
    }

    void pinFlowDialogFromTheScreenSetsAPin() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Phones);
        s->activateRow(QStringLiteral("pin.set"));
        auto* d = qobject_cast<PinFlowDialog*>(f.ov().top());
        QVERIFY(d);
        submitDialog(d, QStringLiteral("2468"));
        submitDialog(d, QStringLiteral("2468"));
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
    }

    // ---- defect 4: undo and the PIN ------------------------------------------------------------------------------------------------------

    void defect4_undoRightAfterSettingAPinLeavesThePinSet() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QVERIFY(m.toggle(QStringLiteral("feature.maghribPivot")).ok());  // an undoable change exists
        PinFlow set(&f.secrets(), PinFlow::Kind::Set);
        submitFlow(set, QStringLiteral("2468"));
        submitFlow(set, QStringLiteral("2468"));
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

    /// While a message is up: the sections and the key line are beside it, the rows end above it and the focused row is clear of it. When it leaves, they come back.
    void aMessageAtTheFootCoversNeitherTheSectionsNorTheKeyLineNorTheFocusedRow() {
        SettingsFixture f;
        f.startSettings();
        for (const QSize size : {QSize(1280, 720), QSize(1920, 1080)}) {
            f.win().resize(size);
            SettingsOverlay* s = f.openSettings();
            s->setGeometry(QRect(QPoint(0, 0), size));
            s->setTab(Tab::Prayer);
            s->focusRow(s->currentRows().last().id);   // the row at the foot of the list, where the message comes
            s->grab();
            const QRect footer = s->footerRect();
            const QRect full = s->rowsViewport();
            QVERIFY(!footer.isEmpty());
            shell::ToastSpec t;
            t.key = QStringLiteral("settings.undo");
            t.title = QStringLiteral("حُفظ");
            t.actionLabel = QStringLiteral("تراجع");
            f.win().toasts()->post(t);
            s->grab();
            const int top = s->mapFrom(&f.win(), f.win().toasts()->pos()).y();
            QCOMPARE(s->footerRect(), footer);
            const QRect message(s->mapFrom(&f.win(), f.win().toasts()->pos()), f.win().toasts()->size());
            QVERIFY(!message.intersects(footer));
            for (int i = 0; i < kTabCount; ++i) QVERIFY(!message.intersects(s->tabRect(static_cast<Tab>(i))));   // the message names a section: the list stays readable
            QVERIFY2(s->rowsViewport().bottom() < top, qPrintable(QStringLiteral("%1 %2").arg(s->rowsViewport().bottom()).arg(top)));
            const QRect row = s->rowRect(s->focusedRowId());
            QVERIFY2(!row.isNull() && row.bottom() < top, qPrintable(QStringLiteral("%1: %2 %3").arg(s->focusedRowId()).arg(row.bottom()).arg(top)));
            const int held = s->scrollOffset();
            if (size.height() == 720) QVERIFY2(held > 0, "the list is scrolled to its end under the message: this is the case under test");
            f.win().toasts()->dismissCurrent();
            QCOMPARE(s->footerRect(), footer);
            // a list that is scrolled keeps clear of the line of «إغلاق», so only its foot is what it was
            QCOMPARE(s->rowsViewport().bottom(), full.bottom());
            QCOMPARE(s->rowsViewport().top() > full.top(), s->scrollOffset() > 0);
            // the message leaving does not move the list under the mouse, on that paint or the next; the wheel then brings it back inside its end
            for (int paint = 0; paint < 2; ++paint) {
                s->grab();
                QCOMPARE(s->scrollOffset(), held);
            }
            if (held > 0) {
                QWheelEvent wheel(QPointF(20, 200), QPointF(20, 200), QPoint(), QPoint(), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(s, &wheel);
                QVERIFY2(s->scrollOffset() < held, qPrintable(QStringLiteral("%1 %2").arg(s->scrollOffset()).arg(held)));
            }
            f.ov().closeTop();
        }
    }

    void undoToastOnlyForAChangeMadeOnTheScreenWhileItIsOpen() {
        SettingsFixture f;
        f.startSettings();
        // a phone edit while the screen is closed: no toast
        QVERIFY(f.cfg().update([](config::Config& c) { c.mosqueName = QStringLiteral("من الهاتف"); }, config::Origin::Phone).ok());
        QVERIFY(f.win().toasts()->currentKey() != QStringLiteral("settings.undo"));
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s->model()->toggle(QStringLiteral("feature.maghribPivot")).ok());
        QCOMPARE(f.win().toasts()->currentKey(), QStringLiteral("settings.undo"));
        f.win().toasts()->dismissCurrent();
        // a phone edit while the screen is open: no new toast
        QVERIFY(f.cfg().update([](config::Config& c) { c.mosqueName = QStringLiteral("آخر"); }, config::Origin::Phone).ok());
        QVERIFY(!f.win().toasts()->isShowing());
        // the toast goes away with the screen
        QVERIFY(s->model()->toggle(QStringLiteral("feature.maghribPivot")).ok());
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

    /// UX-D22 (ruling 818): the «تم الحفظ» toast's button is for the mouse; the second line names the row that does the same by the keys, by the row's own label and
    /// its tab's own name, both taken from the strings the screen is drawn with. With the toast showing, that row is reached by keys alone and undoes the same change.
    void theUndoToastNamesTheUndoRowAndTheKeysReachItAndUndoTheSameChange() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        const bool before = f.cfg().config().features.maghribPivot;
        QVERIFY(s->model()->toggle(QStringLiteral("feature.maghribPivot")).ok());
        QCOMPARE(f.cfg().config().features.maghribPivot, !before);
        const shell::ToastSpec* t = f.win().toasts()->current();
        QVERIFY(t && f.win().toasts()->currentKey() == QStringLiteral("settings.undo"));
        QCOMPARE(t->hint, undoRowHint());
        QVERIFY2(t->hint.contains(str(Str::UndoLast)), qPrintable(t->hint));
        QVERIFY2(t->hint.contains(str(tabStr(kUndoRowTab))), qPrintable(t->hint));
        QVERIFY2(!t->hint.contains(QRegularExpression(QStringLiteral("[A-Za-z0-9%]"))), qPrintable(t->hint));
        // the row the line names is the row of that label, on that tab
        const QVector<Row> rows = s->model()->rows(kUndoRowTab);
        const auto it = std::find_if(rows.begin(), rows.end(), [](const Row& r) { return r.id == QLatin1String("undo.last"); });
        QVERIFY(it != rows.end());
        QCOMPARE(it->label, str(Str::UndoLast));

        // by keys alone, the toast still showing: the tabs by PageDown, the rows by Down, then Enter
        s->setTab(Tab::Mosque);
        for (int i = 0; i < kTabCount && s->tab() != kUndoRowTab; ++i) f.key(Qt::Key_PageDown);
        QCOMPARE(s->tab(), kUndoRowTab);
        for (int i = 0; i < 200 && s->focusedRowId() != QLatin1String("undo.last"); ++i) f.key(Qt::Key_Down);
        QCOMPARE(s->focusedRowId(), QStringLiteral("undo.last"));
        QVERIFY(f.win().toasts()->isShowing());
        f.key(Qt::Key_Return);
        QCOMPARE(f.cfg().config().features.maghribPivot, before);   // the same change, undone
    }

    void theUndoToastWithItsSecondLineFitsEveryWindowAndTextSize() {
        for (const QString& size : {QStringLiteral("normal"), QStringLiteral("large"), QStringLiteral("x-large")}) {
            for (const QSize& win : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                SettingsFixture f;
                f.startSettings();
                // through the config: every saved change sets the theme's size from it, so a size given to the theme alone is gone with the toggle below
                QVERIFY(f.cfg().update([&](config::Config& c) { c.textSize = size; }).ok());
                f.win().resize(win);
                QCoreApplication::processEvents();
                SettingsOverlay* s = f.openSettings();
                QVERIFY(s->model()->toggle(QStringLiteral("feature.maghribPivot")).ok());
                QVERIFY(f.win().toasts()->isShowing());
                QCOMPARE(f.cfg().config().textSize, size);
                const QString what = size + QLatin1Char(' ') + QString::number(win.width()) + QLatin1Char('x') + QString::number(win.height());
                const QRect g = f.win().toasts()->geometry();
                QVERIFY2(f.win().rect().contains(g), qPrintable(what + QStringLiteral(": toast outside the window")));
                QVERIFY2(g.top() >= f.win().height() / 2, qPrintable(what + QStringLiteral(": toast covers the upper half: ") + QString::number(g.top()) + QLatin1Char('+') + QString::number(g.height())));
            }
        }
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
        QCOMPARE(s->tab(), Tab::Screen);
        f.key(Qt::Key_PageUp);
        QCOMPARE(s->tab(), Tab::Mosque);
        const auto minutes = [&f] { return f.cfg().config().adjustmentsMinutes[0]; };
        s->setTab(Tab::Prayer);
        s->focusRow(QStringLiteral("adjust.fajr"));
        f.key(Qt::Key_Left);   // left = more: the minutes keep their arrows
        s->setTab(Tab::Mosque);   // writes the pending minute
        QCOMPARE(minutes(), 1);
        QVERIFY(f.cfg().update([](config::Config& c) { c.announcementText = QStringLiteral("مجلس عزاء الليلة"); }).ok());   // the switch is there with a text
        s->focusRow(QStringLiteral("feature.announcementBanner"));
        f.key(Qt::Key_Return);
        QVERIFY(f.cfg().config().features.announcementBanner);
        f.key(Qt::Key_Space);
        QVERIFY(!f.cfg().config().features.announcementBanner);
    }

    // ---- 1.0.6, S-1, M1, M2, M3: looking changes nothing ---------------------------------------------------------------------------------

    /// Before the change: one arrow on «طريقة الحساب» saved the next method, and a held one walked to the end of the list.
    void anArrowOnAChoiceRowOpensItsListAndChangesNothing() {
        const std::vector<std::pair<Tab, const char*>> choiceRows = {
            {Tab::Screen, "clockFormat"}, {Tab::Screen, "textSize"},  {Tab::Screen, "occasionOverride"},
            {Tab::Prayer, "method"},      {Tab::Prayer, "calendar"},  {Tab::Prayer, "hijriCorrection"},
        };
        for (const auto& c : choiceRows) {
            for (const int key : {int(Qt::Key_Left), int(Qt::Key_Right)}) {
                SettingsFixture f;
                f.startSettings();
                ChangeLog log(f.cfg());
                SettingsOverlay* s = f.openSettings();
                s->setTab(c.first);
                const QString id = QString::fromLatin1(c.second);
                s->focusRow(id);
                f.hold(key);
                QVERIFY2(log.changes.isEmpty(), c.second);
                auto* list = qobject_cast<ListDialog*>(f.ov().top());
                QVERIFY2(list, c.second);
                QCOMPARE(list->selected(), choiceIndex(*s->model(), id));   // on the value in force: Enter there changes nothing either
                f.key(Qt::Key_Return);
                QVERIFY2(log.changes.isEmpty(), c.second);
                QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));
            }
        }
    }

    /// Before the change: left turned a switch on and right turned it off.
    void anArrowOnASwitchDoesNothing() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Prayer);
        s->focusRow(QStringLiteral("feature.maghribPivot"));
        ChangeLog log(f.cfg());
        f.hold(Qt::Key_Left);
        f.hold(Qt::Key_Right);
        QVERIFY(log.changes.isEmpty());
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));
        const bool before = f.cfg().config().features.maghribPivot;
        f.key(Qt::Key_Return);
        QCOMPARE(f.cfg().config().features.maghribPivot, !before);
    }

    /// Before the change: the second press of a double click landed on whatever method the list had put under the finger. The time counts from the first
    /// paint: a slow PC that draws the list late does not use the guard up. «إلغاء» is never delayed.
    void aSecondClickOnAChoiceRowPicksNothingFromTheList() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Prayer);
        ChangeLog log(f.cfg());
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("method")).center());
        auto* list = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(list);
        int other = -1;   // a method in view that is not the one in force
        for (int i = 0; i < list->items().size() && other < 0; ++i)
            if (i != list->selected() && !list->rowRect(i).isEmpty()) other = i;
        QVERIFY(other >= 0);
        const QPoint at = list->rowRect(other).center();
        list->repaint();   // the first paint
        QTest::mouseClick(list, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseDClick(list, Qt::LeftButton, Qt::NoModifier, at);
        f.guardNowMs += kClickGuardMs - 1;
        list->repaint();   // a later paint does not start the time again
        QTest::mouseClick(list, Qt::LeftButton, Qt::NoModifier, at);
        QVERIFY(log.changes.isEmpty());
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(list));
        f.guardNowMs += 1;
        QTest::mouseClick(list, Qt::LeftButton, Qt::NoModifier, at);   // a deliberate press
        QCOMPARE(log.lastKeys(), QStringList{QStringLiteral("method")});
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));

        s->activateRow(QStringLiteral("method"));
        auto* again = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(again);
        QTest::mouseClick(again, Qt::LeftButton, Qt::NoModifier, again->cancelRect().center());
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));
        QCOMPARE(log.changes.size(), 1);
    }

    /// Before the change: the wheel left the focus on a row out of view, and the next key changed that row unseen.
    void aKeyOnARowOutOfViewOnlyScrollsToIt() {
        for (const int key : {int(Qt::Key_Left), int(Qt::Key_Right), int(Qt::Key_Return), int(Qt::Key_Space)}) {
            for (const char* id : {"method", "feature.maghribPivot", "adjust.fajr"}) {
                SettingsFixture f;
                f.startSettings();
                f.win().resize(1280, 200);   // low enough that the section does not fit
                SettingsOverlay* s = f.openSettings();
                s->setTab(Tab::Prayer);
                const QString row = QString::fromLatin1(id);
                s->focusRow(row);
                s->repaint();   // the list has followed the focus
                ChangeLog log(f.cfg());
                const int notches = QByteArray(id) == "method" ? -40 : 40;   // away from the row: to the end for the first, to the top for the lower ones
                QWheelEvent wheel(QPointF(s->rect().center()), QPointF(s->mapToGlobal(s->rect().center())), QPoint(), QPoint(0, notches * 120), Qt::NoButton,
                                  Qt::NoModifier, Qt::NoScrollPhase, false);
                QCoreApplication::sendEvent(s, &wheel);
                s->repaint();
                QVERIFY2(!s->rowsViewport().contains(s->rowRect(row)), id);
                f.key(key);
                QVERIFY2(log.changes.isEmpty() && !s->hasPendingStep(), id);
                QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));
                QCOMPARE(s->focusedRowId(), row);
                QVERIFY2(s->rowsViewport().contains(s->rowRect(row)), id);
            }
        }
    }

    void escClosesAnInnerDialogBeforeTheScreen() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Screen);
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
        s->setTab(Tab::Screen);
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

    // ---- UX-D9 part one (rulings 645, 662): what the text dialog does with a text it cannot take ----------------------------------------
    /// T2: a text with a character the wall never holds keeps the dialog and the text, and says why beside the field. Before the change: the dialog closed
    /// on the 6001 toast and the typed text was gone.
    void aRefusedTextKeepsTheDialogTheTextAndSaysWhy() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("mosqueName"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        ChangeLog log(f.cfg());
        const QString bad = QStringLiteral("مس\u200bجد");   // a zero-width space: the line edit takes it (a paste), the wall never holds it
        d->edit()->setText(bad);
        d->submit();
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(d));
        QCOMPARE(d->edit()->text(), bad);
        QCOMPARE(d->error(), str(Str::TextBadChars));
        QCOMPARE(d->message(), str(Str::TextBadChars));
        QVERIFY(log.changes.isEmpty());
        d->edit()->setText(QStringLiteral("---"));   // only symbols: the other refusal
        d->submit();
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(d));
        QCOMPARE(d->error(), str(Str::TextNoLetter));
        QVERIFY(log.changes.isEmpty());
        d->edit()->setText(QStringLiteral("مسجد النور"));   // typing again takes the refusal away, and the same dialog saves
        QVERIFY(d->error().isEmpty());
        d->submit();
        QCOMPARE(f.cfg().config().mosqueName, QStringLiteral("مسجد النور"));
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
    }

    /// T3: the limit is said at the limit and not before; an emoji is two units, as the line edit and the config count them.
    /// Before the change: nothing was said, the field cut the text without a word.
    void theLimitIsSaidAtTheLimitAndNotBefore() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("mosqueName"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QString(config::kMaxMosqueName - 1, QLatin1Char('a')));
        QVERIFY2(d->message().isEmpty(), "one before the limit says nothing");
        d->edit()->setText(QString(config::kMaxMosqueName, QLatin1Char('a')));
        QCOMPARE(d->message(), str(Str::LimitReached));
        QCOMPARE(d->edit()->text().size(), config::kMaxMosqueName);
        QTest::keyClick(f.win().windowHandle(), 'b');   // one more is cut, the sentence stays
        QCOMPARE(d->edit()->text().size(), config::kMaxMosqueName);
        QCOMPARE(d->message(), str(Str::LimitReached));
        d->edit()->setText(QString(config::kMaxMosqueName - 2, QLatin1Char('a')) + QStringLiteral("\U0001F600"));   // an emoji is two units
        QCOMPARE(d->message(), str(Str::LimitReached));
        d->edit()->setText(QString(config::kMaxMosqueName - 3, QLatin1Char('a')) + QStringLiteral("\U0001F600"));
        QVERIFY(d->message().isEmpty());
        d->edit()->setText(QString(config::kMaxMosqueName, QLatin1Char('a')));
        d->edit()->backspace();   // a character deleted: the sentence goes
        QVERIFY(d->message().isEmpty());
    }

    /// T4: an empty mosque name is refused beside the field (it would become «مئذنة» silently); an empty announcement is allowed (it clears it).
    /// Before the change: the empty name was saved as «مئذنة» and the dialog closed.
    void anEmptyMosqueNameIsRefusedAndAnEmptyAnnouncementIsNot() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) {
            c.features.announcementBanner = true;
            c.announcementText = QStringLiteral("إعلان قديم");
        }).ok());
        SettingsOverlay* s = f.openSettings();
        const QString before = f.cfg().config().mosqueName;
        s->activateRow(QStringLiteral("mosqueName"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("   "));
        d->submit();
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(d));
        QCOMPARE(d->error(), str(Str::NameEmpty));
        QCOMPARE(f.cfg().config().mosqueName, before);
        d->edit()->clear();
        d->submit();
        QCOMPARE(d->error(), str(Str::NameEmpty));
        f.key(Qt::Key_Escape);
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        s->activateRow(QStringLiteral("announcementText"));
        auto* a = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(a);
        a->edit()->clear();
        a->submit();
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QVERIFY(f.cfg().config().announcementText.isEmpty());
    }

    // ---- 1.0.6, S-4: the announcement stands first, and saving its text shows it -----------------------------------------------------------

    /// Before the change: the text row was hidden while the switch was off, and the three rows stood last.
    void theAnnouncementsTextStandsFirstAndSaysWhenItIsNotShown() {
        SettingsFixture f;
        f.startSettings();
        const QString notShown = QStringLiteral("لا يظهر على الشاشة الآن");
        const QString words = QStringLiteral("مجلس عزاء الليلة");
        SettingsModel m(f.env());
        m.unlock();
        const auto first = [&m] { return m.rows(Tab::Mosque).at(1); };   // under the section's heading
        const auto has = [&m](const char* id) {
            for (const Row& r : m.rows(Tab::Mosque))
                if (r.id == QLatin1String(id)) return true;
            return false;
        };
        QCOMPARE(first().id, QStringLiteral("announcementText"));
        QVERIFY(first().value.isEmpty());   // no text is stored: nothing is kept back, the row says «لا شيء»
        // finding 18: without a text there is nothing to show or hide, so neither row is there, whatever the switch says
        for (const bool on : {true, false}) {
            QVERIFY(m.setBool(QStringLiteral("feature.announcementBanner"), on).ok());
            QVERIFY(!has("feature.announcementBanner"));
            QVERIFY(!has("announcementAutoHideSeconds"));
        }
        QVERIFY(f.cfg().update([&](config::Config& c) { c.announcementText = words; }).ok());
        QVERIFY(has("feature.announcementBanner"));
        QVERIFY(!has("announcementAutoHideSeconds"));
        QCOMPARE(first().id, QStringLiteral("announcementText"));
        QCOMPARE(first().value, notShown);
        QCOMPARE(m.textSpec(QStringLiteral("announcementText")).initial, words);   // the words are kept, and the dialog opens on them
        QVERIFY(m.toggle(QStringLiteral("feature.announcementBanner")).ok());
        QCOMPARE(first().value, words);
        QVERIFY(has("announcementAutoHideSeconds"));
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        QCOMPARE(s->focusedRowId(), QStringLiteral("announcementText"));   // the screen opens on a row an arrow does nothing to
    }

    /// The wall switches the announcement off when its time is over (ConfigStore::endAnnouncement). Before the change: a text saved after that, the same or
    /// another, stayed off the wall. The text and the switch are one change, so one «تراجع» takes back both.
    void aTextSavedAfterAnAnnouncementEndedShowsItAgain() {
        const QString old = QStringLiteral("مجلس عزاء الليلة");
        for (const QString& typed : {old, QStringLiteral("صلاة العيد بعد طلوع الشمس")}) {
            SettingsFixture f;
            f.startSettings();
            QVERIFY(f.cfg().update([&](config::Config& c) { c.announcementText = old; }).ok());   // two changes, so that the save below is an undo entry of its own
            QVERIFY(f.cfg().update([](config::Config& c) { c.features.announcementBanner = true; }).ok());
            QVERIFY(f.cfg().endAnnouncement(old).ok());
            QVERIFY(!f.cfg().config().features.announcementBanner);
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            ChangeLog log(f.cfg());
            s->activateRow(QStringLiteral("announcementText"));
            auto* d = qobject_cast<TextDialog*>(f.ov().top());
            QVERIFY2(d, "the text row is there while the announcement is off");
            QCOMPARE(d->edit()->text(), old);
            d->edit()->setText(typed);
            d->submit();
            QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
            QCOMPARE(f.cfg().config().announcementText, typed);
            QVERIFY(f.cfg().config().features.announcementBanner);
            QCOMPARE(log.changes.size(), 1);   // one save: never a moment with the new text and the old switch
            QCOMPARE(log.lastKeys(), typed == old ? QStringList{QStringLiteral("features.announcementBanner")}
                                                  : (QStringList{QStringLiteral("announcementText"), QStringLiteral("features.announcementBanner")}));
            QVERIFY(f.cfg().undo().ok());
            QCOMPARE(f.cfg().config().announcementText, old);
            QVERIFY(!f.cfg().config().features.announcementBanner);
        }
    }

    /// An empty text shows nothing, so saving it switches nothing on.
    void anEmptyAnnouncementSwitchesNothingOn() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QVERIFY(f.cfg().update([](config::Config& c) { c.announcementText = QStringLiteral("إعلان قديم"); }).ok());
        QVERIFY(m.setText(QStringLiteral("announcementText"), QString()).ok());
        QVERIFY(f.cfg().config().announcementText.isEmpty());
        QVERIFY(!f.cfg().config().features.announcementBanner);
    }

    /// T5 (ruling 662): a text a phone changed while this one was typed needs a second «حفظ». The first says so in the shortened sentence and changes nothing.
    /// Before the change: the first save replaced the phone's text without a word.
    void aTextChangedFromAPhoneMeanwhileNeedsASecondSave() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) {
            c.features.announcementBanner = true;
            c.announcementText = QStringLiteral("الإعلان الأول");
        }).ok());
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("announcementText"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("إعلان المسجد"));
        QVERIFY(f.cfg().update([](config::Config& c) { c.announcementText = QStringLiteral("إعلان من الجوال"); }).ok());   // what the phone page does
        d->submit();
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(d));
        QCOMPARE(d->error(), str(Str::TextChanged));
        QCOMPARE(d->edit()->text(), QStringLiteral("إعلان المسجد"));
        QCOMPARE(f.cfg().config().announcementText, QStringLiteral("إعلان من الجوال"));
        d->submit();   // the second one replaces
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QCOMPARE(f.cfg().config().announcementText, QStringLiteral("إعلان المسجد"));
        // no change meanwhile: one save is enough, and a phone that wrote the very text being saved is no conflict
        s->activateRow(QStringLiteral("announcementText"));
        auto* e = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(e);
        e->edit()->setText(QStringLiteral("نص ثالث"));
        QVERIFY(f.cfg().update([](config::Config& c) { c.announcementText = QStringLiteral("نص ثالث"); }).ok());
        e->submit();
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        s->activateRow(QStringLiteral("announcementText"));
        auto* g = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(g);
        g->edit()->setText(QStringLiteral("نص رابع"));
        g->submit();
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QCOMPARE(f.cfg().config().announcementText, QStringLiteral("نص رابع"));
    }

    /// A held Enter does not take the phone's text away: only the first press of Enter reaches the field, its repeats are swallowed by the key router, so the
    /// first save says «changed» and the text stays until a fresh press (or the button) saves again. Before the change: the first save replaced it.
    void aHeldEnterNeverReplacesATextAPhoneChanged() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) {
            c.features.announcementBanner = true;
            c.announcementText = QStringLiteral("الإعلان الأول");
        }).ok());
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("announcementText"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("إعلان المسجد"));
        QVERIFY(f.cfg().update([](config::Config& c) { c.announcementText = QStringLiteral("إعلان من الجوال"); }).ok());
        f.hold(Qt::Key_Return);   // one press and its repeats
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(d));
        QCOMPARE(d->error(), str(Str::TextChanged));
        QCOMPARE(f.cfg().config().announcementText, QStringLiteral("إعلان من الجوال"));
        f.key(Qt::Key_Return);   // a fresh press is the second save
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QCOMPARE(f.cfg().config().announcementText, QStringLiteral("إعلان المسجد"));
    }

    /// The imam's name is typed in the same dialog: a refused name keeps it and the text, and a good one is added to the list that stays open under it.
    /// Before the change: the dialog closed on a refusal and the typed name was lost.
    void aRefusedImamNameKeepsTheDialogAndAGoodOneIsAdded() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("imam.list"));
        auto* list = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(list);
        list->choose(0);   // «إضافة»
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        QCOMPARE(d->shownHint(), str(Str::TypeHint));
        const QString bad = QStringLiteral("الشيخ\u200b أحمد");
        d->edit()->setText(bad);
        d->submit();
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(d));
        QCOMPARE(d->edit()->text(), bad);
        QCOMPARE(d->error(), str(Str::TextBadChars));
        QVERIFY(f.cfg().config().imamList.isEmpty());
        d->edit()->setText(QStringLiteral("الشيخ أحمد"));
        d->submit();
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QCOMPARE(f.cfg().config().imamList, QStringList{QStringLiteral("الشيخ أحمد")});
        QCOMPARE(list->items().size(), 2);   // «إضافة» and the new name: the list was rebuilt
    }

    /// Rulings 662, 796: a second change by a phone, after the warning, warns again; a text is never replaced without having been shown.
    /// Before the change: the second change was replaced at the second save without a word.
    void aSecondChangeFromAPhoneWarnsAgain() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) {
            c.features.announcementBanner = true;
            c.announcementText = QStringLiteral("الإعلان الأول");
        }).ok());
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("announcementText"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("إعلان المسجد"));
        QVERIFY(f.cfg().update([](config::Config& c) { c.announcementText = QStringLiteral("من الجوال ١"); }).ok());
        d->submit();
        QCOMPARE(d->error(), str(Str::TextChanged));
        QVERIFY(f.cfg().update([](config::Config& c) { c.announcementText = QStringLiteral("من الجوال ٢"); }).ok());   // newer than what the warning showed
        d->submit();
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(d));
        QCOMPARE(d->error(), str(Str::TextChanged));
        QCOMPARE(f.cfg().config().announcementText, QStringLiteral("من الجوال ٢"));
        d->submit();   // nothing newer: this one replaces
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QCOMPARE(f.cfg().config().announcementText, QStringLiteral("إعلان المسجد"));
    }

    /// Ruling 796: after the warning the dialog stays armed while the person goes on typing: the sentence stays, and the next save saves what is typed.
    /// Before the change: typing took the sentence away (and, with the bool, the next save replaced without it).
    void typingAfterTheWarningKeepsTheSentenceAndTheNextSaveSaves() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) {
            c.features.announcementBanner = true;
            c.announcementText = QStringLiteral("الإعلان الأول");
        }).ok());
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("announcementText"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("إعلان المسجد"));
        QVERIFY(f.cfg().update([](config::Config& c) { c.announcementText = QStringLiteral("من الجوال"); }).ok());
        d->submit();
        QCOMPARE(d->message(), str(Str::TextChanged));
        d->edit()->setText(QStringLiteral("إعلان المسجد الجديد"));   // the person goes on typing
        QCOMPARE(d->message(), str(Str::TextChanged));
        QCOMPARE(f.cfg().config().announcementText, QStringLiteral("من الجوال"));
        d->submit();
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QCOMPARE(f.cfg().config().announcementText, QStringLiteral("إعلان المسجد الجديد"));
        // «إلغاء» takes the sentence away with the dialog and changes nothing
        s->activateRow(QStringLiteral("announcementText"));
        auto* e = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(e);
        e->edit()->setText(QStringLiteral("نص آخر"));
        QVERIFY(f.cfg().update([](config::Config& c) { c.announcementText = QStringLiteral("من الجوال مرة أخرى"); }).ok());
        e->submit();
        QCOMPARE(e->message(), str(Str::TextChanged));
        f.key(Qt::Key_Escape);
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QCOMPARE(f.cfg().config().announcementText, QStringLiteral("من الجوال مرة أخرى"));
    }

    /// Ruling 795: a write that fails keeps the dialog and the text, the toast says why, and Esc leaves; nothing is saved. Before the change: the dialog closed
    /// and the typed text was lost. (Needs the store's write to fail: a file layer in memory.)
    void aFailedWriteKeepsTheDialogAndTheTextAndEscLeaves() {
        storage::MemoryFileOps mem;
        SettingsFixture f;
        f.startSettingsWithLibrary(repoContent(), &mem);
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("mosqueName"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        const QString before = f.cfg().config().mosqueName;
        const QString typed = QStringLiteral("مسجد الهدى");
        d->edit()->setText(typed);
        mem.injectFailure(storage::MemoryFileOps::Op::Replace, f.dir.path() + QLatin1String("/config.json"), storage::kErrIo, 1000);
        d->submit();
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(d));
        QCOMPARE(d->edit()->text(), typed);
        QVERIFY2(f.win().toasts()->isShowing(), "the toast says why");
        QVERIFY2(!f.win().toasts()->current()->hint.isEmpty(), "and what to do about it (UX-D1): not the title alone");
        QCOMPARE(f.win().toasts()->current()->hint, errors::describe(f.win().toasts()->current()->key.toStdString()).hint);
        QCOMPARE(f.cfg().config().mosqueName, before);
        mem.clearFailures();
        f.key(Qt::Key_Escape);
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QCOMPARE(f.cfg().config().mosqueName, before);
    }

    /// The painted buttons of the dialog take the mouse where measured() says they are: «حفظ» saves, «إلغاء» leaves without saving.
    void theSaveAndCancelButtonsTakeAClickAtTheirCentres() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        const QString before = f.cfg().config().mosqueName;
        s->activateRow(QStringLiteral("mosqueName"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("مسجد الإيمان"));
        QTest::mouseClick(d, Qt::LeftButton, Qt::NoModifier, d->measured().cancel.center());
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QCOMPARE(f.cfg().config().mosqueName, before);
        s->activateRow(QStringLiteral("mosqueName"));
        d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("مسجد الإيمان"));
        QTest::mouseClick(d, Qt::LeftButton, Qt::NoModifier, d->measured().save.center());
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
        QCOMPARE(f.cfg().config().mosqueName, QStringLiteral("مسجد الإيمان"));
    }

    /// Ruling 795: the toast lies over the buttons of the dialog on some sizes; a click on it hides it and does not press the button under it. The toast is the
    /// topmost child of the window (the click goes to it first) and its press handler takes the click.
    void aClickOnAToastOverAButtonHidesTheToastAndDoesNotPressTheButton() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        const QString before = f.cfg().config().mosqueName;
        s->activateRow(QStringLiteral("mosqueName"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("مسجد الإيمان"));
        shell::ToastSpec t;
        t.key = QStringLiteral("test.over");
        t.kind = shell::ToastSpec::Kind::Error;
        t.title = QStringLiteral("تعذّر الحفظ");
        f.win().toasts()->post(t);
        const QRect save = d->measured().save;
        f.win().toasts()->setGeometry(save);   // the toast lies exactly over «حفظ»
        const QPoint at = save.center();
        QWidget* hit = f.win().childAt(at);
        QCOMPARE(hit, static_cast<QWidget*>(f.win().toasts()));
        QTest::mouseClick(hit, Qt::LeftButton, Qt::NoModifier, hit->mapFrom(&f.win(), at));
        QVERIFY(!f.win().toasts()->isShowing());
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(d));
        QCOMPARE(f.cfg().config().mosqueName, before);
    }

    /// T1 in the dialog (ruling 645): the Latin-letters line replaces the layout line while the text has Latin letters and no Arabic letter, and never blocks.
    /// Before the change: there was no hint.
    void theLatinLettersLineShowsWhileTheTextIsLatinAndNeverBlocksASave() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->activateRow(QStringLiteral("mosqueName"));
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        d->edit()->setText(QStringLiteral("مسجد"));
        QCOMPARE(d->shownHint(), str(Str::TypeHint));
        d->edit()->setText(QStringLiteral("Masjid"));
        QCOMPARE(d->shownHint(), str(Str::TypeHintLatin));
        d->edit()->setText(QStringLiteral("Masjid ١٢"));
        QCOMPARE(d->shownHint(), str(Str::TypeHintLatin));
        d->edit()->setText(QStringLiteral("Masjid مسجد"));
        QCOMPARE(d->shownHint(), str(Str::TypeHint));
        d->edit()->setText(QStringLiteral("Al-Noor Mosque"));
        d->submit();   // a Latin name is legal
        QCOMPARE(f.cfg().config().mosqueName, QStringLiteral("Al-Noor Mosque"));
        QVERIFY(!qobject_cast<TextDialog*>(f.ov().top()));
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

    /// Ruling 824(c) and ruling 861, the real case. Qt writes the keys of an object sorted, so a REAL export is config, custom, exportedAt, favourites, format, formatVersion:
    /// the name of the format lies after the whole config object and almost at the end, so a cut at 30, 60 or 90 % has usually lost it. What stays is the shape: the file opens with
    /// the "config" member and the parse fails at the end of the bytes. A file with a spoiled byte in the middle fails in the middle, and is no cut.
    void aRealExportCutShortIsToldApartFromAFileThatNeverWasOne() {
        SettingsFixture f;
        f.startSettings();
        SettingsModel m(f.env());
        m.unlock();
        QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("مسجد التصدير")).ok());
        QTemporaryDir out;
        const auto r = m.exportConfig(out.path());
        QVERIFY2(r.ok(), "export failed");
        const QByteArray whole = readAll(r.value());
        QVERIFY2(whole.indexOf("\"mithnah.config-export\"") > 1024, "in a real export the format name is past the first kilobyte");
        QTemporaryDir dir;
        auto write = [&dir](const QByteArray& bytes, const QString& name) {
            const QString file = dir.path() + QLatin1Char('/') + name;
            QFile fh(file);
            fh.open(QIODevice::WriteOnly);
            fh.write(bytes);
            return file;
        };
        for (const int percent : {30, 60, 90}) {
            const QByteArray cut = whole.left(whole.size() * percent / 100);
            QVERIFY(QJsonDocument::fromJson(cut).isNull());
            QCOMPARE(m.importConfig(write(cut, QString::number(percent) + QStringLiteral(".json"))).error().code, std::string(codes::kImportCutShort));
        }
        // one byte spoiled well before the end of the whole file: «الملف ليس نسخة احتياطية صالحة», not «ناقصة». The sorted keys put "mosqueName" LATE in the config object, which
        // is nearly the whole file (CI: its offset was past the half), so the spoiled byte is the first member of "config" (it sorts first) and the premise is asserted on the
        // parse error itself: it lies far from the end of the bytes (more than kCutEndSlack), which is what makes a file «not cut».
        QByteArray spoiled = whole;
        const int key = spoiled.indexOf("\"adjustmentsMinutes\"");
        QVERIFY(key > 0 && key < spoiled.size() / 2);
        spoiled[key] = '#';
        QJsonParseError spoiledError;
        QVERIFY(QJsonDocument::fromJson(spoiled, &spoiledError).isNull());
        QVERIFY2(spoiledError.offset < spoiled.size() - 256, "the premise: the parse of a spoiled whole file fails in the middle, not at the end of the bytes");
        QCOMPARE(m.importConfig(write(spoiled, QStringLiteral("spoiled.json"))).error().code, std::string(codes::kImportInvalid));
        // the whole file imports
        QVERIFY(m.importConfig(write(whole, QStringLiteral("whole.json"))).ok());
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
        QCOMPARE(m.importConfig(write("d.json", "[1,2]")).error().code, std::string(codes::kImportInvalid));
        // ruling 824(c): a backup of the app's own that was cut short is told apart from a file that never was one
        QCOMPARE(m.importConfig(write("cut1.json", "{\"format\": \"mithnah.config-backup\", \"config\": {\"mosqueNa")).error().code, std::string(codes::kImportCutShort));
        QCOMPARE(m.importConfig(write("cut2.json", "{\"format\": \"mithnah.config-export\", \"schemaVersion\": 3, \"conf")).error().code, std::string(codes::kImportCutShort));
        QCOMPARE(m.importConfig(write("cut3.json", "{\"format\": \"other.thing\", \"config\": {\"mosqueNa")).error().code, std::string(codes::kImportInvalid));
        // the name is searched in the whole file, not its first kilobyte: a real export writes "format" after the whole config object
        QCOMPARE(m.importConfig(write("cut4.json", QByteArray(2000, ' ') + "{\"format\": \"mithnah.config-backup\", \"conf")).error().code, std::string(codes::kImportCutShort));
        // ruling 861: a cut before the "format" key is told by its shape: it opens with the "config" member (the keys are sorted, config comes first) and stops at its end
        QCOMPARE(m.importConfig(write("cut5.json", "{\"config\": {\"mosqueName\": \"x\", \"loca")).error().code, std::string(codes::kImportCutShort));
        QCOMPARE(m.importConfig(write("cut6.json", "\xEF\xBB\xBF \n{ \"config\" : { \"mosqueName\": \"x\",")).error().code, std::string(codes::kImportCutShort));   // a BOM and spaces do not matter
        // a foreign file cut short, or one whose "config" is not the opening member, never was ours
        QCOMPARE(m.importConfig(write("cut7.json", "{\"a\":[1,2,3")).error().code, std::string(codes::kImportInvalid));
        QCOMPARE(m.importConfig(write("cut8.json", "{\"settings\": {\"config\": 1, \"x\": \"ab")).error().code, std::string(codes::kImportInvalid));
        // a spoiled byte in the middle of a file that is not cut is no cut (the error is not at its end), the name of the format in it or not
        QCOMPARE(m.importConfig(write("spoil.json", "{\"config\": {\"a\": 1, #\"b\": 2}, \"format\": \"mithnah.config-export\", \"formatVersion\": 1, \"custom\": {}, \"exportedAt\": \"2026-01-01\"}")).error().code, std::string(codes::kImportInvalid));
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
            for (const Row& r : m.rows(Tab::Phones))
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
        s->setTab(Tab::Phones);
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

    /// Ruling 858 point 8: the toast after a revoke says what the phone says, with the device's name (taken before the revoke; a telephone number in it keeps its order).
    void revokeToastNamesTheDeviceAsItWasBeforeTheRevoke() {
        SettingsFixture f;
        f.startSettings();
        const QString typed = QStringLiteral("جوال 055 123 4567");
        const QString id = f.secrets().addDevice(typed).value().info.id;
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Phones);
        s->activateRow(QStringLiteral("device:") + id);
        auto* d = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(d);
        d->choose(1);   // yes
        QCOMPARE(f.secrets().devices().size(), 0);
        const shell::ToastSpec* t = f.win().toasts()->current();
        QVERIFY(t);
        QCOMPARE(t->title, str(Str::RevokeDone).arg(text::keepPhoneNumbers(typed)));
        QVERIFY2(t->title.startsWith(QStringLiteral("أُلغي إقران الجوال «")) && t->title.contains(QStringLiteral("\u202d055 123 4567\u202c")), qPrintable(t->title));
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
        s->setTab(Tab::Update);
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
        QVERIFY(rowOf(QStringLiteral("update.install")));
        s->activateRow(QStringLiteral("update.install"));
        QCOMPARE(fake.installs, 1);
        // D12: asked for, what it waits for stands where the button was, and goes with the wait. Before: the button stays and nothing is said.
        for (const UpdateStatus::Wait wait : {UpdateStatus::Wait::CloseSettings, UpdateStatus::Wait::AfterPrayer}) {
            fake.st.wait = wait;
            fake.set(UpdateStatus::Phase::Ready);
            QVERIFY(!rowOf(QStringLiteral("update.install")));
            // ruling 757: the line says when, so the heading does not. On b9141d2: "ready, and installs at a quiet time" above another answer.
            const Row* status = rowOf(QStringLiteral("update.status"));
            QVERIFY(status);
            QCOMPARE(status->hint, QStringLiteral("التحديث %1 جاهز").arg(text::ltrIsolate(QStringLiteral("9.9.9"))));
            const Row* line = rowOf(QStringLiteral("update.wait"));
            QVERIFY(line);
            QCOMPARE(line->hint, str(wait == UpdateStatus::Wait::AfterPrayer ? Str::UpdWaitPrayer : Str::UpdWaitSettings));
            QVERIFY2(line->hint.endsWith(QLatin1Char('.')), qPrintable(line->hint));   // ruling 758; on b9141d2: no full stop
        }
        // R9, ruling 716: the clock, or the switch above, keeps it from going by itself: both lines say so, above a button that still
        // works. Before: "installs in a quiet moment".
        const QString autoOff = QStringLiteral("«%1» %2. اضغط الزر أدناه لتثبيته.").arg(str(Str::UpdAuto), str(Str::Off));
        for (const UpdateStatus::Wait wait : {UpdateStatus::Wait::ClockUnset, UpdateStatus::Wait::ClockLostAtRestart, UpdateStatus::Wait::AutoOff}) {
            fake.st.wait = wait;
            fake.set(UpdateStatus::Phase::Ready);
            const Row* status = rowOf(QStringLiteral("update.status"));   // findRow keeps one row: read each before the next
            QVERIFY(status);
            QCOMPARE(status->hint, str(Str::UpdReadyHeld).arg(text::ltrIsolate(QStringLiteral("9.9.9"))));
            const Row* line = rowOf(QStringLiteral("update.wait"));
            QVERIFY(line);
            QCOMPARE(line->hint, wait == UpdateStatus::Wait::AutoOff ? autoOff : str(wait == UpdateStatus::Wait::ClockUnset ? Str::UpdHeldUnset : Str::UpdHeldLost));
            QVERIFY2(line->hint.endsWith(QLatin1Char('.')), qPrintable(line->hint));   // ruling 758; on b9141d2 only the switch's line has it
            const Row* button = rowOf(QStringLiteral("update.install"));
            QVERIFY(button && button->enabled);
            QCOMPARE(button->label, str(Str::UpdInstallNow));
        }
        // Ruling 725 (855 Q8): a process that cannot install says so, and offers no button. Before: «جاهز، ويُثبَّت في وقت هادئ» and a button that does nothing.
        fake.st.wait = UpdateStatus::Wait::NotHere;
        fake.set(UpdateStatus::Phase::Ready);
        {
            const Row* status = rowOf(QStringLiteral("update.status"));
            QVERIFY(status);
            QCOMPARE(status->hint, str(Str::UpdReadyHeld).arg(text::ltrIsolate(QStringLiteral("9.9.9"))));
            const Row* line = rowOf(QStringLiteral("update.wait"));
            QVERIFY(line);
            QCOMPARE(line->hint, str(Str::UpdHeldNotHere));
            QVERIFY(!rowOf(QStringLiteral("update.install")));
        }
        fake.st.wait = UpdateStatus::Wait::None;
        fake.set(UpdateStatus::Phase::Ready);
        QVERIFY(rowOf(QStringLiteral("update.install")));
        QVERIFY(!rowOf(QStringLiteral("update.wait")));
        QCOMPARE(rowOf(QStringLiteral("update.status"))->hint, str(Str::UpdReady).arg(text::ltrIsolate(QStringLiteral("9.9.9"))));   // guard: nothing below says when
        // D8: while a version that failed here is the last word, neither "up to date" nor "not checked yet". Before: those two.
        fake.st.failedVersion = QStringLiteral("9.9.9");
        for (const UpdateStatus::Phase phase : {UpdateStatus::Phase::Idle, UpdateStatus::Phase::UpToDate}) {
            fake.set(phase);
            const Row* status = rowOf(QStringLiteral("update.status"));
            QVERIFY(status);
            QCOMPARE(status->hint, str(Str::UpdFailedHere).arg(text::ltrIsolate(QStringLiteral("9.9.9"))));
            QVERIFY(rowOf(QStringLiteral("update.action")));
        }
        fake.st.failedVersion.clear();
        fake.set(UpdateStatus::Phase::UpToDate);
        QCOMPARE(rowOf(QStringLiteral("update.status"))->hint, str(Str::UpdUpToDate));
        fake.set(UpdateStatus::Phase::Disabled);
        QVERIFY(!rowOf(QStringLiteral("update.action")));
        QVERIFY(!rowOf(QStringLiteral("update.install")));
    }

    /// UX-D14: no internet while the wall looks for updates by itself is said calmly: it works without, and looks again by itself. A check the person asked for by the
    /// button still answers with the reason, and with the switch off every failure is answered in full. On the old row: «تعذّر فحص التحديث — انقطع الاتصال أثناء التحديث».
    void noInternetWhileTheWallLooksByItselfIsNotShownAsAFault() {
        SettingsFixture f;
        f.startSettings();
        FakeUpdate fake;
        f.hub->setUpdateBackend(&fake);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Update);
        auto statusText = [&](const char* code) {
            fake.st.errorCode = code;
            fake.set(UpdateStatus::Phase::Failed);
            const Row* r = s->model()->findRow(QStringLiteral("update.status"));
            return r ? r->hint : QString();
        };
        QVERIFY(f.cfg().config().updateAuto);
        const QString calm = statusText("update.transport");
        QCOMPARE(calm, str(Str::UpdOffline));
        QVERIFY2(!calm.contains(str(Str::UpdFailed)) && !calm.contains(shell::strings::supportCodeLabel()), qPrintable(calm));
        QVERIFY(calm.contains(QStringLiteral("يعمل")) && calm.contains(QStringLiteral("مرة أخرى")));   // says it works, and that it looks again
        QCOMPARE(text::layoutText(calm, text::uiStyle(30), 2000).stats().missing, 0);
        QVERIFY(s->model()->findRow(QStringLiteral("update.action")));   // the button is still there
        // another reason stays what it was
        QVERIFY(statusText("update.not_a_package").startsWith(str(Str::UpdFailed)));
        // the button: the answer is in full, with the reason
        s->activateRow(QStringLiteral("update.action"));
        fake.set(UpdateStatus::Phase::Checking);
        const QString full = statusText("update.transport");
        QVERIFY2(full.startsWith(str(Str::UpdFailed) + QStringLiteral(" — ") + errors::describe("update.transport").title), qPrintable(full));
        QVERIFY(full.contains(errors::describe("update.transport").hint));
        // the check came back fine: the asking is over, and a later failure of the wall's own look is calm again
        fake.set(UpdateStatus::Phase::UpToDate);
        QVERIFY(s->model()->findRow(QStringLiteral("update.status")));
        QCOMPARE(statusText("update.transport"), str(Str::UpdOffline));
        // with the switch off nobody looks by itself: every failure is the answer to a press
        QVERIFY(f.cfg().update([](config::Config& c) { c.updateAuto = false; }).ok());
        QVERIFY(statusText("update.transport").startsWith(str(Str::UpdFailed)));
    }

    /// UX-D1: a failed update says its reason's title AND hint in the panel (the row had the title alone), then what the toast ends with: the support code and whom to
    /// call (ruling 651), left out under a hint that asks nothing (ruling 753).
    void aFailedUpdateSaysWhatToDoAboutIt() {
        SettingsFixture f;
        f.startSettings();
        FakeUpdate fake;
        f.hub->setUpdateBackend(&fake);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Update);
        fake.set(UpdateStatus::Phase::Idle);
        s->activateRow(QStringLiteral("update.action"));   // a check asked for by the button: its failure is answered in full, whatever the code (UX-D14)
        auto statusText = [&](const char* code) {
            fake.st.errorCode = code;
            fake.set(UpdateStatus::Phase::Failed);
            const Row* r = s->model()->findRow(QStringLiteral("update.status"));
            return r ? r->hint : QString();
        };
        const auto info = [](const char* code) { return errors::describe(std::string(code)); };
        for (const char* code : {"update.transport", "update.io", "update.bad_feed", "update.http_status"}) {   // a thing to do at hand, or nothing to do
            const QString said = statusText(code);
            QVERIFY2(said.startsWith(str(Str::UpdFailed) + QStringLiteral(" — ") + info(code).title), code);
            QVERIFY2(said.contains(info(code).hint), qPrintable(said));
            QVERIFY2(said.contains(shell::strings::supportCodeLabel()), code);
            // the entries that ask nothing carry no «call the installer» line without a contact (ruling 753); the others do
            QCOMPARE(said.contains(shell::strings::supportContactAskInstaller()), !info(code).needsNoAction);
        }
        for (const char* code : {"update.not_a_package", "update.open_failed", "update.unsigned"}) {   // the hint sends to the support
            const QString said = statusText(code);
            QVERIFY2(said.contains(info(code).hint), qPrintable(said));
            QVERIFY2(said.contains(shell::strings::supportCodeLabel()), code);
            QVERIFY2(said.contains(shell::strings::supportContactAskInstaller()), code);
        }
        QCOMPARE(statusText(""), str(Str::UpdFailed));   // no code known: the old sentence, nothing to add
    }

    /// "Install now" takes its own button away, and so does a check: the focus keeps that place, so the line that says what the update waits for stays
    /// on the screen, an Enter pressed again does nothing, and the arrows go on from there. When the button is back it has the focus.
    /// On 97e348e: the focus and the list jump to the first row of the tab.
    void theFocusStaysWhereTheInstallButtonWas() {
        SettingsFixture f;
        f.startSettings();
        FakeUpdate fake;
        f.hub->setUpdateBackend(&fake);
        fake.st.version = QStringLiteral("9.9.9");
        fake.set(UpdateStatus::Phase::Ready);
        f.win().resize(1280, 150);   // the update section is short: only a window this low (the screen unit has a floor of 0.4) has it scroll
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Update);
        const QString button = QStringLiteral("update.install"), line = QStringLiteral("update.wait");
        s->focusRow(button);
        s->grab();   // the list scrolls to the focus as it is painted
        f.key(Qt::Key_Return);
        QCOMPARE(fake.installs, 1);
        fake.st.wait = UpdateStatus::Wait::CloseSettings;
        fake.set(UpdateStatus::Phase::Ready);
        s->grab();
        QVERIFY(s->scrollOffset() > 0);
        QVERIFY(s->rowsViewport().contains(s->rowRect(line)));
        QVERIFY(f.cfg().config().updateAuto);
        for (int i = 0; i < 2; ++i) f.key(Qt::Key_Return);   // ruling 699: the control before it is the switch of the automatic update
        QCOMPARE(fake.installs, 1);
        QVERIFY(f.cfg().config().updateAuto);
        f.key(Qt::Key_Down);   // nothing to press after it
        s->grab();
        QVERIFY(s->rowsViewport().contains(s->rowRect(line)));
        fake.set(UpdateStatus::Phase::Checking);   // the same place while a check runs
        s->grab();
        QVERIFY(s->rowsViewport().contains(s->rowRect(QStringLiteral("update.status"))));
        f.key(Qt::Key_Up);
        QCOMPARE(s->focusedRowId(), QStringLiteral("update.auto"));   // the control before it
        fake.st.wait = UpdateStatus::Wait::None;
        fake.set(UpdateStatus::Phase::Ready);
        f.key(Qt::Key_Down);
        QCOMPARE(s->focusedRowId(), button);
        fake.set(UpdateStatus::Phase::Checking);
        s->grab();
        fake.set(UpdateStatus::Phase::Ready);
        s->grab();
        QCOMPARE(s->focusedRowId(), button);
        f.key(Qt::Key_Return);
        QCOMPARE(fake.installs, 2);
    }
    /// "Check now" finds an update, and "install now" comes: an Enter pressed again, or held, was not meant for that one. Under an unset clock it
    /// would install at once, at any hour of the real day. The arrow down and Enter do.
    /// On b7ee9a6: the second Enter installs.
    void anEnterForCheckNowNeverInstalls_data() {
        QTest::addColumn<int>("wait");
        QTest::newRow("an unset clock") << int(UpdateStatus::Wait::ClockUnset);
        QTest::newRow("a time that a restart loses") << int(UpdateStatus::Wait::ClockLostAtRestart);
        QTest::newRow("a good clock") << int(UpdateStatus::Wait::None);
    }
    void anEnterForCheckNowNeverInstalls() {
        QFETCH(int, wait);
        SettingsFixture f;
        f.startSettings();
        FakeUpdate fake;
        f.hub->setUpdateBackend(&fake);
        fake.st.version = QStringLiteral("9.9.9");
        fake.set(UpdateStatus::Phase::Idle);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Update);
        s->focusRow(QStringLiteral("update.action"));
        s->grab();
        f.key(Qt::Key_Return);
        QCOMPARE(fake.checks, 1);
        fake.set(UpdateStatus::Phase::Checking);
        s->grab();
        f.key(Qt::Key_Return);
        fake.st.wait = UpdateStatus::Wait(wait);
        fake.set(UpdateStatus::Phase::Ready);
        s->grab();
        const QRect button = s->rowRect(QStringLiteral("update.install"));
        QVERIFY(!button.isEmpty() && s->rowsViewport().contains(button));   // seen, though not focused
        for (int i = 0; i < 2; ++i) f.key(Qt::Key_Return);
        QCOMPARE(fake.installs, 0);
        QCOMPARE(fake.checks, 1);
        QVERIFY(f.cfg().config().updateAuto);
        f.key(Qt::Key_Down);
        QCOMPARE(s->focusedRowId(), QStringLiteral("update.install"));
        f.key(Qt::Key_Return);
        QCOMPARE(fake.installs, 1);
    }
    /// Each of the six lines about a waiting update (ruling 725 added the sixth) is read whole, with the status above it and the button where there is one, at every text size
    /// the settings offer and at the three sizes of the order. On 97e348e: the two lines without a button are red (the list jumps to its top).
    void theUpdateLinesFitAtEveryTextSize() {
        for (const QString& textSize : {QStringLiteral("normal"), QStringLiteral("large"), QStringLiteral("x-large")}) {
            SettingsFixture f;
            f.startSettings();
            FakeUpdate fake;
            f.hub->setUpdateBackend(&fake);
            QVERIFY(f.cfg().update([&](config::Config& c) { c.textSize = textSize; }).ok());
            fake.st.version = QStringLiteral("10.20.30");
            for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                f.win().resize(size);
                SettingsOverlay* s = f.openSettings();
                QVERIFY(s);
                QCoreApplication::processEvents();
                QCOMPARE(s->size(), size);
                s->setTab(Tab::Update);
                using W = UpdateStatus::Wait;
                for (const W wait : {W::CloseSettings, W::AfterPrayer, W::ClockUnset, W::ClockLostAtRestart, W::AutoOff, W::NotHere}) {   // NotHere: ruling 725
                    s->focusRow(QStringLiteral("update.install"));
                    fake.st.wait = W::None;
                    fake.set(UpdateStatus::Phase::Ready);
                    s->grab();
                    fake.st.wait = wait;
                    fake.set(UpdateStatus::Phase::Ready);
                    s->grab();
                    const QString what = QStringLiteral("%1 %2 wait %3").arg(textSize).arg(size.width()).arg(int(wait));
                    for (const QString& id : {QStringLiteral("update.status"), QStringLiteral("update.wait")}) {
                        const QRect r = s->rowRect(id);
                        QVERIFY2(!r.isEmpty() && s->rowsViewport().contains(r), qPrintable(what + QLatin1Char(' ') + id));
                    }
                    const QRect button = s->rowRect(QStringLiteral("update.install"));
                    QCOMPARE(button.isEmpty(), wait == W::CloseSettings || wait == W::AfterPrayer || wait == W::NotHere);
                    if (!button.isEmpty()) QVERIFY2(s->rowsViewport().contains(button), qPrintable(what));
                }
                // ruling 712: the longest line, about a version that failed here, takes the lines it needs (the row is as high as its text)
                fake.st.wait = W::None;
                fake.st.failedVersion = QStringLiteral("10.20.30");
                s->focusRow(QStringLiteral("update.action"));
                fake.set(UpdateStatus::Phase::UpToDate);
                s->grab();
                for (const QString& id : {QStringLiteral("update.status"), QStringLiteral("update.action")}) {
                    const QRect r = s->rowRect(id);
                    QVERIFY2(!r.isEmpty() && s->rowsViewport().contains(r), qPrintable(QStringLiteral("%1 %2 failed %3").arg(textSize).arg(size.width()).arg(id)));
                }
                fake.st.failedVersion.clear();
                f.ov().closeTop();
                QTRY_COMPARE(f.ov().count(), 0);
            }
        }
    }

    /// With the focus on the update's button the wheel can still scroll it out of view: a paint that finds the lines as they were leaves the list where the wheel put
    /// it (press «check now», wheel up to the devices: the list does not jump back). When the lines then grow, the list follows them into view.
    void theWheelScrollsTheUpdateButtonAwayAndOnlyChangedLinesBringItBack() {
        SettingsFixture f;
        f.startSettings();
        FakeUpdate fake;
        f.hub->setUpdateBackend(&fake);
        fake.st.version = QStringLiteral("10.20.30");
        fake.st.wait = UpdateStatus::Wait::None;
        fake.set(UpdateStatus::Phase::Ready);
        f.win().resize(1280, 150);   // the update section is short: only a window this low (the screen unit has a floor of 0.4) has it scroll
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        s->setTab(Tab::Update);
        s->focusRow(QStringLiteral("update.install"));
        s->grab();
        QVERIFY2(s->scrollOffset() > 0, "the end of the update section is below the view: this is the case under test");
        QVERIFY(s->rowsViewport().contains(s->rowRect(QStringLiteral("update.install"))));
        QWheelEvent wheel(QPointF(20, 200), QPointF(20, 200), QPoint(), QPoint(0, 4000), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(s, &wheel);   // up, to the top of the list
        const int wheeled = s->scrollOffset();
        QCOMPARE(wheeled, 0);
        s->grab();
        QCOMPARE(s->scrollOffset(), wheeled);   // the paint did not pull it back
        s->grab();
        QCOMPARE(s->scrollOffset(), wheeled);
        QCOMPARE(s->focusedRowId(), QStringLiteral("update.install"));
        QVERIFY(!s->rowsViewport().contains(s->rowRect(QStringLiteral("update.install"))));
        // the update now waits for something: its line takes the button's place and the list follows it
        fake.st.wait = UpdateStatus::Wait::CloseSettings;
        fake.set(UpdateStatus::Phase::Ready);
        s->grab();
        QVERIFY(s->scrollOffset() > 0);
        for (const QString& id : {QStringLiteral("update.status"), QStringLiteral("update.wait")}) {
            const QRect r = s->rowRect(id);
            QVERIFY2(!r.isEmpty() && s->rowsViewport().contains(r), qPrintable(id));
        }
    }

    /// 1.0.4 row 39: the wheel can take «تثبيت التحديث الآن» out of view while it keeps the focus. An Enter then brings the button into view and installs nothing
    /// (an install blanks the wall for about a minute, and it must not start from a key press on a control the person cannot see); the next Enter installs.
    /// Mirrors enterOnAConfirmingButtonOutOfViewOnlyScrollsToIt. On d27ff87: the first Enter installs (installs == 1).
    void enterOnTheInstallButtonOutOfViewOnlyScrollsToIt() {
        SettingsFixture f;
        f.startSettings();
        FakeUpdate fake;
        f.hub->setUpdateBackend(&fake);
        fake.st.version = QStringLiteral("10.20.30");
        fake.st.wait = UpdateStatus::Wait::None;
        fake.set(UpdateStatus::Phase::Ready);
        f.win().resize(1280, 150);   // the update section is short: only a window this low (the screen unit has a floor of 0.4) has it scroll
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        s->setTab(Tab::Update);
        const QString button = QStringLiteral("update.install");
        s->focusRow(button);
        s->grab();
        QVERIFY2(s->scrollOffset() > 0, "the end of the update section is below the view: this is the case under test");
        QVERIFY(s->rowsViewport().contains(s->rowRect(button)));
        QWheelEvent wheel(QPointF(20, 200), QPointF(20, 200), QPoint(), QPoint(0, 4000), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(s, &wheel);   // up, to the top of the list: the button keeps the focus and is away
        s->grab();
        QCOMPARE(s->scrollOffset(), 0);
        QCOMPARE(s->focusedRowId(), button);
        QVERIFY2(!s->rowsViewport().contains(s->rowRect(button)), "the button is out of view: this is the case under test");
        f.key(Qt::Key_Return);
        QCOMPARE(fake.installs, 0);   // the first Enter only shows the button
        s->grab();
        QVERIFY(s->scrollOffset() > 0);
        QVERIFY(s->rowsViewport().contains(s->rowRect(button)));
        QCOMPARE(s->focusedRowId(), button);
        f.key(Qt::Key_Return);
        QCOMPARE(fake.installs, 1);   // the second one, with the button in view, installs
    }

    /// Ruling 855 Q7, a guard: only the install button looks before it acts. An Enter on «افحص الآن» out of view still checks at once (a check blanks nothing).
    void enterOnCheckNowOutOfViewStillChecks() {
        SettingsFixture f;
        f.startSettings();
        FakeUpdate fake;
        f.hub->setUpdateBackend(&fake);
        fake.set(UpdateStatus::Phase::Idle);
        f.win().resize(1280, 150);   // the update section is short: only a window this low (the screen unit has a floor of 0.4) has it scroll
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        s->setTab(Tab::Update);
        const QString button = QStringLiteral("update.action");
        s->focusRow(button);
        s->grab();
        QWheelEvent wheel(QPointF(20, 200), QPointF(20, 200), QPoint(), QPoint(0, 4000), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(s, &wheel);   // up, to the top of the list: the button keeps the focus and is away
        s->grab();
        QCOMPARE(s->focusedRowId(), button);
        QVERIFY2(!s->rowsViewport().contains(s->rowRect(button)), "the button is out of view: this is the case under test");
        f.key(Qt::Key_Return);
        QCOMPARE(fake.checks, 1);
    }

    /// 1.0.4 row 38 (the direction is the code's, ruling 855 Q6): a row that appears ABOVE the update's lines moves them down the list without changing them,
    /// so the paint must not take it for those lines growing and must not pull the list back to them. Here the row of the version comes in above the status
    /// line, with the wheel at the top.
    /// The update's own lines changing (the wait line that takes the button's place) still bring the list back, as in the test before.
    /// On d27ff87: the list jumps to the update panel when the row appears.
    void aRowAddedAboveTheUpdatePanelDoesNotPullTheList() {
        SettingsFixture f;
        f.startSettings();
        FakeUpdate fake;
        f.hub->setUpdateBackend(&fake);
        fake.st.version = QStringLiteral("10.20.30");
        fake.st.wait = UpdateStatus::Wait::None;
        f.hub->services.appVersion.clear();   // no version yet: its row comes later
        fake.set(UpdateStatus::Phase::Ready);
        f.win().resize(1280, 150);   // the update section is short: only a window this low (the screen unit has a floor of 0.4) has it scroll
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        s->setTab(Tab::Update);
        s->focusRow(QStringLiteral("update.install"));
        s->grab();
        QVERIFY2(s->scrollOffset() > 0, "the end of the update section is below the view: this is the case under test");
        QWheelEvent wheel(QPointF(20, 200), QPointF(20, 200), QPoint(), QPoint(0, 4000), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(s, &wheel);   // up, to the top of the list
        s->grab();
        QCOMPARE(s->scrollOffset(), 0);
        QVERIFY(!s->rowsViewport().contains(s->rowRect(QStringLiteral("update.install"))));
        QVERIFY(s->rowRect(QStringLiteral("update.version")).isEmpty());
        fake.st.currentVersion = QStringLiteral("1.0.9");
        fake.set(UpdateStatus::Phase::Ready);   // the version is known now: a real row comes in above the update's lines
        QVERIFY2(!s->rowRect(QStringLiteral("update.version")).isEmpty(), "a row came in above the update's lines: this is the case under test");
        s->grab();
        QCOMPARE(s->scrollOffset(), 0);   // not pulled back
        s->grab();
        QCOMPARE(s->scrollOffset(), 0);
        QCOMPARE(s->focusedRowId(), QStringLiteral("update.install"));
        // the update now waits for something: its line takes the button's place and the list still follows it
        fake.st.wait = UpdateStatus::Wait::CloseSettings;
        fake.set(UpdateStatus::Phase::Ready);
        s->grab();
        QVERIFY(s->scrollOffset() > 0);
        for (const QString& id : {QStringLiteral("update.status"), QStringLiteral("update.wait")}) {
            const QRect r = s->rowRect(id);
            QVERIFY2(!r.isEmpty() && s->rowsViewport().contains(r), qPrintable(id));
        }
    }

    /// Ruling 712: in the right-to-left line the version is read from left to right, digits and dots in their order. A guard.
    void theFailedVersionKeepsItsOrder() {
        const QString version = QStringLiteral("10.20.34");
        const QString line = str(Str::UpdFailedHere).arg(text::ltrIsolate(version));
        const int at = line.indexOf(version);
        QVERIFY(at > 0);
        QTextLayout layout(line, text::makeFont(text::uiStyle(40)));
        QTextOption option;
        option.setTextDirection(Qt::RightToLeft);
        layout.setTextOption(option);
        layout.beginLayout();
        QTextLine drawn = layout.createLine();
        drawn.setLineWidth(4000);
        layout.endLayout();
        QCOMPARE(drawn.textLength(), line.size());   // all on one line
        for (int i = 1; i < version.size(); ++i) QVERIFY2(drawn.cursorToX(at + i) > drawn.cursorToX(at + i - 1), qPrintable(QString::number(i)));
    }

    // ---- time confirmation ---------------------------------------------------------------------------------------------------------------

    /// Rulings 581, 585 (the sweep): the digits of a stamp run left to right, as laid out by the product's own text layout. One time format (finding 20): a
    /// time is written by the wall's clock format, after its date in words (to the date's left, as the line is read), and alone where the date says nothing.
    void aTimeIsWrittenInTheWallsFormatAfterItsDate() {
        const common::CivilDateTime t{{2026, 12, 20}, 15, 10, 0};
        QCOMPARE(clockStamp(t, QStringLiteral("12"), true), QStringLiteral("الأحد ٢٠ ديسمبر ٢٠٢٦، \u2066٣:١٠\u2069 م"));
        QCOMPARE(clockStamp(t, QStringLiteral("24"), true), QStringLiteral("الأحد ٢٠ ديسمبر ٢٠٢٦، \u2066١٥:١٠\u2069"));
        QCOMPARE(clockStamp(t, QStringLiteral("12"), false), QStringLiteral("\u2066٣:١٠\u2069 م"));
        const QString shown = QStringLiteral("الوقت المقترح: ") + clockStamp(t, QStringLiteral("24"), true);
        const QString why = testutil::visualOrderProblem(shown, {QStringLiteral("١٥:١٠")});
        QVERIFY2(why.isEmpty(), qPrintable(why));
        QCOMPARE(wallStamp(t), QStringLiteral("\u2066٢٠٢٦/١٢/٢٠\u2069"));
        const QString lastSeen = QStringLiteral("آخر اتصال: ") + wallStamp(t);
        const QString why2 = testutil::visualOrderProblem(lastSeen, {QStringLiteral("٢٠٢٦/١٢/٢٠")});
        QVERIFY2(why2.isEmpty(), qPrintable(why2));
    }

    /// Rulings 629, 630: what shownValue() and shownName() return. Every typed text (the Text rows, and the imam's name, a Choice row) keeps the
    /// typed order of a telephone number; the support contact goes through the contact helper (digits in the wall's script); any other row is
    /// unchanged. This tests the two functions only, NOT that the row paint, the two lists and the removal question call them: those call sites
    /// are held by theImamListsAndTheRemovalQuestionShowTheKeptForm (through the overlay) and by the cropped row goldens settings-row-*-number (the paint).
    void theTwoLineRowsKeepATelephoneNumberInItsTypedOrder() {
        const QString typed = QStringLiteral("للتواصل 055 123 4567");
        const QString kept = QStringLiteral("للتواصل \u202d055 123 4567\u202c");
        for (const QString& id : {QStringLiteral("mosqueName"), QStringLiteral("announcementText"), QStringLiteral("location.name")}) {
            Row r;
            r.id = id;
            r.kind = RowKind::Text;
            r.value = typed;
            QCOMPARE(SettingsOverlay::shownValue(r), kept);
            const QString why = testutil::visualOrderProblem(SettingsOverlay::shownValue(r), {QStringLiteral("055"), QStringLiteral("123"), QStringLiteral("4567")});
            QVERIFY2(why.isEmpty(), qPrintable(id + QStringLiteral(": ") + why));
        }
        Row imam;   // the imam is picked from a list: a Choice row, and its list shows the same name
        imam.id = QStringLiteral("imamName");
        imam.kind = RowKind::Choice;
        imam.value = typed;
        QCOMPARE(SettingsOverlay::shownValue(imam), kept);
        QCOMPARE(SettingsOverlay::shownName(typed), kept);
        Row contact;
        contact.id = QStringLiteral("supportContact");
        contact.kind = RowKind::Text;
        contact.value = QStringLiteral("أبو أحمد 055 123 4567");
        QCOMPARE(SettingsOverlay::shownValue(contact), QStringLiteral("أبو أحمد \u202d٠٥٥ ١٢٣ ٤٥٦٧\u202c"));
        const QString why = testutil::visualOrderProblem(SettingsOverlay::shownValue(contact), {QStringLiteral("٠٥٥"), QStringLiteral("١٢٣"), QStringLiteral("٤٥٦٧")});
        QVERIFY2(why.isEmpty(), qPrintable(why));
        Row other;
        other.id = QStringLiteral("method");
        other.kind = RowKind::Choice;
        other.value = typed;
        QCOMPARE(SettingsOverlay::shownValue(other), typed);   // not typed text: unchanged
    }

    /// Review round 2: the call sites of shownName(), opened through the overlay. The imam row's choice list, the imam list and the removal
    /// question show the kept form of a telephone number in the name (config text never holds the controls, so the kept form can only come from
    /// the helper); the removal still removes the name as typed. Red if any of the three calls is reverted.
    void theImamListsAndTheRemovalQuestionShowTheKeptForm() {
        SettingsFixture f;
        f.startSettings();
        const QString typed = QStringLiteral("الشيخ 055 123 4567");
        const QString kept = QStringLiteral("الشيخ \u202d055 123 4567\u202c");
        QVERIFY(f.cfg().update([&](config::Config& c) {
                    c.imamList = QStringList{typed};
                    c.imamName = typed;
                }).ok());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        s->activateRow(QStringLiteral("imamName"));   // the choice list of the imam row: «بلا إمام», then the names
        auto* choice = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(choice);
        QCOMPARE(choice->items().size(), 2);
        QCOMPARE(choice->items().at(1).label, kept);
        f.key(Qt::Key_Escape);
        QVERIFY(!qobject_cast<ListDialog*>(f.ov().top()));
        s->activateRow(QStringLiteral("imam.list"));   // the imam list: «إضافة», then the names
        auto* list = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(list);
        QCOMPARE(list->items().size(), 2);
        QCOMPARE(list->items().at(1).label, kept);
        list->choose(1);   // the removal question for that name
        auto* question = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(question && question != list);
        QVERIFY2(question->footer().contains(kept), qPrintable(question->footer()));
        QVERIFY2(!question->footer().contains(typed), qPrintable(question->footer()));
        question->choose(1);   // «نعم»: the name as typed is the one removed
        QVERIFY(f.cfg().config().imamList.isEmpty());
    }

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
        QVERIFY2(!p->applyFocused(), "opens on «لا»");
        f.key(Qt::Key_Left);   // a deliberate move onto «نعم», then the answer
        QVERIFY(p->applyFocused());
        QCOMPARE(fake.confirmed, 0);
        f.key(Qt::Key_Return);
        QCOMPARE(fake.confirmed, 7);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
    }

    /// Ruling 166 (like 151): a stray Enter or Space on a freshly opened panel never changes the clock; it answers «لا».
    void timeConfirmEnterOrSpaceOnAFreshPanelNeverApplies() {
        for (const int key : {int(Qt::Key_Return), int(Qt::Key_Enter), int(Qt::Key_Space)}) {
            SettingsFixture f;
            f.startSettings();
            FakeTime fake;
            f.hub->setTimeProposalBackend(&fake);
            TimeProposalInfo info;
            info.id = 9;
            fake.set(info);
            auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
            QVERIFY(p);
            QVERIFY(!p->applyFocused());
            f.key(key);
            QCOMPARE(fake.confirmed, 0);
            QCOMPARE(fake.declined, 9);
            QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        }
    }

    void timeConfirmMovingThereAndBackLeavesTheSafeAnswerFocused() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 11;
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        f.key(Qt::Key_Right);
        QVERIFY(p->applyFocused());
        f.key(Qt::Key_Tab);
        QVERIFY(!p->applyFocused());
        f.key(Qt::Key_Space);
        QCOMPARE(fake.confirmed, 0);
        QCOMPARE(fake.declined, 11);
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

    // ---- M-G5 Phase 3, C: the panel of a phone's proposal (D15) and the question of a phone that only agrees (R-b, ruling 545) -------------------------

    // Red before: the panel had no difference line (the texts struct and the strings did not exist).
    void thePanelSaysHowFarTheWallIsFromThePhoneInBothDirections() {
        struct Case { std::int64_t offsetMs; Str which; QString length; };
        const QVector<Case> cases = {
            {190 * 60000LL, Str::TimeDiffBehind, QStringLiteral("٣ ساعات و ١٠ دقائق")},    // the phone is ahead: the wall is behind
            {-125 * 60000LL, Str::TimeDiffAhead, QStringLiteral("ساعتين و ٥ دقائق")},        // the phone is behind: the wall is ahead (the dual after «بمقدار» is genitive)
            {5 * 60000LL, Str::TimeDiffBehind, QStringLiteral("٥ دقائق")},
            {120 * 60000LL, Str::TimeDiffBehind, QStringLiteral("ساعتين")},
            {(26 * 60 + 5) * 60000LL, Str::TimeDiffBehind, QStringLiteral("يوم وساعتين")},
            {24 * 60 * 60000LL, Str::TimeDiffBehind, QStringLiteral("يوم")},                  // exactly a day apart
            {-24 * 60 * 60000LL, Str::TimeDiffAhead, QStringLiteral("يوم")},
        };
        for (const Case& c : cases) {
            SettingsFixture f;
            f.startSettings();
            FakeTime fake;
            f.hub->setTimeProposalBackend(&fake);
            TimeProposalInfo info;
            info.id = 5;
            info.expiresInMs = 60000;
            // the line comes from the two times the panel shows (the phone's minus the wall's), not from the offset at arrival: a stale offset says nothing
            const common::CivilDateTime current{{2025, 10, 9}, 12, 0, 0};
            info.currentWall = current;
            info.proposedWall = common::utcFieldsFromUtcMs(common::plusMs(common::utcMsFromUtcFields(current), c.offsetMs));
            info.offsetMs = 12345;   // deliberately wrong
            fake.set(info);
            auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
            QVERIFY(p);
            QCOMPARE(p->texts().difference, str(c.which).arg(c.length));
        }
    }

    void thePanelWithNoDifferenceSaysNothingAboutOne() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 5;
        info.expiresInMs = 60000;
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p->texts().difference.isEmpty());
    }

    void theDifferenceFollowsTheTimesTheyRunOnWhileThePanelIsOpen() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 5;
        info.expiresInMs = 60000;
        info.currentWall = common::CivilDateTime{{2025, 10, 9}, 12, 0, 0};
        info.proposedWall = common::CivilDateTime{{2025, 10, 9}, 12, 10, 0};
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        QCOMPARE(p->texts().difference, str(Str::TimeDiffBehind).arg(QStringLiteral("١٠ دقائق")));
        fake.info->currentWall = common::CivilDateTime{{2025, 10, 9}, 12, 8, 0};   // Windows was set meanwhile: the real distance is two minutes now
        p->refresh();
        QCOMPARE(p->texts().difference, str(Str::TimeDiffBehind).arg(QStringLiteral("دقيقتين")));
        fake.info->currentWall = fake.info->proposedWall;
        p->refresh();
        QVERIFY(p->texts().difference.isEmpty());
    }

    // N6: the two times are read a few milliseconds apart, so near a half minute the difference jumped between two lengths from one second to the next.
    void theDifferenceLineStaysStillAgainstAOneSecondJitterAndFollowsARealMove() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 5;
        info.expiresInMs = 60000;
        info.currentWall = common::CivilDateTime{{2025, 10, 9}, 12, 0, 0};
        info.proposedWall = common::CivilDateTime{{2025, 10, 9}, 12, 10, 29};
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        const QString shown = p->texts().difference;
        QCOMPARE(shown, str(Str::TimeDiffBehind).arg(QStringLiteral("١٠ دقائق")));
        for (const int second : {30, 31, 29, 30}) {   // each one second on the other side of the half minute
            fake.info->proposedWall.second = second;
            p->refresh();
            QCOMPARE(p->texts().difference, shown);
        }
        fake.info->proposedWall = common::CivilDateTime{{2025, 10, 9}, 12, 20, 0};   // a real move
        p->refresh();
        QCOMPARE(p->texts().difference, str(Str::TimeDiffBehind).arg(QStringLiteral("٢٠ دقيقة")));
    }

    void aLengthOfTimeIsSaidInArabicCounting() {
        // after «بمقدار» and «بعد» the dual is genitive; from 100 on the last two digits choose the noun
        QCOMPARE(countedUnit(Unit::Day, 2), QStringLiteral("يومين"));
        QCOMPARE(countedUnit(Unit::Hour, 2), QStringLiteral("ساعتين"));
        QCOMPARE(countedUnit(Unit::Second, 2), QStringLiteral("ثانيتين"));
        QCOMPARE(countedUnit(Unit::Day, 100), QStringLiteral("١٠٠ يوم"));
        QCOMPARE(countedUnit(Unit::Day, 101), QStringLiteral("١٠١ يوم"));
        QCOMPARE(countedUnit(Unit::Day, 102), QStringLiteral("١٠٢ يوم"));
        QCOMPARE(countedUnit(Unit::Day, 103), QStringLiteral("١٠٣ أيام"));
        QCOMPARE(countedUnit(Unit::Day, 110), QStringLiteral("١١٠ أيام"));
        QCOMPARE(countedUnit(Unit::Day, 111), QStringLiteral("١١١ يوماً"));
        QCOMPARE(countedUnit(Unit::Day, 200), QStringLiteral("٢٠٠ يوم"));
        QCOMPARE(countedUnit(Unit::Day, 20), QStringLiteral("٢٠ يوماً"));
        QCOMPARE(countedUnit(Unit::Minute, 1), QStringLiteral("دقيقة"));
        QCOMPARE(countedUnit(Unit::Minute, 2), QStringLiteral("دقيقتين"));
        QCOMPARE(countedUnit(Unit::Minute, 3), QStringLiteral("٣ دقائق"));
        QCOMPARE(countedUnit(Unit::Minute, 10), QStringLiteral("١٠ دقائق"));
        QCOMPARE(countedUnit(Unit::Minute, 11), QStringLiteral("١١ دقيقة"));
        QCOMPARE(countedUnit(Unit::Second, 45), QStringLiteral("٤٥ ثانية"));
        QCOMPARE(countedUnit(Unit::Second, 7), QStringLiteral("٧ ثوانٍ"));
        QCOMPARE(countedUnit(Unit::Day, 3), QStringLiteral("٣ أيام"));
        QCOMPARE(durationText(60 * 60000LL), QStringLiteral("ساعة"));
        QCOMPARE(durationText(61 * 60000LL), QStringLiteral("ساعة ودقيقة"));
        QCOMPARE(durationText(30000), QStringLiteral("دقيقة"));          // never "0 minutes"
        QCOMPARE(durationText(3 * 1440 * 60000LL + 59 * 60000LL), QStringLiteral("٣ أيام"));   // days drop the minutes
    }

    /// Finding 20: the panel wrote «١٥:١٠» on a wall that says «٣:١٠ م». It writes a time as the wall does, with the date only where the two days differ
    /// or where the question is about the time shown alone.
    void thePanelWritesTheTimesAsTheWallDoes() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 6;
        info.expiresInMs = 45000;
        info.currentWall = common::CivilDateTime{{2025, 10, 9}, 15, 0, 0};
        info.proposedWall = common::CivilDateTime{{2025, 10, 9}, 15, 10, 0};
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        const QString format = f.cfg().config().clockFormat;
        const auto now = [&](bool dated) { return str(Str::TimeNow) + QStringLiteral(": ") + clockStamp(fake.info->currentWall, format, dated); };
        const auto proposed = [&](bool dated) { return str(Str::TimeProposed) + QStringLiteral(": ") + clockStamp(fake.info->proposedWall, format, dated); };
        QCOMPARE(p->texts().now, now(false));
        QCOMPARE(p->texts().proposed, proposed(false));
        fake.info->proposedWall.date.d = 10;
        p->refresh();
        QCOMPARE(p->texts().now, now(true));
        QCOMPARE(p->texts().proposed, proposed(true));
    }

    // Red before: the panel read the proposal once, when the backend said `changed`: the seconds could not count down and the times stood still (F10).
    void thePanelCountsTheSecondsLeftDownFromWhatTheBackendSays() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 5;
        info.offsetMs = 300000;
        info.expiresInMs = 45000;
        info.currentWall = common::CivilDateTime{{2025, 10, 9}, 12, 0, 0};
        info.proposedWall = common::CivilDateTime{{2025, 10, 9}, 12, 5, 0};
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        QCOMPARE(p->texts().left, str(Str::TimeLeft).arg(QStringLiteral("٤٥ ثانية")));
        const QString nowBefore = p->texts().now, proposedBefore = p->texts().proposed;
        fake.info->expiresInMs = 44100;                                                       // 44.1 s left: the 45th second is still running
        fake.info->currentWall = common::CivilDateTime{{2025, 10, 9}, 12, 0, 1};
        fake.info->proposedWall = common::CivilDateTime{{2025, 10, 9}, 12, 5, 1};
        p->refresh();                                                                         // what the one-second timer calls
        QCOMPARE(p->texts().left, str(Str::TimeLeft).arg(QStringLiteral("٤٥ ثانية")));
        QCOMPARE(p->texts().now, nowBefore);                                                  // the same minute: the stamp has no seconds
        fake.info->expiresInMs = 2000;
        fake.info->currentWall = common::CivilDateTime{{2025, 10, 9}, 12, 1, 0};
        fake.info->proposedWall = common::CivilDateTime{{2025, 10, 9}, 12, 6, 0};
        p->refresh();
        QCOMPARE(p->texts().left, str(Str::TimeLeft).arg(QStringLiteral("ثانيتين")));
        QVERIFY2(p->texts().now != nowBefore && p->texts().proposed != proposedBefore, "the times run on while the panel is open");
        fake.info->expiresInMs = 0;
        p->refresh();
        QCOMPARE(p->texts().left, str(Str::TimeLeftNow));
    }

    void thePanelTicksOnItsOwnOnceASecondWhileItIsOpen() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 5;
        info.expiresInMs = 45000;
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        fake.info->expiresInMs = 30000;                      // the backend moved on; nobody signalled `changed`
        QTRY_COMPARE_WITH_TIMEOUT(p->texts().left, str(Str::TimeLeft).arg(QStringLiteral("٣٠ ثانية")), 3000);
    }

    /// UX-D15: a proposal that lapses while the panel is open closes it WITH a word: the toast says that the time ran out and that nothing changed, and when to send it
    /// again (the quiet wait the core applies, the same as the question of a phone that only agrees). A proposal that vanished with time to spare says that it is no longer
    /// there. On the old code: the panel closed and nothing was said.
    void aProposalThatLapsesWhileThePanelIsOpenSaysSo() {
        for (const bool expired : {true, false}) {
            for (const bool ackOnly : {false, true}) {
                SettingsFixture f;
                f.startSettings();
                FakeTime fake;
                f.hub->setTimeProposalBackend(&fake);
                TimeProposalInfo info;
                info.id = 5;
                info.ackOnly = ackOnly;
                info.expiresInMs = expired ? 1000 : 40000;
                fake.set(info);
                auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
                QVERIFY(p);
                QVERIFY(!f.win().toasts()->isShowing());
                fake.info.reset();   // gone on the server: no signal reached the panel
                p->refresh();
                QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
                const shell::ToastSpec* t = f.win().toasts()->current();
                const QString what = QStringLiteral("expired=%1 ackOnly=%2").arg(expired).arg(ackOnly);
                QVERIFY2(t, qPrintable(what));
                QCOMPARE(t->key, QStringLiteral("time.proposal_expired"));
                if (!expired) {
                    QCOMPARE(t->title, str(Str::TimeProposalGone));
                } else {
                    QVERIFY2(t->title.contains(QStringLiteral("بعد ")), qPrintable(t->title));   // when to send it again
                    QVERIFY2(ackOnly ? t->title.startsWith(str(Str::TimeAckExpired).section(QLatin1Char('.'), 0, 0)) : t->title.contains(str(Str::TimeProposalLapsed).section(QChar(0x060C), 0, 0)),
                             qPrintable(t->title));
                }
                QVERIFY2(!t->title.contains(QStringLiteral("الهاتف")) && !t->title.contains(QStringLiteral("%1")), qPrintable(t->title));
            }
        }
        // an answer of the wall's own is not «lapsed»: declining closes the panel and says nothing more
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 6;
        info.expiresInMs = 1000;
        fake.set(info);
        QPointer<TimeConfirmPanel> p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        p->decline();
        fake.info.reset();   // the backend has no proposal any more, as after a real decline
        if (p) p->refresh();   // a tick between the decline and the panel's going: it must not call the declined question «lapsed»
        QVERIFY(!f.win().toasts()->isShowing());
    }

    void aTickThatFindsTheProposalGoneClosesThePanelWithoutDeclining() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 5;
        info.expiresInMs = 1000;
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        fake.info.reset();   // it expired on the server: no signal reached the panel
        p->refresh();
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QCOMPARE(fake.declined, 0);
    }

    // Red before: TimeProposalInfo had no ackOnly, so the panel could not tell a phone that agrees from one that proposes: it asked «ضبط الوقت».
    void aPhoneThatOnlyAgreesIsAskedAboutAsAQuestionAndProposesNoTime() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 8;
        info.deviceName = QStringLiteral("هاتف");
        info.ackOnly = true;
        info.offsetMs = 40000;       // 40 seconds apart: under the 2 minutes the core treats as agreement
        info.expiresInMs = 50000;
        info.currentWall = common::CivilDateTime{{2025, 10, 9}, 12, 0, 0};
        info.proposedWall = common::CivilDateTime{{2025, 10, 9}, 12, 0, 40};
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        QVERIFY(p->ackOnly());
        const TimeConfirmPanel::Texts t = p->texts();
        QCOMPARE(t.title, str(Str::TimeAckTitle));
        QCOMPARE(t.body, str(Str::TimeAckText).arg(QStringLiteral("هاتف")));
        QVERIFY2(t.proposed.isEmpty() && t.difference.isEmpty(), "nothing is proposed to set, so no second time and no difference");
        QVERIFY(!t.now.isEmpty() && !t.left.isEmpty());
        QVERIFY(!t.body.contains(str(Str::TimeProposed)) && t.title != str(Str::TimeTitle));
        QVERIFY2(!p->applyFocused(), "it opens on «لا» all the same (ruling 166)");
        f.key(Qt::Key_Return);
        QCOMPARE(fake.confirmed, 0);
        QCOMPARE(fake.declined, 8);
    }

    void theAckOnlyPanelsSentenceIsInTheGlossarysWords() {
        const QString body = str(Str::TimeAckText) + str(Str::TimeAckTitle) + str(Str::TimeAckApply) + str(Str::TimeAckApplied) + str(Str::TimeAckExpired);
        for (const QString& retired : {QStringLiteral("اعتماد"), QStringLiteral("يعتمد"), QStringLiteral("أتعتمد"), QStringLiteral("اعتمد")})
            QVERIFY2(!body.contains(retired), qPrintable(retired));   // G16
        QVERIFY(str(Str::TimeAckText).endsWith(QLatin1Char('?')) || str(Str::TimeAckText).endsWith(QChar(0x061F)));
    }

    void anAcknowledgedProposalSaysTheTimeIsConfirmed() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 8;
        info.ackOnly = true;
        info.expiresInMs = 50000;
        fake.set(info);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Return);
        QCOMPARE(f.win().toasts()->current()->title, str(Str::TimeAckApplied));
    }

    // Ruling 692: after a lapsed question the sentence states the wait core really applies, from its constants: 1 minute when the time was not trusted at the
    // decline, 10 minutes when it was. A question that is only asked under a doubt reaches the sentence in both states (Windows may have been set meanwhile).
    void aLapsedAckQuestionSaysTheWaitCoreAppliesInEachState() {
        struct Case { const char* name; bool doubt; std::int64_t waitMs; QString words; };
        const QVector<Case> cases = {
            {"not trusted", true, time::TimeSource::kDeclineQuietUntrustedMs, QStringLiteral("دقيقة")},
            {"trusted", false, time::TimeSource::kDeclineQuietMs, QStringLiteral("عشر دقائق")},
        };
        for (const Case& c : cases) {
            SettingsFixture f;
            f.startSettings();
            time::MemoryTimeStore store;
            if (c.doubt) store.setLastSeen(common::plusMs(f.clock.read().utc, 3 * common::kMsPerHour));   // the clock is behind what was last seen: a doubt
            time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
            f.rt->host().setTimeSource(&ts);
            QCOMPARE(time::trustOf(ts.read().warnings) == time::TimeTrust::Trusted, !c.doubt);
            FakeTime fake;
            f.hub->setTimeProposalBackend(&fake);
            fake.confirmResult = common::Status::failure("time.proposal_expired", "the time shown has changed since the phone agreed with it");
            TimeProposalInfo info;
            info.id = 8;
            info.ackOnly = true;
            info.expiresInMs = 50000;
            fake.set(info);
            f.key(Qt::Key_Left);
            f.key(Qt::Key_Return);
            const shell::ToastSpec* t = f.win().toasts()->current();
            QVERIFY2(t, c.name);
            QCOMPARE(t->title, str(Str::TimeAckExpired).arg(c.words));
            QVERIFY2(t->title.endsWith(QStringLiteral("بعد ") + c.words + QLatin1Char('.')), c.name);
            QVERIFY2(!t->title.contains(QStringLiteral("اقتراح تصحيح")), "2003 names a correction that was never proposed");
            QCOMPARE(c.waitMs, c.doubt ? std::int64_t(60000) : std::int64_t(600000));   // the constants are what they were when this sentence was written
        }
    }

    // I3: a second proposal replaces the first on the server; the panel takes it over (on «لا») and stays open, so the new proposal is seen.
    void aSecondProposalIsTakenOverByTheOpenPanelOnTheSafeAnswer() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 3;
        info.deviceName = QStringLiteral("أول");
        info.expiresInMs = 50000;
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        f.key(Qt::Key_Left);
        QVERIFY(p->applyFocused());
        info.id = 4;
        info.deviceName = QStringLiteral("ثانٍ");
        fake.set(info);
        QVERIFY2(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)), "the panel stays for the new proposal");
        QCOMPARE(qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)))->proposalId(), std::uint64_t(4));
        QVERIFY(p->texts().body.contains(QStringLiteral("ثانٍ")));
        QVERIFY2(!p->applyFocused(), "back on «لا» for the new question");
        f.key(Qt::Key_Return);
        QCOMPARE(fake.confirmed, 0);
        QCOMPARE(fake.declined, 4);
    }

    // The click guard (the app's rule, as in the USB and place cards): «نعم» is ignored for a second from the opening and from each replacement, mouse and keys
    // alike; after a replacement «لا» is ignored too, so an answer meant for the old proposal never lands on the new one unseen. Esc always works.
    // The panel's guard runs on the fixture's clock (`guardNowMs`), moved by hand here, never by sleeping.
    void anAnswerAtOnceAfterTheOpeningIsNotAnAnswer() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 3;
        info.expiresInMs = 50000;
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        f.guardNowMs += TimeConfirmPanel::kClickGuardMs - 1;
        QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->applyButtonRect().center());
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Return);
        QCOMPARE(fake.confirmed, 0);
        QVERIFY2(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)), "ignored, not closed");
        f.guardNowMs += TimeConfirmPanel::kClickGuardMs - 1;   // a refused «نعم» starts the guard again (ruling 890)
        QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->applyButtonRect().center());
        QCOMPARE(fake.confirmed, 0);
        f.guardNowMs += TimeConfirmPanel::kClickGuardMs;   // a whole second without a press
        QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->applyButtonRect().center());
        QCOMPARE(fake.confirmed, 3);
    }

    void aClickOnNoRightAfterTheOpeningStillDeclines() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 3;
        info.expiresInMs = 50000;
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->declineButtonRect().center());
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
    }

    void aReplacementStartsTheGuardAgainForYesAndNoAndTheOldAnswerIsNotGivenToTheNewProposal() {
        for (const bool mouse : {true, false}) {
            SettingsFixture f;
            f.guardRuns = true;
            f.startSettings();
            FakeTime fake;
            f.hub->setTimeProposalBackend(&fake);
            TimeProposalInfo info;
            info.id = 3;
            info.deviceName = QStringLiteral("أول");
            info.expiresInMs = 50000;
            fake.set(info);
            auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
            QVERIFY(p);
            f.guardNowMs += 5000;   // long past the opening guard: the old proposal could be answered now
            info.id = 4;
            info.deviceName = QStringLiteral("ثانٍ");
            fake.set(info);          // the new one comes in
            f.guardNowMs += 400;     // an answer meant for the old one lands now
            // «نعم»
            if (mouse) QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->applyButtonRect().center());
            else { f.key(Qt::Key_Left); f.key(Qt::Key_Return); }
            QCOMPARE(fake.confirmed, 0);
            QVERIFY2(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)), "the panel stays with the new time");
            QCOMPARE(p->proposalId(), std::uint64_t(4));
            QVERIFY(p->texts().body.contains(QStringLiteral("ثانٍ")));
            // «لا» (on the keys the move above put the focus on «نعم»: move back)
            if (mouse) QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->declineButtonRect().center());
            else { f.key(Qt::Key_Left); f.key(Qt::Key_Return); }
            QCOMPARE(fake.declined, 0);
            QVERIFY2(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)), "the old «لا» does not decline the new proposal unseen");
            // after the guard the NEW proposal is what is answered
            f.guardNowMs += TimeConfirmPanel::kClickGuardMs;
            if (mouse) QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->applyButtonRect().center());
            else { f.key(Qt::Key_Left); f.key(Qt::Key_Return); }
            QCOMPARE(fake.confirmed, 4);
        }
    }

    void escapeWorksInsideTheGuardAndDeclinesTheNewProposal() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 3;
        info.expiresInMs = 50000;
        fake.set(info);
        info.id = 4;
        fake.set(info);
        f.key(Qt::Key_Escape);
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QCOMPARE(fake.declined, 4);
    }

    // I4: a failed save leaves the proposal pending: the panel stays; an expired, replaced or missing proposal closes it (597).
    void aFailedSaveKeepsThePanelOpenButAGoneProposalClosesIt() {
        struct Case { const char* code; bool stays; };
        for (const Case& c : {Case{"store.write_failed", true}, Case{"time.proposal_expired", false}, Case{"time.proposal_mismatch", false}, Case{"time.no_pending_proposal", false}}) {
            SettingsFixture f;
            f.startSettings();
            FakeTime fake;
            f.hub->setTimeProposalBackend(&fake);
            fake.confirmResult = common::Status::failure(c.code, "x");
            TimeProposalInfo info;
            info.id = 6;
            info.expiresInMs = 50000;
            fake.set(info);
            auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
            QVERIFY(p);
            f.key(Qt::Key_Left);
            f.key(Qt::Key_Return);
            QCOMPARE(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)), c.stays);
            if (c.stays) {
                QVERIFY2(!p->applyFocused(), "after the failure the panel is on «لا» again");
                QVERIFY(f.win().toasts()->current());   // the store's error is shown
                fake.confirmResult = common::Status();
                f.key(Qt::Key_Left);
                f.key(Qt::Key_Return);                  // and it can be tried again
                QCOMPARE(fake.confirmed, 6);
                QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
            }
        }
    }

    // I6: the time tab reads again when a phone's proposal ends (the time may have moved) and when the window is active again (Windows' dialog).
    void theTimeTabReadsAgainWhenAProposalEndsAndWhenTheWindowIsActiveAgain() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), 0, time::TimeQuestion::None);
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        QCOMPARE(s->model()->clockView()->wall.hour, 12);
        port.reading = readingOf(wallAt(14, 0), 0, time::TimeQuestion::None);
        TimeProposalInfo info;
        info.id = 2;
        info.expiresInMs = 50000;
        fake.set(info);               // a proposal comes: the panel opens
        fake.set(std::nullopt);       // and ends
        QCOMPARE(s->model()->clockView()->wall.hour, 14);
        port.reading = readingOf(wallAt(16, 0), 0, time::TimeQuestion::None);
        QEvent activate(QEvent::WindowActivate);
        QCoreApplication::sendEvent(&f.win(), &activate);
        QCOMPARE(s->model()->clockView()->wall.hour, 16);
    }

    // 2003 as it is for a proposal that does propose a correction: the catalogue's own words, untouched (pinned by test_errors_catalogue.cpp).
    void aLapsedCorrectionProposalKeepsTheCataloguesWords() {
        SettingsFixture f;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        fake.confirmResult = common::Status::failure("time.proposal_expired", "proposal too old to apply");
        TimeProposalInfo info;
        info.id = 8;
        info.expiresInMs = 50000;
        fake.set(info);
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Return);
        const shell::ToastSpec* t = f.win().toasts()->current();
        QVERIFY(t);
        QCOMPARE(t->key, QStringLiteral("time.proposal_expired"));
        QVERIFY2(t->title.contains(QStringLiteral("انتهت صلاحية اقتراح تصحيح الوقت")), qPrintable(t->title));   // (a support line may come first, ruling 559)
        QVERIFY(t->title != str(Str::TimeAckExpired));
    }

    // R-0 for the panel (ruling 551): «done» only when the reading after the answer has no warning, otherwise what is still wrong.
    void aPhonesCorrectionIsNeverSaidDoneWhileTheZoneWarningStays() {
        SettingsFixture f;
        f.startSettings();
        f.clock.setOsOffsetSeconds(0);   // Windows +0 against the mosque's +3: the zone warning stays whatever the phone said
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        QVERIFY(ts.read().warnings & time::kTimeWarningOsOffsetDisagrees);
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 8;
        info.expiresInMs = 50000;
        fake.set(info);
        f.key(Qt::Key_Left);
        f.key(Qt::Key_Return);
        const shell::ToastSpec* t = f.win().toasts()->current();
        QVERIFY(t);
        QCOMPARE(t->title, str(Str::TimeStillZone));
        QVERIFY(t->title != str(Str::TimeApplied));
    }

    void theCardOfTheProposalPanelFitsTheWindowAtEveryTextSize() {
        struct Case { const char* name; bool ackOnly; QString device; std::int64_t offsetMs; };
        const QVector<Case> cases = {
            {"correction", false, QStringLiteral("هاتف"), 11400000},
            {"correction, a long name", false, QStringLiteral("جوال أبو محمد الكبير في المسجد الجامع بالمدينة القديمة"), -(26 * 60 + 5) * 60000LL},
            {"agreement", true, QStringLiteral("هاتف"), 40000},
        };
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const char* textSize : {"normal", "large", "x-large"})
                for (const Case& c : cases) {
                    const QString where = QStringLiteral("%1x%2, text %3, %4").arg(size.width()).arg(size.height()).arg(QString::fromLatin1(textSize), QString::fromLatin1(c.name));
                    SettingsFixture f;
                    f.startSettings();
                    f.win().resize(size);
                    f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                    FakeTime fake;
                    f.hub->setTimeProposalBackend(&fake);
                    TimeProposalInfo info;
                    info.id = 3;
                    info.deviceName = c.device;
                    info.ackOnly = c.ackOnly;
                    info.offsetMs = c.offsetMs;
                    info.expiresInMs = 60000;
                    info.currentWall = common::CivilDateTime{{2025, 12, 31}, 23, 59, 0};
                    info.proposedWall = common::CivilDateTime{{2026, 1, 1}, 2, 9, 0};
                    fake.set(info);
                    auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
                    QVERIFY2(p, qPrintable(where));
                    p->resize(f.win().size());
                    p->grab();
                    const QRect card = p->cardRect();
                    QVERIFY2(QRect(QPoint(0, 0), p->size()).contains(card), qPrintable(where + QStringLiteral(": the card is cut off by the window")));
                    // the title is what yields when the card is too tall, and only at the sizes where it is
                    if (p->drawnWithoutTitle()) QVERIFY2(QLatin1String(textSize) == QLatin1String("x-large") || size.height() < 720, qPrintable(where + QStringLiteral(": the title was dropped at a size that fits it")));
                }
    }

    // ---- M-G5 Phase 3, D: one list of month names (D16) -----------------------------------------------------------------------------------------

    // Red before: settings' monthName() was the Levantine list (كانون الثاني ... كانون الأول), the wall's own date line the Gulf one (يناير ... ديسمبر).
    void theSettingsDateUsesTheWallsGulfMonthNames() {
        for (int m = 1; m <= 12; ++m) QCOMPARE(monthName(m), wall::strings::gregorianMonthName(m));
        QCOMPARE(monthName(12), QStringLiteral("ديسمبر"));
        QCOMPARE(monthName(1), QStringLiteral("يناير"));
        const QStringList levantine = {QStringLiteral("كانون"), QStringLiteral("شباط"), QStringLiteral("آذار"), QStringLiteral("نيسان"), QStringLiteral("أيار"),
                                       QStringLiteral("حزيران"), QStringLiteral("تموز"), QStringLiteral("آب"), QStringLiteral("أيلول"), QStringLiteral("تشرين")};
        for (const QString& t : allStrings())
            for (const QString& word : levantine) QVERIFY2(!t.contains(word), qPrintable(t));
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        const QString date = s->model()->clockDateText(common::CivilDateTime{{2026, 12, 12}, 9, 30, 0});
        QVERIFY2(date.contains(QStringLiteral("ديسمبر")) && !date.contains(QStringLiteral("كانون")), qPrintable(date));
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

    // ---- ruling 4, 67, 68: the PIN check runs off the UI thread; the screen shows "checking" first ------------------------------------------

    void gateShowsCheckingFirstThenTheAnswerAndIgnoresASecondEnter() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(!s->gatePanel()->checking());
        s->submitGatePin(QStringLiteral("2468"));
        QVERIFY2(s->gatePanel()->checking(), "the answer is not there yet: the screen says it is checking");
        QVERIFY(s->isLocked());
        QCOMPARE(s->gatePanel()->message(), shell::strings::pinChecking());
        s->submitGatePin(QStringLiteral("1111"));   // a second Enter while the first is out does nothing (it would count a wrong attempt)
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLocked(), 20000);
        QVERIFY(!s->gatePanel()->checking());
        QCOMPARE(f.secrets().pinLockedForMs(), 0);
    }

    void closingTheScreenWhileCheckingDropsALateGrant() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QPointer<SettingsOverlay> s = f.openSettings();   // the screen is deleted a moment after it closes
        s->submitGatePin(QStringLiteral("2468"));
        QVERIFY(s->gatePanel()->checking());
        f.ov().closeTop();
        QTest::qWait(1500);   // the worker finishes; its answer must not open or rebuild a closed screen
        QVERIFY(!f.ov().isOpen(QStringLiteral("settings")));
        if (s) {   // still alive: nothing about it came back open
            QVERIFY(s->isLocked());
            QVERIFY(!s->gatePanel()->checking());
        }
        SettingsOverlay* again = f.openSettings();
        QVERIFY2(again->isLocked(), "no grant survives a close");
    }

    // ---- ruling 146: the idle close ---------------------------------------------------------------------------------------------------

    void anIdleSettingsScreenClosesWithoutLosingASetting() {
        SettingsFixture f;
        f.startSettings();
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s->model()->setText(QStringLiteral("mosqueName"), QStringLiteral("مسجد الاختبار")).ok());   // saved at once, as every change is
        now = 9 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY(f.ov().isOpen(QStringLiteral("settings")));
        now = 11 * 60 * 1000;
        f.ov().idleCheck();
        QVERIFY(!f.ov().isOpen(QStringLiteral("settings")));
        QCOMPARE(f.cfg().config().mosqueName, QStringLiteral("مسجد الاختبار"));
    }

    void anIdleCloseWhileTheGateChecksTheLateGrantLandsOnNothing() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        QPointer<SettingsOverlay> s = f.openSettings();
        s->submitGatePin(QStringLiteral("2468"));   // the check is on the worker ...
        QVERIFY(s->gatePanel()->checking());
        now = 11 * 60 * 1000;
        f.ov().idleCheck();   // ... and the screen is idle-closed under it
        QVERIFY(!f.ov().isOpen(QStringLiteral("settings")));
        QTest::qWait(1500);   // the worker's answer comes back to nothing
        QVERIFY(!f.ov().isOpen(QStringLiteral("settings")));
        SettingsOverlay* again = f.openSettings();
        QVERIFY2(again->isLocked(), "no grant survives an idle close");
    }

    void anIdleCloseDiscardsAnUnfinishedPinEntryAndALateWorkerResultChangesNothing() {
        SettingsFixture f;
        f.startSettings();
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Phones);
        s->activateRow(QStringLiteral("pin.set"));
        auto* d = qobject_cast<PinFlowDialog*>(f.ov().top());
        QVERIFY(d);
        submitDialog(d, QStringLiteral("2468"));   // the first entry is done, the second is not
        d->submit(QStringLiteral("2468"));         // and now the worker is writing the PIN ...
        QVERIFY(d->panel()->checking());
        now = 11 * 60 * 1000;
        f.ov().idleCheck();   // ... when the dialog and the screen under it are idle-closed
        QVERIFY(!f.ov().isOpen(QStringLiteral("settings")));
        QTest::qWait(2500);
        QCOMPARE(f.secrets().pinState(), security::PinState::NotSet);   // a PIN nobody confirmed is not kept
    }

    // ---- UX-D10 guards, green before the recovery card exists (rulings 620, 635 d and e, 636) ---------------------------------------------

    /// The keyboard belongs to the pad from the moment the prompt opens, with no click or other key first: digits fill it and Enter submits them
    /// and opens nothing, also after a wrong PIN. (No widget focus is pinned: the pad never has it, the overlay hands the keys down.)
    void digitsAndEnterSubmitThePinOnEveryPromptOfThisScreen_data() {
        QTest::addColumn<QString>("row");
        QTest::newRow("the gate") << QString();
        QTest::newRow("current PIN, to change it") << QStringLiteral("pin.change");
        QTest::newRow("current PIN, to remove it") << QStringLiteral("pin.clear");
    }
    void digitsAndEnterSubmitThePinOnEveryPromptOfThisScreen() {
        QFETCH(QString, row);
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        PinEntryPanel* panel = s->gatePanel();
        if (!row.isEmpty()) {
            submitGate(s, QStringLiteral("2468"));
            QVERIFY(!s->isLocked());
            s->setTab(Tab::Phones);
            s->activateRow(row);
            auto* d = qobject_cast<PinFlowDialog*>(f.ov().top());
            QVERIFY(d);
            panel = d->panel();
        }
        const QPointer<shell::Overlay> prompt = f.ov().top();
        const int open = f.ov().count();
        f.typeAscii(QStringLiteral("1357"));
        QCOMPARE(panel->pad()->pin(), QStringLiteral("1357"));
        f.key(Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(panel->message().contains(shell::strings::wrongPinAttemptsLeft(security::kPinMaxFailures - 1)), 20000);
        QCOMPARE(panel->pad()->pin(), QString());
        QCOMPARE(f.ov().top(), prompt.data());
        QCOMPARE(f.ov().count(), open);   // Enter opened nothing
        f.typeAscii(QStringLiteral("2468"));
        f.key(Qt::Key_Return);
        if (row.isEmpty()) QTRY_VERIFY_WITH_TIMEOUT(!s->isLocked(), 20000);
        else if (row == QLatin1String("pin.change")) QTRY_COMPARE_WITH_TIMEOUT(panel->title(), str(Str::FlowNewTitle), 20000);
        else QTRY_COMPARE_WITH_TIMEOUT(f.secrets().pinState(), security::PinState::NotSet, 20000);
    }

    /// How long a PIN prompt of this screen stays without input: the ten minutes of every panel, to the millisecond, with digits typed or the
    /// store unreadable. A card opened from it has to go by the same rule.
    void anIdlePinPromptOfThisScreenClosesAfterTenMinutes_data() {
        QTest::addColumn<QString>("row");
        QTest::addColumn<bool>("readable");
        QTest::newRow("the gate") << QString() << true;
        QTest::newRow("the gate, store unreadable") << QString() << false;
        QTest::newRow("current PIN") << QStringLiteral("pin.change") << true;
    }
    void anIdlePinPromptOfThisScreenClosesAfterTenMinutes() {
        QFETCH(QString, row);
        QFETCH(bool, readable);
        SettingsFixture f;
        f.start({{"settings", &mithnah::app::registerFeature_settings}}, [readable](const QString& dir) {
            if (!readable) QVERIFY(!writeFileAt(dir + QStringLiteral("/secrets.json"), "{ this is not json").isEmpty());
        });
        if (readable) QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        qint64 now = 0;
        f.ov().setIdleClock([&] { return now; });
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s && s->isLocked());
        QCOMPARE(s->gateStatus().kind, readable ? GateStatus::Kind::NeedPin : GateStatus::Kind::Unavailable);
        if (!row.isEmpty()) {
            submitGate(s, QStringLiteral("2468"));
            QVERIFY(!s->isLocked());
            s->setTab(Tab::Phones);
            s->activateRow(row);
            QVERIFY(qobject_cast<PinFlowDialog*>(f.ov().top()));
        }
        const QString id = f.ov().top()->overlayId();
        QCOMPARE(f.ov().idleTimeoutFor(f.ov().top()), qint64(10 * 60 * 1000));
        f.typeAscii(QStringLiteral("13"));
        now = 10 * 60 * 1000 - 1;
        f.ov().idleCheck();
        QVERIFY(f.ov().isOpen(id));
        now += 1;
        f.ov().idleCheck();
        QVERIFY(!f.ov().isOpen(id));
        QCOMPARE(f.ov().count(), 0);   // the dialog and the screen under it go together
        QCOMPARE(f.secrets().pinState(), readable ? security::PinState::Set : security::PinState::Unavailable);
    }

    // ---- UX-D10: the way back from a forgotten PIN (rulings 634, 635, 664) -----------------------------------------------------------------

    /// Every prompt that asks for the PIN that exists has the button, also when the store cannot be read; the steps that ask for a new one do not.
    void theForgottenPinButtonIsWhereAPinIsAskedFor() {
        {
            SettingsFixture f;
            f.startSettings();
            QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s && s->gatePanel()->helpOffered());
            submitGate(s, QStringLiteral("2468"));
            s->setTab(Tab::Phones);
            s->activateRow(QStringLiteral("pin.change"));
            auto* d = qobject_cast<PinFlowDialog*>(f.ov().top());
            QVERIFY(d && d->panel()->helpOffered());
            d->submit(QStringLiteral("2468"));
            QTRY_COMPARE_WITH_TIMEOUT(d->flow().stage(), PinFlow::Stage::New, 20000);
            QVERIFY(!d->panel()->helpOffered());
            QVERIFY(d->panel()->helpButton().isNull());
            f.key(Qt::Key_Down);
            f.key(Qt::Key_Return);
            QVERIFY(!helpCard(f));
            d->submit(QStringLiteral("1357"));
            QTRY_COMPARE_WITH_TIMEOUT(d->flow().stage(), PinFlow::Stage::Confirm, 20000);
            QVERIFY(!d->panel()->helpOffered());
            // the file breaks while the current PIN is asked for: the step fails, and the way back is there
            f.ov().closeTop();
            s->activateRow(QStringLiteral("pin.change"));
            d = qobject_cast<PinFlowDialog*>(f.ov().top());
            QVERIFY(d);
            for (const char* name : {"/secrets.json", "/secrets.json.last-good"}) QVERIFY(!writeFileAt(f.dir.path() + QLatin1String(name), "{ this is not json").isEmpty());
            QVERIFY(!f.secrets().load().ok());
            d->submit(QStringLiteral("2468"));
            QTRY_COMPARE_WITH_TIMEOUT(d->flow().stage(), PinFlow::Stage::Failed, 20000);
            QVERIFY(d->panel()->helpOffered());
            f.key(Qt::Key_Down);
            f.key(Qt::Key_Return);
            QVERIFY(helpCard(f));
        }
        SettingsFixture f;
        f.start({{"settings", &mithnah::app::registerFeature_settings}}, [](const QString& dir) { QVERIFY(!writeFileAt(dir + QStringLiteral("/secrets.json"), "{ this is not json").isEmpty()); });
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s && s->isLocked());
        QCOMPARE(s->gatePanel()->mode(), PinEntryPanel::Mode::Unavailable);
        QVERIFY(s->gatePanel()->helpOffered());
        f.key(Qt::Key_Tab);
        f.key(Qt::Key_Return);
        QVERIFY(helpCard(f));
    }

    /// Ruling 664: the keyboard stays the pad's. Down or Tab selects the button only while no digit is typed, a digit takes the selection away, and
    /// Enter with digits submits them. The mouse opens the card at any time. Opening it counts no attempt and grants nothing.
    void enterWithDigitsNeverOpensTheForgottenPinCard_data() {
        QTest::addColumn<QString>("row");
        QTest::newRow("the gate") << QString();
        QTest::newRow("current PIN") << QStringLiteral("pin.clear");
    }
    void enterWithDigitsNeverOpensTheForgottenPinCard() {
        QFETCH(QString, row);
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        PinEntryPanel* panel = s->gatePanel();
        if (!row.isEmpty()) {
            submitGate(s, QStringLiteral("2468"));
            s->setTab(Tab::Phones);
            s->activateRow(row);
            auto* d = qobject_cast<PinFlowDialog*>(f.ov().top());
            QVERIFY(d);
            panel = d->panel();
        }
        const QPointer<shell::Overlay> promptOpen = f.ov().top();
        QVERIFY(!panel->helpSelected());   // the pad has the keyboard when the prompt opens
        f.key(Qt::Key_Return);
        QVERIFY(!helpCard(f));
        for (int k : {int(Qt::Key_Down), int(Qt::Key_Tab)}) {
            f.key(k);
            QVERIFY(panel->helpSelected());
            f.key(Qt::Key_Return);
            QVERIFY(helpCard(f));
            f.typeAscii(QStringLiteral("99"));   // nothing typed on the card reaches the pad beneath
            QCOMPARE(panel->pad()->pin(), QString());
            f.key(Qt::Key_Return);   // «رجوع»
            QVERIFY(!helpCard(f));
            QCOMPARE(f.ov().top(), promptOpen.data());
            f.key(Qt::Key_Up);
            QVERIFY(!panel->helpSelected());
        }
        f.key(Qt::Key_Down);
        f.typeAscii(QStringLiteral("1"));
        QVERIFY(!panel->helpSelected());
        f.key(Qt::Key_Backspace);
        QVERIFY(!panel->helpSelected());   // it does not come back by itself
        f.typeAscii(QStringLiteral("1357"));
        f.key(Qt::Key_Down);
        f.key(Qt::Key_Tab);
        QVERIFY(!panel->helpSelected());
        QTest::mouseClick(panel, Qt::LeftButton, Qt::NoModifier, panel->helpButton().center());
        QVERIFY(helpCard(f));
        f.key(Qt::Key_Escape);   // one layer: the card, not the prompt
        QVERIFY(!helpCard(f));
        QCOMPARE(f.ov().top(), promptOpen.data());
        QCOMPARE(panel->pad()->pin(), QStringLiteral("1357"));
        f.key(Qt::Key_Return);
        QVERIFY(!helpCard(f));
        QTRY_VERIFY_WITH_TIMEOUT(panel->message().contains(shell::strings::wrongPinAttemptsLeft(security::kPinMaxFailures - 1)), 20000);   // the first one counted
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
    }

    /// A click while a PIN is being checked is kept until the answer: the card opens over a prompt that still asks, never over an open screen.
    void theForgottenPinCardWaitsForTheCheck_data() {
        QTest::addColumn<QString>("pin");
        QTest::newRow("wrong") << QStringLiteral("1357");
        QTest::newRow("right") << QStringLiteral("2468");
    }
    void theForgottenPinCardWaitsForTheCheck() {
        QFETCH(QString, pin);
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        s->submitGatePin(pin);
        QVERIFY(s->gatePanel()->checking());
        QTest::mouseClick(s->gatePanel(), Qt::LeftButton, Qt::NoModifier, s->gatePanel()->helpButton().center());
        if (s->gatePanel()->checking()) QVERIFY(!helpCard(f));
        QTRY_VERIFY_WITH_TIMEOUT(!s->gatePanel()->checking(), 20000);
        if (pin == QLatin1String("1357")) {
            QTRY_VERIFY(helpCard(f));
        } else {
            QVERIFY(!s->isLocked());
            QTest::qWait(50);
            QVERIFY(!helpCard(f));
        }
    }

    /// What the card says in each state of the store, of the stick and of the support contact.
    void theForgottenPinCardSaysWhatIsTrue() {
        using Part = PinHelpOverlay::Part;
        {
            SettingsFixture f;
            f.startSettings();
            QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
            QVERIFY(f.openSettings());
            QVERIFY(f.ov().open(QString::fromLatin1(shell::ids::kPinHelp)));
            PinHelpOverlay* c = helpCard(f);
            QVERIFY(c);
            QCOMPARE(c->textOf(Part::Title), shell::strings::pinHelp());
            QVERIFY(c->lines().at(1).part == Part::Contact);   // whom to call stands right under the title (finding 5)
            QVERIFY(c->textOf(Part::Name).contains(QStringLiteral("mithnah-reset-pin")));
            QCOMPARE(c->textOf(Part::Removes), str(Str::PinHelpKept));
            QCOMPARE(c->textOf(Part::Stick), str(Str::PinHelpNoStick));
            QCOMPARE(c->textOf(Part::Contact), shell::strings::supportContactAskInstaller());
            QVERIFY(f.cfg().update([](config::Config& cfg) { cfg.supportContact = QStringLiteral("أبو أحمد 055 123 4567"); }).ok());
            QCOMPARE(c->textOf(Part::Contact), shell::strings::supportContactLine(QStringLiteral("أبو أحمد 055 123 4567")));
            f.hub->setPinStick(PinStick::NoName);
            QCOMPARE(c->textOf(Part::Stick), str(Str::PinHelpNoName));
            f.hub->setPinStick(PinStick::Found);
            QCOMPARE(c->textOf(Part::Stick), str(Str::PinHelpFound));
            for (int i = 0; i < security::kPinMaxFailures; ++i) QVERIFY(!f.secrets().authorize(QStringLiteral("1357")).granted());
            QVERIFY(f.secrets().pinLockedForMs() > 0);
            QCOMPARE(c->textOf(Part::Removes), str(Str::PinHelpKept) + QLatin1Char(' ') + str(Str::PinHelpNoWait));
        }
        const QVector<QPair<QByteArray, Str>> unusable = {{"{ this is not json", Str::PinHelpUnreadable}, {"{\"schema\":2,\"devices\":[]}", Str::PinHelpNewer}};
        for (const auto& u : unusable) {
            SettingsFixture f;
            f.start({{"settings", &mithnah::app::registerFeature_settings}}, [&u](const QString& dir) { QVERIFY(!writeFileAt(dir + QStringLiteral("/secrets.json"), u.first).isEmpty()); });
            QVERIFY(f.openSettings());
            QVERIFY(f.ov().open(QString::fromLatin1(shell::ids::kPinHelp)));
            QCOMPARE(helpCard(f)->textOf(Part::Removes), str(u.second));
        }
    }

    /// Ruling 635 d: the card closes by the prompt's idle rule and goes when the prompt goes; nothing but a PIN prompt opens it.
    void theForgottenPinCardLivesWithItsPrompt() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(!f.ov().open(QString::fromLatin1(shell::ids::kPinHelp)));   // no prompt, no card
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        qint64 now = 0;
        f.ov().setIdleClock([&now] { return now; });
        QVERIFY(f.openSettings());
        f.key(Qt::Key_Down);
        now += 5;   // the card opens a moment after the last input
        f.key(Qt::Key_Return);
        QVERIFY(helpCard(f));
        QCOMPARE(f.ov().idleTimeoutFor(helpCard(f)), f.ov().idleTimeoutFor(f.ov().find(QString::fromLatin1(shell::ids::kSettings))));
        now += 10 * 60 * 1000 - 1;
        f.ov().idleCheck();
        QCOMPARE(f.ov().count(), 2);
        now += 1;
        f.ov().idleCheck();
        QCOMPARE(f.ov().count(), 0);
        // the prompt taken away beneath it
        QVERIFY(f.openSettings());
        QVERIFY(f.ov().open(QString::fromLatin1(shell::ids::kPinHelp)));
        f.ov().forceClose(QString::fromLatin1(shell::ids::kSettings));
        QCOMPARE(f.ov().count(), 0);
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
    }

    /// Alt+F4 over the open card: the quit dialog covers it, and its own button opens a card that belongs to the quit dialog, above it.
    void theQuitDialogOpensItsOwnCardOverAnOpenOne() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        QVERIFY(f.openSettings());
        QVERIFY(f.ov().open(QString::fromLatin1(shell::ids::kPinHelp)));
        f.win().close();
        auto* quit = qobject_cast<shell::QuitDialog*>(f.ov().top());
        QVERIFY(quit && quit->helpOffered());
        QTest::mouseClick(quit, Qt::LeftButton, Qt::NoModifier, quit->helpButton().center());
        QCOMPARE(f.ov().openIds(), (QStringList{"settings", "quit", "pin-help"}));
        f.ov().forceClose(QString::fromLatin1(shell::ids::kQuit));   // the card goes with the prompt it belongs to
        QCOMPARE(f.ov().openIds(), (QStringList{"settings"}));
    }

    /// Ruling 799: each sentence about the stick stands on one line, in both forms of the card, also with the largest text on the smallest screen.
    void theSentenceAboutTheStickStandsOnOneLine() {
        QVERIFY(fonts::loadUiFont().ok());
        for (const bool locked : {false, true}) {
            SettingsFixture f;
            f.startSettings();
            if (!locked) QVERIFY(f.cfg().update([](config::Config& c) { c.supportContact = QStringLiteral("أبو أحمد 055 123 4567"); }).ok());
            QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
            for (int i = 0; locked && i < security::kPinMaxFailures; ++i) QVERIFY(!f.secrets().authorize(QStringLiteral("1357")).granted());
            QVERIFY(f.openSettings());
            QVERIFY(f.ov().open(QString::fromLatin1(shell::ids::kPinHelp)));
            PinHelpOverlay* c = helpCard(f);
            QVERIFY(c);
            for (const char* textSize : {"normal", "large", "x-large"}) {
                f.rt->host().theme.setTextSize(QLatin1String(textSize));
                for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                    f.win().resize(size);
                    QCoreApplication::processEvents();
                    QCOMPARE(c->size(), size);
                    for (const PinStick stick : {PinStick::None, PinStick::NoName, PinStick::Found}) {
                        f.hub->setPinStick(stick);
                        const int lines = c->lineCountOf(PinHelpOverlay::Part::Stick);
                        QVERIFY2(lines == 1, qPrintable(QStringLiteral("%1 %2 locked %3 stick %4: %5 lines").arg(QLatin1String(textSize)).arg(size.width()).arg(locked).arg(int(stick)).arg(lines)));
                    }
                }
            }
        }
    }

    /// The card with its longest texts, and the gate with three buttons, are whole at every size and text size of the order, with every glyph.
    void theForgottenPinCardAndTheGateFit() {
        QVERIFY(fonts::loadUiFont().ok());
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) { c.supportContact = QStringLiteral("أبو أحمد الحاج عبد الله 055 123 4567"); }).ok());
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        for (int i = 0; i < security::kPinMaxFailures; ++i) QVERIFY(!f.secrets().authorize(QStringLiteral("1357")).granted());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        QVERIFY(f.ov().open(QString::fromLatin1(shell::ids::kPinHelp)));
        PinHelpOverlay* c = helpCard(f);
        QVERIFY(c);
        for (const char* textSize : {"normal", "large", "x-large"}) {
            f.rt->host().theme.setTextSize(QLatin1String(textSize));
            for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                f.win().resize(size);
                QCoreApplication::processEvents();
                QCOMPARE(c->size(), size);
                const kit::Look look(&f.rt->host().theme, size);
                for (const PinStick stick : {PinStick::None, PinStick::NoName, PinStick::Found}) {
                    f.hub->setPinStick(stick);
                    const QString what = QStringLiteral("%1 %2 stick %3: card %4").arg(QLatin1String(textSize)).arg(size.width()).arg(int(stick)).arg(c->cardRect().height());
                    QVERIFY2(c->rect().contains(c->cardRect()), qPrintable(what));
                    QVERIFY2(c->cardRect().contains(c->backButton()) && c->backButton().height() >= 44, qPrintable(what));
                }
                PinEntryPanel* panel = s->gatePanel();
                const QString what = QStringLiteral("%1 %2: gate %3").arg(QLatin1String(textSize)).arg(size.width()).arg(panel->cardRect().height());
                QVERIFY2(panel->rect().contains(panel->cardRect()), qPrintable(what));
                QVERIFY2(panel->cardRect().contains(panel->helpButton()), qPrintable(what));
                QVERIFY2(text::layoutText(shell::strings::pinHelp(), text::uiStyle(look.textPx(24)), panel->helpButton().width() - 2 * look.px(8)).lineCount() == 1, qPrintable(what));
            }
        }
        for (const PinHelpOverlay::Line& l : c->lines()) QCOMPARE(text::layoutText(l.text, text::uiStyle(30), 2000).stats().missing, 0);
        // a storage message longer than the window, with no pad under it: its later lines give way, the card and its buttons stay whole
        f.rt->host().theme.setTextSize(QStringLiteral("x-large"));
        f.win().resize(1280, 720);
        QCoreApplication::processEvents();
        PinEntryPanel* panel = s->gatePanel();
        panel->setMode(PinEntryPanel::Mode::Unavailable);
        panel->setMessage((shell::strings::pinHelp() + QLatin1Char('\n')).repeated(20).trimmed());
        QVERIFY2(panel->rect().contains(panel->cardRect()), qPrintable(QString::number(panel->cardRect().height())));
        QVERIFY(panel->cardRect().contains(panel->helpButton()));
        QVERIFY(panel->messageShown().startsWith(shell::strings::pinHelp()));
    }

    void aWrongPinAfterCheckingSaysHowManyAttemptsAreLeft() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        submitGate(s, QStringLiteral("1357"));
        QVERIFY(s->isLocked());
        QVERIFY(!s->gateStatus().message.isEmpty());
        QCOMPARE(s->gatePanel()->message(), s->gateStatus().message);
    }

    /// UX-D1: the gate's word for a wrong PIN is the title with the attempts left, then the catalogue's hint (what to do). The support lines give way under a keypad
    /// (four more lines do not fit at 1280x720 with the largest text); a store that cannot answer carries them.
    void aWrongPinSaysWhatToDoAndAnUnusableStoreSaysWhomToCall() {
        security::PinResult wrong;
        wrong.outcome = security::PinOutcome::Wrong;
        wrong.code = security::kErrPinWrong;
        wrong.attemptsLeft = 3;
        const QString said = messageForPinResult(wrong);
        QVERIFY2(said.contains(shell::strings::wrongPinAttemptsLeft(3)), qPrintable(said));
        QVERIFY2(said.contains(errors::describe(security::kErrPinWrong).hint), qPrintable(said));
        QVERIFY(!said.contains(shell::strings::supportCodeLabel()));
        // a store that failed in a way no one at the screen can mend: the hint, the support code and whom to call
        security::PinResult broken;
        broken.outcome = security::PinOutcome::StorageError;
        broken.code = security::kErrUnavailable;
        const QString broke = messageForPinResult(broken, QStringLiteral("0770 123 4567"));
        QVERIFY2(broke.contains(errors::describe(security::kErrUnavailable).hint), qPrintable(broke));
        QVERIFY2(broke.contains(shell::strings::supportContactLine(QStringLiteral("0770 123 4567"))), qPrintable(broke));
        QVERIFY2(messageForPinResult(broken).contains(shell::strings::supportContactAskInstaller()), "no contact written: the installer's line");
    }

    /// UX-D1: the PIN dialogs of the settings carry the contact the owner wrote: a flow on a store that cannot be read says the number.
    void aPinFlowOnAnUnusableStoreSaysTheContactItWasGiven() {
        SettingsFixture f;
        f.start({{"settings", &mithnah::app::registerFeature_settings}}, [](const QString& dir) {
            QFile secrets(dir + QStringLiteral("/secrets.json"));
            QVERIFY(secrets.open(QIODevice::WriteOnly));
            secrets.write("{ this is not json");
        });
        PinFlow flow(&f.secrets(), PinFlow::Kind::Set, QStringLiteral("0770 123 4567"));
        QCOMPARE(flow.stage(), PinFlow::Stage::Failed);
        QVERIFY2(flow.message().contains(shell::strings::supportContactLine(QStringLiteral("0770 123 4567"))), qPrintable(flow.message()));
        QVERIFY2(flow.message().contains(errors::describe(security::kErrUnavailable).hint), qPrintable(flow.message()));
    }

    /// UX-D1: an unreadable store keeps the gate shut AND says what to do and whom to call (the old line was the title alone).
    void theGateOfAnUnusableStoreCarriesTheHintAndTheContactLine() {
        SettingsFixture f;
        f.start({{"settings", &mithnah::app::registerFeature_settings}}, [](const QString& dir) {
            QFile secrets(dir + QStringLiteral("/secrets.json"));
            QVERIFY(secrets.open(QIODevice::WriteOnly));
            secrets.write("{ this is not json");
        });
        f.hub = f.win().findChild<SettingsHub*>();
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s && s->isLocked());
        const QString said = s->gatePanel()->message();
        // 1.0.12, finding 11: the wall no longer says that the security file cannot be read, so the prompt does, first, and names its own button
        const QString file = QStringLiteral("تعذّرت قراءة ملف الأمان. اضغط «نسيت الرقم السري؟» أو اتصل بالدعم.");
        QVERIFY2(said.startsWith(file + QLatin1Char('\n')), qPrintable(said));
        QVERIFY(file.contains(QStringLiteral("«%1»").arg(shell::strings::pinHelp())));
        QVERIFY(s->gatePanel()->helpOffered());
        for (const char* textSize : {"normal", "large", "x-large"}) {
            f.rt->host().theme.setTextSize(QLatin1String(textSize));
            for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                f.win().resize(size);
                QCoreApplication::processEvents();
                QVERIFY2(s->gatePanel()->messageShown().startsWith(file), qPrintable(QStringLiteral("%1 %2").arg(QLatin1String(textSize)).arg(size.width())));
                QVERIFY(s->gatePanel()->rect().contains(s->gatePanel()->cardRect()));
            }
        }
        QVERIFY2(said.contains(errors::describe(security::kErrUnavailable).hint), qPrintable(said));
        QVERIFY2(said.contains(shell::strings::supportCodeLabel()), qPrintable(said));
        QVERIFY2(said.contains(shell::strings::supportContactAskInstaller()) || said.contains(shell::strings::supportContactLine(f.rt->config().config().supportContact)),
                 qPrintable(said));
    }

    /// The line about the file is for a file that cannot be read alone: one of a newer version, and a store that works, say what they said.
    void onlyAnUnreadableFileIsCalledUnreadable() {
        SettingsFixture works;
        works.startSettings();
        QVERIFY(unusableStoreMessage(&works.secrets(), QString()).isEmpty());
        SettingsFixture newer;
        newer.start({{"settings", &mithnah::app::registerFeature_settings}},
                    [](const QString& dir) { QVERIFY(!writeFileAt(dir + QStringLiteral("/secrets.json"), "{\"schema\":2,\"devices\":[]}").isEmpty()); });
        QCOMPARE(unusableStoreMessage(&newer.secrets(), QString()), shell::secretsUnavailableMessage(&newer.secrets()));
        QVERIFY(!unusableStoreMessage(&newer.secrets(), QString()).contains(str(Str::GateFileUnreadable)));
    }

    /// UX-D1: a PIN that is not 4 to 8 digits says what to type, not only «this is not a valid PIN»; the PIN that was never set (hint repeats the title) stays title-only.
    void thePinFlowSaysWhatToTypeWhenTheFormatIsWrong() {
        SettingsFixture f;
        f.startSettings();
        PinFlow set(&f.secrets(), PinFlow::Kind::Set);
        submitFlow(set, QStringLiteral("123456789"));   // more than the 8 digits a PIN may have
        QCOMPARE(set.stage(), PinFlow::Stage::New);
        const errors::ErrorInfo info = errors::describe(security::kErrPinFormat);
        QCOMPARE(set.message(), info.title + QLatin1Char('\n') + info.hint);
        PinFlow clear(&f.secrets(), PinFlow::Kind::Clear);   // no PIN is set: the flow is over at once, with the title alone
        QCOMPARE(clear.stage(), PinFlow::Stage::Failed);
        QCOMPARE(clear.message(), errors::describe(security::kErrPinNotSet).title);   // ruling 535: the hint would only repeat the title
    }

    /// UX-D1, ruling 535: the settings' own errors have their title, their hint, and where nothing can be mended at the screen whom to call; the catalogue's go through the
    /// presenter unchanged. Before: every local one was the title alone. Only the logo over 2 MB stays title-only (its title says «اختر صورة أصغر»).
    void everyErrorOfTheSettingsToastsItsHintAndTheOnesNobodyAtTheScreenCanMendWhomToCall() {
        const QString contact = QStringLiteral("0770 123 4567");
        struct Case {
            const char* code;
            Str title, hint;
            bool call;
        };
        const Case cases[] = {
            {codes::kLocked, Str::ErrLocked, Str::ErrLockedHint, true},
            {codes::kFile, Str::ErrFile, Str::ErrFileHint, true},
            {codes::kImportInvalid, Str::ImportInvalid, Str::ImportInvalidHint, false},
            {codes::kImportCutShort, Str::ImportCutShort, Str::ImportCutShortHint, false},
            {codes::kImportNewer, Str::ImportNewer, Str::ImportNewerHint, true},
            {codes::kImportOld, Str::ImportOld, Str::ImportOldHint, false},
            {codes::kImportTooBig, Str::ImportTooBig, Str::ImportTooBigHint, false},
            {codes::kLogoNotPng, Str::LogoNotPng, Str::LogoNotPngHint, false},
            {codes::kUnknownRow, Str::ErrSave, Str::ErrSaveHint, true},
            {codes::kClockUnavailable, Str::ErrClock, Str::ErrClockHint, true},
            {codes::kImportMarker, Str::ImportWriteFirst, Str::ImportWriteFirstHint, true},
        };
        for (const Case& c : cases) {
            common::Error e;
            e.code = c.code;
            const shell::ToastSpec t = SettingsOverlay::errorToast(e, contact);
            const QString what = QString::fromLatin1(c.code);
            QCOMPARE(t.kind, shell::ToastSpec::Kind::Error);
            QCOMPARE(t.title, str(c.title));
            QVERIFY2(!str(c.hint).isEmpty() && t.hint == str(c.hint), qPrintable(what + QStringLiteral(": the hint is on the toast")));
            if (c.call) QCOMPARE(t.footer, shell::strings::supportContactLine(contact));
            else QVERIFY2(t.footer.isEmpty(), qPrintable(what));
            QVERIFY2(t.durationMs >= shell::ErrorPresenter::readingTimeMs(t.title, t.hint, t.footer), qPrintable(what));
            if (c.call) QCOMPARE(SettingsOverlay::errorToast(e, QString()).footer, shell::strings::supportContactAskInstaller());
        }
        common::Error big;
        big.code = codes::kLogoTooBig;
        const shell::ToastSpec logo = SettingsOverlay::errorToast(big, contact);
        QCOMPARE(logo.title, str(Str::LogoTooBig));
        QVERIFY2(logo.hint.isEmpty() && logo.footer.isEmpty(), "the title says what to do: nothing is added");
        common::Error cat;
        cat.code = security::kErrUnavailable;   // a catalogue code: the presenter's own toast, with its hint and its support code
        const shell::ToastSpec ct = SettingsOverlay::errorToast(cat, contact);
        QCOMPARE(ct.title, errors::describe(security::kErrUnavailable).title);
        QCOMPARE(ct.hint, errors::describe(security::kErrUnavailable).hint);
        QVERIFY(ct.footer.contains(shell::strings::supportContactLine(contact)));
    }

    /// UX-D1, ruling 810: every place that shows an error, with its class, in one table. The classes: title only (nothing to explain, or its own sentence says what to
    /// do), on the spot (title and hint, no support lines: the error is about what the person has just typed or chosen and the hint tells him how to put it right),
    /// full (title, hint, then the support code and whom to call, rulings 651, 753). The class is the place's, written here; the text is produced by the real code and
    /// its class read back from the text. An entry that can also mean «the app is broken» is never on the spot: the last block checks the codes that are.
    /// The pasted-link error of the location screen (on the spot) is produced by an overlay of the onboarding module, which this test does not link: its row is
    /// pinned in test_onboarding_ui (aPinPastedIntoTheFirstBox..., theGeoErrorAndItsHintFit...). Two more places live in modules this test does not link, and are
    /// the table's rows by this note: the onboarding's «تعذّر حفظ الموقع» is a one-line text in its panel (the title and «حاول مرة أخرى», UX-A14) beside the full toast of ErrorPresenter::show (the row
    /// above); the USB refusals are full toasts, the one good-news refusal (not newer) an Info toast of title and hint with no support lines (pinned in test_int_usb,
    /// theRefusalsAreFullToastsAndTheGoodNewsOneIsNot).
    void everyPlaceThatShowsAnErrorHasItsClass() {
        enum class Class { TitleOnly, OnTheSpot, Full };
        auto classOfText = [](const QString& t) {
            if (!t.contains(QLatin1Char('\n'))) return Class::TitleOnly;
            return t.contains(shell::strings::supportCodeLabel()) ? Class::Full : Class::OnTheSpot;
        };
        auto classOfToast = [](const shell::ToastSpec& t) {
            if (t.hint.isEmpty()) return Class::TitleOnly;
            return t.footer.isEmpty() ? Class::OnTheSpot : Class::Full;
        };
        struct PlaceRow {
            QString place;
            Class expected, got;
        };
        QVector<PlaceRow> rows;
        const QString contact = QStringLiteral("0770 123 4567");
        // the PIN gate, the quit dialog (same function) and the pairing gate
        security::PinResult r;
        r.outcome = security::PinOutcome::Wrong;
        r.code = security::kErrPinWrong;
        r.attemptsLeft = 3;
        rows.push_back({QStringLiteral("gate/quit/pairing: wrong PIN, attempts left"), Class::OnTheSpot, classOfText(messageForPinResult(r, contact))});
        r.attemptsLeft = 0;
        r.retryAfterMs = 60000;
        rows.push_back({QStringLiteral("gate: wrong PIN, now locked (its own sentence)"), Class::TitleOnly, classOfText(messageForPinResult(r, contact))});
        r.outcome = security::PinOutcome::BadFormat;
        r.code = security::kErrPinFormat;
        rows.push_back({QStringLiteral("gate: PIN of the wrong shape"), Class::OnTheSpot, classOfText(messageForPinResult(r, contact))});
        r.outcome = security::PinOutcome::NotSet;
        r.code = security::kErrPinNotSet;
        rows.push_back({QStringLiteral("gate: no PIN to remove (hint repeats the title: shown as the catalogue has it)"), Class::OnTheSpot, classOfText(messageForPinResult(r, contact))});
        r.outcome = security::PinOutcome::StorageError;
        r.code = storage::kErrIo;
        rows.push_back({QStringLiteral("gate: the store cannot save or answer"), Class::Full, classOfText(messageForPinResult(r, contact))});
        {
            SettingsFixture f;
            f.start({{"settings", &mithnah::app::registerFeature_settings}}, [](const QString& dir) {
                QFile secrets(dir + QStringLiteral("/secrets.json"));
                QVERIFY(secrets.open(QIODevice::WriteOnly));
                secrets.write("{ this is not json");
            });
            rows.push_back({QStringLiteral("gate/quit/pin dialogs: the store cannot be read"), Class::Full, classOfText(shell::secretsUnavailableMessage(&f.secrets(), contact))});
            PinFlow broken(&f.secrets(), PinFlow::Kind::Set, contact);
            rows.push_back({QStringLiteral("PIN flow: the store cannot be read"), Class::Full, classOfText(broken.message())});
        }
        {
            SettingsFixture f;
            f.startSettings();
            PinFlow set(&f.secrets(), PinFlow::Kind::Set);
            submitFlow(set, QStringLiteral("123456789"));
            rows.push_back({QStringLiteral("PIN flow: new PIN of the wrong shape"), Class::OnTheSpot, classOfText(set.message())});
            PinFlow clear(&f.secrets(), PinFlow::Kind::Clear);
            rows.push_back({QStringLiteral("PIN flow: clear with no PIN set"), Class::TitleOnly, classOfText(clear.message())});
        }
        // the settings' own toasts (ruling 535)
        const struct {
            const char* code;
            Class expected;
        } toasts[] = {{codes::kLocked, Class::Full},          {codes::kFile, Class::Full},           {codes::kUnknownRow, Class::Full},    {codes::kClockUnavailable, Class::Full},
                      {codes::kImportMarker, Class::Full},   {codes::kImportInvalid, Class::OnTheSpot}, {codes::kImportCutShort, Class::OnTheSpot},
                      {codes::kImportNewer, Class::Full}, {codes::kImportOld, Class::OnTheSpot}, {codes::kImportTooBig, Class::OnTheSpot},
                      {codes::kLogoNotPng, Class::OnTheSpot}, {codes::kLogoTooBig, Class::TitleOnly}, {codes::kImamListFull, Class::TitleOnly}, {security::kErrUnavailable, Class::Full}};
        for (const auto& t : toasts) {
            common::Error e;
            e.code = t.code;
            rows.push_back({QStringLiteral("settings toast ") + QString::fromLatin1(t.code), t.expected, classOfToast(SettingsOverlay::errorToast(e, contact))});
        }
        // every catalogue error posted through ErrorPresenter::show (the onboarding's «تعذّر حفظ الموقع» beside its one-line text in the panel, the library, the
        // wiring of the shell): the full toast
        for (const char* code : {"storage.io", "config.save_failed", "security.storage"}) rows.push_back({QStringLiteral("ErrorPresenter toast ") + QString::fromLatin1(code), Class::Full,
                                                                                                         classOfToast(shell::ErrorPresenter::specFor(code, -1, contact))});
        // the update panel's row
        {
            SettingsFixture f;
            f.startSettings();
            FakeUpdate fake;
            f.hub->setUpdateBackend(&fake);
            SettingsOverlay* s = f.openSettings();
            s->setTab(Tab::Update);
            fake.st.errorCode = "update.not_a_package";
            fake.set(UpdateStatus::Phase::Failed);
            const Row* row = s->model()->findRow(QStringLiteral("update.status"));
            rows.push_back({QStringLiteral("update panel: a failed update"), Class::Full, row ? classOfText(row->hint) : Class::TitleOnly});
        }
        // the library editor
        {
            theme::ThemeController theme;
            QWidget host;
            host.resize(1280, 720);
            for (const char* code : {"content.tab_full", "content.title_too_long", "content.item_invalid", "content.not_found", "storage.io"}) {
                const std::string c = code;
                auto* ed = new library::CustomEditorOverlay(&theme, 0, nullptr, [c](const QString&, const QString&, const QString&) { return common::Status::failure(c, "refused"); }, &host);
                ed->setSupportContact(contact);
                ed->titleEdit()->setText(QStringLiteral("عنوان"));
                ed->bodyEdit()->setPlainText(QStringLiteral("نص"));
                ed->submit();
                // item_invalid and not_found are worded by the editor itself (the catalogue speaks of a file, and of a list refresh the editor has no button for)
                const bool mend = std::string(code) != "storage.io";
                rows.push_back({QStringLiteral("library editor: refused save ") + QString::fromLatin1(code), mend ? Class::OnTheSpot : Class::Full, classOfText(ed->statusLine())});
                if (std::string(code) == "content.item_invalid" || std::string(code) == "content.not_found")
                    QVERIFY2(!ed->statusLine().contains(QStringLiteral("حدّث القائمة")) && !ed->statusLine().contains(QStringLiteral("الملف")), qPrintable(ed->statusLine()));
                delete ed;
            }
            auto* over = new library::CustomEditorOverlay(&theme, 0, nullptr, [](const QString&, const QString&, const QString&) { return common::Status::success(); }, &host);
            over->bodyEdit()->setPlainText(QString(content::kBodyMax + 1, QLatin1Char('x')));
            rows.push_back({QStringLiteral("library editor: body over the limit"), Class::OnTheSpot, classOfText(over->statusLine())});
            delete over;
        }
        for (const PlaceRow& row : rows) QVERIFY2(row.got == row.expected, qPrintable(row.place + QStringLiteral(": class ") + QString::number(static_cast<int>(row.got)) +
                                                                                QStringLiteral(", expected ") + QString::number(static_cast<int>(row.expected))));
        // the codes that are on the spot (catalogue entries) can never mean that the app is broken: no hint names the support or the installer, none is a damaged-file hint
        for (const char* code : {"security.pin_wrong", "security.pin_format", "security.pin_not_set", "geo.short_link", "geo.short_plus_code", "geo.out_of_range", "geo.too_long",
                                 "geo.empty", "geo.no_coordinates", "content.title_empty", "content.title_too_long", "content.source_too_long", "content.body_empty",
                                 "content.body_too_long", "content.tab_full"}) {
            const QString hint = errors::describe(std::string(code)).hint;
            QVERIFY2(!hint.isEmpty() && !hint.contains(QStringLiteral("الدعم")) && !hint.contains(QStringLiteral("تثبيت")) && !hint.contains(QStringLiteral("تالف")), code);
        }
        // and the settings' own hints that stand on the spot say the same: what the person chose is mended by choosing again, nothing about the support, the installer or a
        // damaged file
        for (const Str hint : {Str::ImportInvalidHint, Str::ImportOldHint, Str::ImportTooBigHint, Str::LogoNotPngHint}) {
            const QString h = str(hint);
            QVERIFY2(!h.isEmpty() && !h.contains(QStringLiteral("الدعم")) && !h.contains(QStringLiteral("تثبيت")) && !h.contains(QStringLiteral("ثبّت")) && !h.contains(QStringLiteral("تالف")),
                     qPrintable(h));
            QVERIFY2(!h.contains(QRegularExpression(QStringLiteral("[A-Za-z]"))), qPrintable(h));   // no Latin abbreviation reaches the operator
        }
    }

    /// UX-D1: the PIN panel of the gate (the pairing gate and the PIN dialogs are the same widget) with its longest messages: a wrong PIN (title, attempts, hint) under
    /// the keypad, and an unusable store (title, hint, support code, whom to call) with no keypad. At the three window sizes and the three text sizes the card stays in
    /// the window and the message is whole, above the pad and the buttons: the digits line gives way first, then the prompt where there is no keypad, then the
    /// keypad's height down to its floor.
    void thePinPanelFitsItsLongestMessageAtEveryWindowAndTextSize() {
        // 0: a wrong PIN (title, attempts, hint) under the keypad; 1: an unusable store, no keypad; 2: a store that cannot save or answer (storage.io: title, hint, support
        // code, whom to call) under the keypad, the default case of messageForPinResult
        for (const int variant : {0, 1, 2}) {
            const bool unavailable = variant == 1;
            SettingsFixture f;
            if (unavailable) {
                f.start({{"settings", &mithnah::app::registerFeature_settings}}, [](const QString& dir) {
                    QFile secrets(dir + QStringLiteral("/secrets.json"));
                    QVERIFY(secrets.open(QIODevice::WriteOnly));
                    secrets.write("{ this is not json");
                });
                f.hub = f.win().findChild<SettingsHub*>();
            } else {
                f.startSettings();
            }
            QVERIFY(f.cfg().update([](config::Config& c) { c.supportContact = QStringLiteral("أبو أحمد الحاج عبد الله 055 123 4567"); }).ok());
            if (!unavailable) QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            if (!unavailable) submitGate(s, QStringLiteral("1357"));
            PinEntryPanel* panel = s->gatePanel();
            QVERIFY(panel);
            QString said = panel->message();
            if (variant == 2) {
                security::PinResult io;
                io.outcome = security::PinOutcome::StorageError;
                io.code = storage::kErrIo;
                said = messageForPinResult(io, f.cfg().config().supportContact);
                QVERIFY2(said.contains(shell::strings::supportCodeLabel()), qPrintable(said));   // the full class: the longest text this panel can carry under a keypad
                panel->setMessage(said);
            }
            // the keypad's height in the idle panel at each combination (a panel with no message): the figure of the approved pictures (ruling 814), from the layout
            QHash<QString, int> idlePad;
            if (!unavailable) {
                panel->setMessage(QString());
                for (const char* textSize : {"normal", "large", "x-large"}) {
                    f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                    for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                        f.win().resize(size);
                        s->resize(size);
                        idlePad.insert(QStringLiteral("%1 %2x%3").arg(QLatin1String(textSize)).arg(size.width()).arg(size.height()), panel->padRect().height());
                    }
                }
                panel->setMessage(said);
            }
            QVERIFY2(said.contains(errors::describe(unavailable ? security::kErrUnavailable : variant == 2 ? storage::kErrIo : security::kErrPinWrong).hint), qPrintable(said));
            if (unavailable) QVERIFY2(said.contains(text::contactText(f.cfg().config().supportContact)), "the number written is on the screen, as the contact line writes it (the wiring passes it)");
            for (const char* textSize : {"normal", "large", "x-large"}) {
                f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                    f.win().resize(size);
                    s->resize(size);
                    const QString where = QStringLiteral("%1 %2x%3 %4").arg(unavailable ? QStringLiteral("unavailable") : variant == 2 ? QStringLiteral("storage") : QStringLiteral("wrong"), QString::number(size.width()),
                                                                              QString::number(size.height()), QLatin1String(textSize));
                    const QRect card = panel->cardRect();
                    QVERIFY2(QRect(QPoint(0, 0), panel->size()).contains(card) && card.height() <= size.height(), qPrintable(where + QStringLiteral(": card ") + QString::number(card.height())));
                    QVERIFY2(card.contains(panel->primaryButton()) && card.contains(panel->cancelButton()) && !panel->primaryButton().intersects(panel->cancelButton()), qPrintable(where));
                    QVERIFY2(panel->helpButton().isEmpty() || card.contains(panel->helpButton()), qPrintable(where));
                    const theme::Metrics m = f.rt->host().theme.metrics(size);
                    // whole where there is no keypad; under a keypad the title with the attempts left always stays and the hint gives way last (ruling 814)
                    const QString shown = unavailable ? said : said.section(QLatin1Char('\n'), 0, 0);
                    const text::LaidText laid = text::layoutText(shown, text::uiStyle(static_cast<int>(m.textPx(panel->noteDesignPx()))), panel->messageRect().width());   // the size the panel draws it at
                    QVERIFY2(panel->messageRect().height() >= laid.height(), qPrintable(where + QStringLiteral(": the message is in its box")));
                    QVERIFY2(card.contains(panel->messageRect()) && panel->messageRect().bottom() < panel->primaryButton().top(), qPrintable(where));
                    if (!unavailable) {
                        QVERIFY2(card.contains(panel->padRect()) && panel->padRect().top() > panel->messageRect().bottom() && panel->padRect().bottom() < panel->primaryButton().top(),
                                 qPrintable(where));
                        QVERIFY2(panel->padRect().height() >= static_cast<int>(m.px(PinEntryPanel::kPadFloor)), qPrintable(where));
                        panel->grab();   // the pad takes its place at a paint
                        QVERIFY2(panel->pad()->digitPx() >= static_cast<int>(m.textPx(shell::PinPad::kDigitDesign)),
                                 qPrintable(where + QStringLiteral(": digits ") + QString::number(panel->pad()->digitPx())));
                        QVERIFY2(panel->pad()->backspacePx() >= static_cast<int>(m.textPx(shell::PinPad::kBackspaceDesign)),
                                 qPrintable(where + QStringLiteral(": backspace ") + QString::number(panel->pad()->backspacePx())));
                        const QString key = QStringLiteral("%1 %2x%3").arg(QLatin1String(textSize)).arg(size.width()).arg(size.height());
                        QVERIFY2(panel->padRect().height() >= idlePad.value(key), qPrintable(where + QStringLiteral(": idle ") + QString::number(idlePad.value(key))));
                        if (size == QSize(1280, 720) && QLatin1String(textSize) == QLatin1String("x-large"))
                            QVERIFY2(idlePad.value(key) >= static_cast<int>(m.px(PinEntryPanel::kPadFloor)), "the idle keypad is never under its floor");
                    }
                }
            }
        }
    }

    /// Row 30 of 1.0.4 (ruling 844): storage.corrupt (1005) and config.migration_failed (6008) have a hint that asks nothing, so their instruction is the line of
    /// whom to call. Under the keypad, where the whole message does not fit, the hint and the support code give way first and the title and that line stay: at
    /// every window and text size the message box holds at least the title and the call line, the keys are never smaller than idle (ruling 814) and the card
    /// stays in the window. With a short written contact and with none («اتصل بمن ثبّت الجهاز.»).
    /// Before the change the panel fell from the whole message straight to its title, and the call line went with the hint.
    void underTheKeypadTheCallLineOutlastsTheHint() {
        for (const char* code : {storage::kErrCorrupt, "config.migration_failed"}) {
            for (const QString& contact : {QString(), QStringLiteral("055 123 4567")}) {
                SettingsFixture f;
                f.startSettings();
                QVERIFY(f.cfg().update([contact](config::Config& c) { c.supportContact = contact; }).ok());
                QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
                SettingsOverlay* s = f.openSettings();
                QVERIFY(s);
                PinEntryPanel* panel = s->gatePanel();
                QVERIFY(panel);
                QVERIFY(panel->mode() == PinEntryPanel::Mode::Entry);
                security::PinResult failed;
                failed.outcome = security::PinOutcome::StorageError;
                failed.code = code;
                const QString said = messageForPinResult(failed, contact);
                const QString call = shell::ErrorPresenter::contactLine(contact, false);
                QVERIFY2(!call.isEmpty() && said.endsWith(QStringLiteral("\n") + call), qPrintable(said));   // the call line is the last paragraph (ErrorPresenter::panelText)
                const QString kept = errors::describe(code).title + QLatin1Char('\n') + call;
                QHash<QString, int> idlePad;
                panel->setMessage(QString());
                for (const char* textSize : {"normal", "large", "x-large"}) {
                    f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                    for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                        f.win().resize(size);
                        s->resize(size);
                        idlePad.insert(QStringLiteral("%1 %2x%3").arg(QLatin1String(textSize)).arg(size.width()).arg(size.height()), panel->padRect().height());
                    }
                }
                panel->setMessage(said);
                for (const char* textSize : {"normal", "large", "x-large"}) {
                    f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                    for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                        f.win().resize(size);
                        s->resize(size);
                        const QString key = QStringLiteral("%1 %2x%3").arg(QLatin1String(textSize)).arg(size.width()).arg(size.height());
                        const QString where = QStringLiteral("%1 contact '%2' %3").arg(QLatin1String(code), contact, key);
                        const theme::Metrics m = f.rt->host().theme.metrics(size);
                        const text::LaidText laid = text::layoutText(kept, text::uiStyle(static_cast<int>(m.textPx(panel->noteDesignPx()))), panel->messageRect().width());   // the size the panel draws it at
                        QVERIFY2(panel->messageRect().height() >= laid.height(), qPrintable(where + QStringLiteral(": the title and the call line are in the box")));
                        const QRect card = panel->cardRect();
                        QVERIFY2(QRect(QPoint(0, 0), panel->size()).contains(card), qPrintable(where));
                        QVERIFY2(card.contains(panel->messageRect()) && panel->messageRect().bottom() < panel->padRect().top(), qPrintable(where));
                        QVERIFY2(panel->padRect().height() >= idlePad.value(key), qPrintable(where + QStringLiteral(": idle ") + QString::number(idlePad.value(key))));
                        if (size == QSize(1280, 720) && QLatin1String(textSize) == QLatin1String("x-large")) {
                            // the case of the row: the whole message does not fit here, and what is drawn keeps the call line and lets the hint go
                            const QString drawn = panel->messageShown();
                            QVERIFY2(drawn != said, qPrintable(where + QStringLiteral(": nothing gave way")));
                            QVERIFY2(drawn.contains(call), qPrintable(where + QStringLiteral(": ") + drawn));
                            QVERIFY2(!drawn.contains(errors::describe(code).hint), qPrintable(where + QStringLiteral(": ") + drawn));
                        }
                    }
                }
            }
        }
    }

    /// Ruling 807: the sentence under «نعم» that says what is still wrong is chosen by the level of trustOf for the old date, and by the zone bit for the zone: the date
    /// before the build wins when both stand together. The same words as before the level moved to trustOf.
    void theTimeStillWrongSentenceFollowsTheLevelAndTheZoneBit() {
        QCOMPARE(timeStillText(time::kTimeWarningBeforeBuild), str(Str::TimeStillOld));
        QCOMPARE(timeStillText(time::kTimeWarningBeforeBuild | time::kTimeWarningOsOffsetDisagrees), str(Str::TimeStillOld));
        QCOMPARE(timeStillText(time::kTimeWarningOsOffsetDisagrees), str(Str::TimeStillZone));
        QCOMPARE(timeStillText(time::kTimeWarningBeforeLastSeen | time::kTimeWarningOsOffsetDisagrees), str(Str::TimeStillZone));
        QCOMPARE(timeStillText(time::kTimeWarningBeforeLastSeen), str(Str::TimeStillWarn));
        QCOMPARE(timeStillText(0), str(Str::TimeStillWarn));
    }

    void overtakenAndBusyChecksHaveTheirOwnWords() {
        security::PinResult again;
        again.outcome = security::PinOutcome::TryAgain;
        QCOMPARE(messageForPinResult(again), shell::strings::pinCheckAgain());
        security::PinResult busy;
        busy.outcome = security::PinOutcome::Busy;
        QCOMPARE(messageForPinResult(busy), shell::strings::pinCheckBusy());
    }

    void pinFlowDialogShowsCheckingWhileTheCurrentPinIsChecked() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        submitGate(s, QStringLiteral("2468"));
        s->setTab(Tab::Phones);
        s->activateRow(QStringLiteral("pin.change"));
        auto* d = qobject_cast<PinFlowDialog*>(f.ov().top());
        QVERIFY(d);
        d->submit(QStringLiteral("2468"));
        QVERIFY2(d->panel()->checking(), "checking is shown before the slow part");
        QTRY_VERIFY_WITH_TIMEOUT(!d->panel()->checking(), 20000);
        submitDialog(d, QStringLiteral("1357"));
        submitDialog(d, QStringLiteral("1357"));
        QCOMPARE(f.secrets().authorize(QStringLiteral("1357")).granted(), true);
    }

    void closingThePinFlowWhileCheckingChangesNothing() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        submitGate(s, QStringLiteral("2468"));
        s->setTab(Tab::Phones);
        s->activateRow(QStringLiteral("pin.clear"));
        auto* d = qobject_cast<PinFlowDialog*>(f.ov().top());
        QVERIFY(d);
        d->submit(QStringLiteral("2468"));
        f.ov().closeTop();
        QTest::qWait(1500);
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
    }

    // ---- ruling 108: set, change and clear run on the PinWorker, never on the UI thread -----------------------------------------------

    void settingAPinShowsCheckingAtTheLastStepAndAClosedDialogDropsTheLateResult() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Phones);
        s->activateRow(QStringLiteral("pin.set"));
        auto* d = qobject_cast<PinFlowDialog*>(f.ov().top());
        QVERIFY(d);
        submitDialog(d, QStringLiteral("2468"));   // the first entry takes no time
        d->submit(QStringLiteral("2468"));         // the second one is written by the worker
        QVERIFY2(d->panel()->checking(), "checking is up while the PIN is hashed");
        QVERIFY(d->flow().checking());
        f.ov().closeTop();                         // the screen closes before the answer: nothing is written for it
        QTest::qWait(2500);
        QCOMPARE(f.secrets().pinState(), security::PinState::NotSet);
    }

    void aSetPinThatIsAnsweredShowsTheResultAfterChecking() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Phones);
        s->activateRow(QStringLiteral("pin.set"));
        auto* d = qobject_cast<PinFlowDialog*>(f.ov().top());
        QVERIFY(d);
        submitDialog(d, QStringLiteral("2468"));
        d->submit(QStringLiteral("2468"));
        QVERIFY(d->panel()->checking());
        QTRY_COMPARE_WITH_TIMEOUT(f.secrets().pinState(), security::PinState::Set, 20000);
        QVERIFY(f.secrets().authorize(QStringLiteral("2468")).granted());
    }

    void cancelledChangeAndClearLeaveTheOldPinAndNeverAnswer() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        {   // change, cut at the write
            PinFlow change(&f.secrets(), PinFlow::Kind::Change);
            submitFlow(change, QStringLiteral("2468"));
            submitFlow(change, QStringLiteral("1357"));
            bool answered = false;
            change.submitAsync(QStringLiteral("1357"), [&answered](PinFlow::Stage) { answered = true; });
            QVERIFY(change.checking());
            change.cancel();
            QVERIFY(!change.checking());
            QTest::qWait(2500);
            QVERIFY(!answered);
            QVERIFY(f.secrets().authorize(QStringLiteral("2468")).granted());   // still the old PIN
        }
        {   // clear, cut at the write
            PinFlow clear(&f.secrets(), PinFlow::Kind::Clear);
            bool answered = false;
            clear.submitAsync(QStringLiteral("2468"), [&answered](PinFlow::Stage) { answered = true; });
            QVERIFY(clear.checking());
            clear.cancel();
            QTest::qWait(2500);
            QVERIFY(!answered);
            QCOMPARE(f.secrets().pinState(), security::PinState::Set);
        }
    }

    void clearAndChangeCountAWrongCurrentPinOnceAndKeepThePin() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        PinFlow clear(&f.secrets(), PinFlow::Kind::Clear);
        submitFlow(clear, QStringLiteral("0000"));
        QVERIFY(clear.stage() != PinFlow::Stage::Done);
        QVERIFY(!clear.message().isEmpty());
        QCOMPARE(f.secrets().pinState(), security::PinState::Set);
        submitFlow(clear, QStringLiteral("2468"));
        QCOMPARE(clear.stage(), PinFlow::Stage::Done);
        QCOMPARE(f.secrets().pinState(), security::PinState::NotSet);
    }

    /// Ruling 622: the stamp is the PC's, the line is the wall's: the same visit, counted back from the time the wall shows, in the mosque's zone.
    void theLastContactOfAPhoneIsCountedFromTheWallsNow() {
        SettingsFixture f;
        f.startSettings();
        f.clock.setUtc(utcAt(2010, 1, 1, 21, 30));   // a dead battery; half past midnight of 2 January in the mosque
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsModel m(f.env());
        m.unlock();
        const auto value = [&]() -> QString {
            for (const Row& r : m.rows(Tab::Phones))
                if (r.id.startsWith(QLatin1String("device:"))) return r.value;
            return QStringLiteral("no row");
        };
        QCOMPARE(value(), QString());   // not set: no day to name
        f.clock.advanceMs(24 * 3600000LL);
        QVERIFY(ts.confirmProposal(ts.proposeFromPhone(utcAt(2026, 12, 12, 21, 30)).id).ok());
        QCOMPARE(value(), str(Str::DeviceLastSeen).arg(wallStamp(common::CivilDateTime{common::CivilDate{2026, 12, 12}, 0, 30, 0})));   // a day before the wall's 13th
    }

    /// The zone's offset is the one of the clock the model is given: never of the machine the app runs on.
    void theZoneRowUsesTheGivenClock() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) { c.zone = QStringLiteral("Europe/London"); }).ok());
        SettingsModel m(f.env());
        m.unlock();
        const auto value = [&]() -> QString {
            for (const Row& r : m.rows(Tab::Place))
                if (r.id == QLatin1String("loc.zone")) return r.value;
            return QString();
        };
        f.clock.setUtc(utcAt(2026, 7, 1, 12, 0));
        QCOMPARE(value(), shell::place::zoneOffsetText(3600));
        f.clock.setUtc(utcAt(2026, 12, 1, 12, 0));
        QCOMPARE(value(), shell::place::zoneOffsetText(0));
    }

    // ---- ruling 85: the time tab ---------------------------------------------------------------------------------------------------------

    void timeTabStandsBetweenThePlaceAndThePhones() {
        QCOMPARE(kTabCount, 8);
        QCOMPARE(static_cast<int>(Tab::Time), 4);   // between the place and the phones
    }

    void timeTabShowsThePcClockAndOneYesButton() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        const QVector<Row> rows = s->currentRows();
        const Row* clock = nullptr;
        const Row* yes = nullptr;
        int questions = 0;
        for (const Row& r : rows) {
            if (r.id == QLatin1String("time.clock")) clock = &r;
            if (r.id == QLatin1String("time.confirm")) yes = &r;
            if (r.id == QLatin1String("time.question")) ++questions;
        }
        QVERIFY(clock && yes);
        QCOMPARE(clock->kind, RowKind::Clock);
        QVERIFY2(clock->label.contains(QStringLiteral("٢٠٢٥")) && clock->value.contains(QStringLiteral("٥٣")), qPrintable(clock->label + clock->value));
        QCOMPARE(yes->label, str(Str::TimeYes));
        QCOMPARE(questions, 1);
        // three buttons, all wanted: the answer, the date and time set here (last on a trusted time, 1.0.6), and the launcher of Windows' date and time dialog that the way to fix the time opens with (ruling 379, M-G5
        // Phase 3 B; once it was pressed the typed steps are under it for a PC where the dialog does not open). Named by id, not counted.
        QStringList buttons;
        for (const Row& r : rows)
            if (r.kind == RowKind::Action) buttons << r.id;
        QCOMPARE(buttons, (QStringList{QStringLiteral("time.confirm"), QStringLiteral("time.open"), QStringLiteral("time.set")}));
        QVERIFY(!clock->focusable());
    }

    void timeTabReadsTheClockOnEntryAndEveryMinuteNotWhileShowing() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        const QString first = s->currentRows().at(1).value;
        f.clock.advanceMs(3600LL * 1000);
        for (int i = 0; i < 3; ++i) (void)s->currentRows();   // building the rows again (painting does) reads nothing
        s->grab();
        QCOMPARE(s->currentRows().at(1).value, first);
        s->refreshClock();   // the minute timer's job
        QVERIFY(s->currentRows().at(1).value != first);
        s->setTab(Tab::Mosque);
        f.clock.advanceMs(3600LL * 1000);
        s->setTab(Tab::Time);   // entering the tab reads again
        QVERIFY(s->currentRows().at(1).value != first);
    }

    void timeTabYesAcknowledgesTheClockAndClearsTheWarning() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        store.setLastSeen(common::UtcMs{f.clock.read().utc.ms + 3 * 3600LL * 1000});   // a time already shown that lies ahead of this clock
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        auto has = [&](const char* id) {
            for (const Row& r : s->currentRows())
                if (r.id == QLatin1String(id)) return true;
            return false;
        };
        QVERIFY2(has("time.warn"), "a clock behind the last time shown is said to be wrong");
        s->activateRow(QStringLiteral("time.confirm"));
        QVERIFY2(!has("time.warn"), "after the yes the warning is gone");
        QCOMPARE(store.lastSeen()->ms, f.clock.read().utc.ms);
        QVERIFY(f.win().toasts()->isShowing());
    }

    // M-G5 Phase 0: «نعم» never says «تم تأكيد التاريخ والوقت» while the warning is still there after it; it says what is still wrong.
    // Only a question can be answered «نعم» now (ruling 602): a zone warning alone and a date before the build offer no «نعم» at all (the two
    // tests below). What is left is a doubt that has a zone warning beside it: «نعم» ends the doubt and the zone warning stays.
    void timeTabYesNeverSaysConfirmedWhileTheWarningStays() {
        SettingsFixture f;
        f.startSettings();
        f.clock.setOsOffsetSeconds(0);   // Windows says +0 while the mosque's zone (Asia/Baghdad) says +3: the zone disagrees
        time::MemoryTimeStore store;
        store.setLastSeen(common::UtcMs{f.clock.read().utc.ms + 3 * 3600LL * 1000});   // and a time already shown lies ahead: a doubt too
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::Confirm);
        QVERIFY(s->model()->clockView()->warnings & time::kTimeWarningOsOffsetDisagrees);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        f.key(Qt::Key_Left);   // the deliberate move to «نعم»
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.confirm"));
        f.key(Qt::Key_Return);
        QVERIFY2(s->model()->clockView()->warnings & time::kTimeWarningOsOffsetDisagrees, "the zone warning is still there after «نعم»");
        QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::None);
        const shell::ToastSpec* t = f.win().toasts()->current();
        QVERIFY(t);
        QCOMPARE(t->title, str(Str::TimeStillZone));
    }

    // Ruling 690: a zone warning with nothing in question offers no «وقت ويندوز صحيح» even when Windows' time is hours off, and no key reaches it.
    void aZoneWarningAloneOffersNoWindowsTimeAndNoKeyReachesIt() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::None, wallAt(15, 0));   // Windows three hours off
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        const QVector<Row> rows = s->currentRows();
        QVERIFY(!rowNamed(rows, "time.windows") && !rowNamed(rows, "time.windowsline") && !rowNamed(rows, "time.windowsclock") && !rowNamed(rows, "time.confirm"));
        QVERIFY(rowNamed(rows, "time.zone") && rowNamed(rows, "time.open"));
        for (int i = 0; i < 6; ++i) {
            f.key(Qt::Key_Down);
            f.key(Qt::Key_Return);
            f.key(Qt::Key_Space);
        }
        s->activateRow(QStringLiteral("time.windows"));   // not a row of this screen
        QCOMPARE(port.windows, 0);
        QCOMPARE(port.acks, 0);
        QVERIFY(port.saved.isEmpty());   // Enter also opens the screen for a typed time (1.0.6)
        f.ov().forceClose(QString::fromLatin1(dialog_ids::kTimeSet));
    }

    // Beside ruling 690 (no button «وقت ويندوز صحيح» there): with the zone warning alone the tab shows no line and no clock of Windows' time either, so it is the
    // same rows with the same texts whether Windows says 15:00, 12:40, another day, or nothing (the golden of it is one scene for that reason). A tab that began to show
    // Windows' time there would differ between the readings and fail here.
    void aZoneWarningAloneShowsTheSameTabWhateverWindowsTimeSays() {
        const auto tab = [](const std::optional<common::CivilDateTime>& windows) {
            SettingsFixture f;
            f.startSettings();
            FakePort port;
            port.reading = readingOf(wallAt(12, 0), time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::None, windows);
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            QStringList lines;
            for (const Row& r : s->currentRows()) lines << r.id + QLatin1Char('|') + r.label + QLatin1Char('|') + r.value + QLatin1Char('|') + r.hint;
            return lines;
        };
        const QStringList without = tab(std::nullopt);
        QVERIFY(without.size() > 3);
        QVERIFY2(!without.join(QLatin1Char('\n')).contains(QStringLiteral("time.windows")), "the zone-only tab has no Windows row");
        QCOMPARE(tab(wallAt(15, 0)), without);   // three hours off
        QCOMPARE(tab(wallAt(12, 40)), without);   // minutes off
        QCOMPARE(tab(common::CivilDateTime{{2025, 10, 10}, 0, 30, 0}), without);   // on the next day
    }

    // The wall shows an answer at once: «نعم» and «وقت ويندوز صحيح» both tell the wall to tick (hub services timeConfirmed), and a refused answer does not.
    void theWallTicksAfterEveryAnswerThatWasAccepted() {
        SettingsFixture f;
        f.startSettings();
        int ticks = 0;
        f.hub->services.timeConfirmed = [&ticks] { ++ticks; };
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        QVERIFY(s->model()->acknowledgeClock().ok());
        QCOMPARE(ticks, 1);
        QCOMPARE(port.acks, 1);
        QVERIFY(s->model()->useWindowsTime().ok());
        QCOMPARE(ticks, 2);
        QCOMPARE(port.windows, 1);
        port.result = common::Status::failure("store.write_failed", "disk full");
        QVERIFY(!s->model()->acknowledgeClock().ok());
        QVERIFY(!s->model()->useWindowsTime().ok());
        QCOMPARE(ticks, 2);   // a refusal changed nothing: nothing to show
        // the early refusals: the time under the button is not the time that was read (each answer finds the reading an hour on; the first call reads it again, so the
        // second needs another hour). The port is not asked, and the wall is not told.
        port.result = common::Status();
        const int acks = port.acks, windows = port.windows;
        port.reading = readingOf(wallAt(13, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
        QVERIFY(!s->model()->acknowledgeClock().ok());
        port.reading = readingOf(wallAt(14, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
        QVERIFY(!s->model()->useWindowsTime().ok());
        QCOMPARE(port.acks, acks);
        QCOMPARE(port.windows, windows);
        QCOMPARE(ticks, 2);
    }

    // ... and the button stays under Unset when Windows' own time is after the build (the wall's time is certainly wrong, Windows' can be taken).
    void anUnsetTimeWithWindowsAfterTheBuildStillOffersWindowsTime() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), time::kTimeWarningBeforeBuild, time::TimeQuestion::BeforeBuild, wallAt(15, 0));
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        QVERIFY(rowNamed(s->currentRows(), "time.windows"));
        QVERIFY(!rowNamed(s->currentRows(), "time.confirm"));
    }

    // Under Unset the wall shows no prayer times, so the tab does not say that they may be wrong: it says when they come back, in the wall's own sentence (ruling 787).
    void anUnsetTimeSaysWhenThePrayerTimesComeBackAndNeverThatTheyMayBeWrong() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), time::kTimeWarningBeforeBuild, time::TimeQuestion::BeforeBuild, wallAt(15, 0));
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        const QVector<Row> rows = s->currentRows();
        const Row* warn = rowNamed(rows, "time.warn");
        QVERIFY(warn);
        QCOMPARE(warn->hint, str(Str::TimeWarnOld));
        QVERIFY2(warn->hint.contains(QStringLiteral("أوقات الصلاة تظهر بعد ضبط وقت الجهاز")), qPrintable(warn->hint));
        for (const Row& r : rows) QVERIFY2(!r.label.contains(QStringLiteral("قد تكون خاطئة")) && !r.hint.contains(QStringLiteral("قد تكون خاطئة")), qPrintable(r.id));
    }

    // Unset by a saved correction alone, while Windows' own time is after the build: both times and the button that takes Windows' time are in view at 1280x720,
    // and the press ends Unset (ruling 792).
    void anUnsetTimeFromASavedCorrectionAloneEndsWithWindowsTime() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::SavedTime wrong;
        wrong.tiedMs = -std::int64_t(400) * 24 * 3600 * 1000;   // the fixture's Windows says October 2025, the wall September 2024: before the build
        store.put(wrong);
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        QCOMPARE(s->size(), QSize(1280, 720));
        QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Unset);
        (void)s->grab();
        for (const char* id : {"time.warn", "time.clock", "time.windowsline", "time.windows"}) {
            const QRect r = s->rowRect(QString::fromLatin1(id));
            QVERIFY2(!r.isEmpty() && s->rowsViewport().contains(r), id);
        }
        s->activateRow(QStringLiteral("time.windows"));
        QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Trusted);
        QVERIFY(!rowNamed(s->currentRows(), "time.warn"));
    }

    /// The screen that opens by itself on «الوقت» holds its answers back: the second press of a double click on «الإعدادات» accepts nothing.
    void theSecondPressOnSettingsDoesNotAcceptWindowsTime() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::SavedTime wrong;
        wrong.tiedMs = -std::int64_t(400) * 24 * 3600 * 1000;   // a lost correction: the wall is before the build, Windows after it
        store.put(wrong);
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        f.guardRuns = true;
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s && s->tab() == Tab::Time);
        s->activateRow(QStringLiteral("time.windows"));
        QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Unset);
        QCOMPARE(store.saved().tiedMs.value_or(0), wrong.tiedMs.value_or(1));
        f.guardNowMs += kClickGuardMs;
        s->activateRow(QStringLiteral("time.windows"));
        QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Trusted);
    }

    void aDateBeforeTheBuildOffersNoYesAndCoreRefusesIt() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2026, 1, 1, 0, 0), store);   // the fixture's clock is 2025-10-09: older than the build
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::BeforeBuild);
        QVERIFY(s->model()->clockView()->warnings & time::kTimeWarningBeforeBuild);
        for (const Row& r : s->currentRows()) {
            QVERIFY2(r.id != QLatin1String("time.confirm") && r.id != QLatin1String("time.no") && r.id != QLatin1String("time.windows"), qPrintable(r.id));
            QVERIFY2(r.id != QLatin1String("time.question"), "nothing is asked: the date is certainly wrong");
        }
        QCOMPARE(s->model()->acknowledgeClock().error().code, std::string(codes::kClockBeforeBuild));
        s->activateRow(QStringLiteral("time.confirm"));   // there is no such row: nothing happens, nothing breaks
        f.key(Qt::Key_Return);
        f.key(Qt::Key_Space);
        QVERIFY(!f.win().toasts()->isShowing());
        QVERIFY(!store.lastSeen());
    }

    void aZoneWarningAloneIsNotAQuestionAndOffersNoYes() {
        SettingsFixture f;
        f.startSettings();
        f.clock.setOsOffsetSeconds(0);   // Windows +0, the mosque +3
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Zone);
        QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::None);
        bool zoneLine = false;
        for (const Row& r : s->currentRows()) {
            zoneLine = zoneLine || r.id == QLatin1String("time.zone");
            QVERIFY2(r.id != QLatin1String("time.confirm") && r.id != QLatin1String("time.no") && r.id != QLatin1String("time.question"), qPrintable(r.id));
        }
        QVERIFY(zoneLine);
    }

    // ---- ruling 602, 598, 599: the question shows what differs, and never leads into confirming a wrong time -----------------------------------

    void whenTheWallAndWindowsDifferTheQuestionShowsBothTimesWithAButtonEach() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        const common::UtcMs now = f.clock.read().utc;
        const time::TimeProposal p = ts.proposeFromPhone(common::plusMs(now, 10 * common::kMsPerMinute));   // a phone, 10 minutes ahead
        QVERIFY(p.outcome == time::ProposalOutcome::NeedsConfirmation);
        QVERIFY(ts.confirmProposal(p.id).ok());
        store.setLastSeen(common::UtcMs{now.ms + 3 * 3600LL * 1000});   // and a time already shown that lies ahead: Doubt, with a correction in force
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        const SettingsModel::ClockView& v = *s->model()->clockView();
        QCOMPARE(v.question, time::TimeQuestion::Confirm);
        QVERIFY2(v.windowsWall.has_value(), "the wall and Windows differ by 10 minutes");
        const QVector<Row> rows = s->currentRows();
        const Row* wall = rowNamed(rows, "time.clock");
        const Row* win = rowNamed(rows, "time.windowsclock");
        QVERIFY(wall && win && rowNamed(rows, "time.confirm") && rowNamed(rows, "time.windows") && rowNamed(rows, "time.no"));
        QCOMPARE(wall->hint, str(Str::TimeCapWall));
        QCOMPARE(win->hint, str(Str::TimeCapWindows));
        QVERIFY2(wall->value != win->value, "two different times are shown");
        QCOMPARE(win->value, s->model()->clockTimeText(*v.windowsWall));
        QCOMPARE(rowNamed(rows, "time.confirm")->label, str(Str::TimeKeepWall));
        QCOMPARE(rowNamed(rows, "time.windows")->label, str(Str::TimeTakeWindows));
        QCOMPARE(rowNamed(rows, "time.question")->hint, str(Str::TimeWhich));
        // each button under its own time: the wall's at the right, Windows' at the left, one line each
        s->grab();
        QCOMPARE(s->rowRect(QStringLiteral("time.clock")).top(), s->rowRect(QStringLiteral("time.windowsclock")).top());
        QVERIFY(s->rowRect(QStringLiteral("time.clock")).left() > s->rowRect(QStringLiteral("time.windowsclock")).left());
        // (in the one-row form of ruling 706 b the three answers share a line and no longer stand under their times: that form is tested on its own; this
        // window is large enough for the two-row form, and if that ever stops being so this line says it)
        QVERIFY(s->fitLevel() < 2);
        QCOMPARE(s->rowRect(QStringLiteral("time.confirm")).left(), s->rowRect(QStringLiteral("time.clock")).left());
        QCOMPARE(s->rowRect(QStringLiteral("time.windows")).left(), s->rowRect(QStringLiteral("time.windowsclock")).left());
        // the tab opens on «neither»; Enter and Space confirm nothing
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        const std::int64_t correction = store.correctionMs();
        f.guardRuns = true;   // the Space comes at once: it does not press the step that «neither» went to
        f.key(Qt::Key_Return);
        f.key(Qt::Key_Space);
        f.guardRuns = false;
        QCOMPARE(store.correctionMs(), correction);
        QVERIFY(store.lastSeen()->ms > now.ms);
        // Windows' time is chosen with a deliberate move: the correction goes, the wall shows what Windows showed, and the question is gone
        const common::CivilDateTime windowsShown = *v.windowsWall;
        s->activateRow(QStringLiteral("time.windows"));
        QCOMPARE(store.correctionMs(), std::int64_t(0));
        QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::None);
        QVERIFY(!s->model()->clockView()->windowsWall.has_value());
        QVERIFY(s->model()->clockView()->wall.minute == windowsShown.minute && s->model()->clockView()->wall.hour == windowsShown.hour);
        QCOMPARE(f.win().toasts()->current()->title, str(Str::TimeConfirmedToast));
    }

    void theWallsTimeIsKeptWithItsOwnButton() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        const common::UtcMs now = f.clock.read().utc;
        const time::TimeProposal p = ts.proposeFromPhone(common::plusMs(now, -10 * common::kMsPerMinute));
        QVERIFY(ts.confirmProposal(p.id).ok());
        const std::int64_t correction = store.correctionMs();
        QVERIFY(correction != 0);
        store.setLastSeen(common::UtcMs{now.ms + 3 * 3600LL * 1000});
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::Confirm);
        s->activateRow(QStringLiteral("time.confirm"));
        QCOMPARE(store.correctionMs(), correction);   // the correction stays: this is the time the operator chose
        QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::None);
        QVERIFY2(s->model()->clockView()->windowsWall.has_value(), "the button for Windows' time is still there: a time under a correction");
    }

    void aCorrectionInForceOffersWindowsTimeWithNoQuestionUp() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        const time::TimeProposal p = ts.proposeFromPhone(common::plusMs(f.clock.read().utc, 7 * common::kMsPerMinute));
        QVERIFY(ts.confirmProposal(p.id).ok());
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::None);
        QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Trusted);
        QVERIFY(s->model()->clockView()->windowsWall.has_value());
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));   // not on a button that confirms
        f.key(Qt::Key_Return);
        QVERIFY(store.correctionMs() != 0);
        s->activateRow(QStringLiteral("time.windows"));
        QCOMPARE(store.correctionMs(), std::int64_t(0));
        QVERIFY(!s->model()->clockView()->windowsWall.has_value());
    }

    void aSingleTimeAsksWithoutAWindowsButtonAndSaysToCompareWithAPhone() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        store.setLastSeen(common::UtcMs{f.clock.read().utc.ms + 3 * 3600LL * 1000});
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        const QVector<Row> rows = s->currentRows();
        QVERIFY(!rowNamed(rows, "time.windows") && !rowNamed(rows, "time.windowsclock"));
        QVERIFY(rowNamed(rows, "time.question")->hint.contains(QStringLiteral("جوال")));
        QVERIFY(rowNamed(rows, "time.confirm") && rowNamed(rows, "time.no"));
    }

    void aFailedWriteLeavesTheQuestionUpAndShowsTheStoresOwnError() {
        for (const char* answer : {"time.confirm", "time.windows"}) {
            SettingsFixture f;
            f.startSettings();
            time::MemoryTimeStore store;
            time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
            f.rt->host().setTimeSource(&ts);
            const common::UtcMs now = f.clock.read().utc;
            const time::TimeProposal p = ts.proposeFromPhone(common::plusMs(now, 10 * common::kMsPerMinute));
            QVERIFY(ts.confirmProposal(p.id).ok());
            store.setLastSeen(common::UtcMs{now.ms + 3 * 3600LL * 1000});
            SettingsOverlay* s = f.openSettings();
            s->setTab(Tab::Time);
            QVERIFY(s->model()->clockView()->windowsWall.has_value());
            store.failWrites = true;
            const std::int64_t correction = store.correctionMs();
            s->activateRow(QString::fromLatin1(answer));
            QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::Confirm);
            QCOMPARE(store.correctionMs(), correction);
            const shell::ToastSpec* t = f.win().toasts()->current();
            QVERIFY2(t, answer);
            QCOMPARE(t->key, QStringLiteral("store.write_failed"));
            QVERIFY2(t->title != str(Str::TimeConfirmedToast), answer);
            QVERIFY(rowNamed(s->currentRows(), "time.no"));   // the question is still on the screen
        }
    }

    // core/time/README.md, "Rules for the screen" (b06fea1): a call that fails has confirmed nothing, and the tab reads AGAIN, because somebody who has just
    // set Windows' clock has ended a time that held for this run, so the wall may show another time than before the call.
    void aMovedTimeUnderTheButtonsRefusesTheAnswerAndTheScreenShowsTheFreshReading() {
        for (const char* answer : {"time.confirm", "time.windows"}) {
            SettingsFixture f;
            f.startSettings();
            FakePort port;
            port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
            port.result = common::Status::failure("store.write_failed", "disk full");
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            const int readsBefore = port.reads;
            // a time that held for this run ended while the operator was in Windows' dialog: the next reading is another time, and the answer is refused
            port.reading = readingOf(wallAt(13, 10), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
            s->activateRow(QString::fromLatin1(answer));
            QCOMPARE(port.acks + port.windows, 0);   // the guard saw that the time under the button had moved: nothing was sent
            QVERIFY(port.reads > readsBefore);
            QCOMPARE(s->model()->clockView()->wall, wallAt(13, 10));   // and the screen shows what was read
        }
    }

    void aFailedCallIsFollowedByAFreshReading() {
        for (const char* answer : {"time.confirm", "time.windows"}) {
            SettingsFixture f;
            f.startSettings();
            FakePort port;
            port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
            port.result = common::Status::failure("store.write_failed", "disk full");
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            const int readsBefore = port.reads;
            s->activateRow(QString::fromLatin1(answer));
            QCOMPARE(port.acks + port.windows, 1);               // the call was made and refused
            QVERIFY2(port.reads >= readsBefore + 2, "one reading for the guard before the call and one after it");
            QVERIFY(rowNamed(s->currentRows(), "time.no"));       // the question is still up
        }
    }

    // Rulings 675-677: after a restart, and when Windows' UTC moved meanwhile, core gives no wallBeforeChange; the question still reads and fits
    // without the line «كان الوقت ...», in both forms (one time, two times) and at every text size.
    void theZoneChangedQuestionReadsAndFitsWithoutTheLineOfTheTimeBefore_data() {
        QTest::addColumn<bool>("withWindows");
        QTest::addColumn<QByteArray>("textSizeName");
        for (const bool withWindows : {false, true})
            for (const char* text : {"normal", "large", "x-large"})
                QTest::newRow(qPrintable(QStringLiteral("windows time %1, text %2").arg(withWindows).arg(QString::fromLatin1(text)))) << withWindows << QByteArray(text);
    }
    void theZoneChangedQuestionReadsAndFitsWithoutTheLineOfTheTimeBefore() {
        QFETCH(bool, withWindows);
        QFETCH(QByteArray, textSizeName);
        const char* textSize = textSizeName.constData();
        {
                const QString where = QStringLiteral("windows time %1, text %2").arg(withWindows).arg(QString::fromLatin1(textSize));
                SettingsFixture f;
                f.startSettings();
                f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                FakePort port;
                port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::ZoneChanged, wallIf(withWindows, 12, 40));
                SettingsOverlay* s = f.openSettings();
                s->model()->setTimePort(&port);
                s->setTab(Tab::Time);
                s->grab();
                const QVector<Row> rows = s->currentRows();
                QVERIFY2(!rowNamed(rows, "time.before"), qPrintable(where));
                QVERIFY2(rowNamed(rows, "time.zonechanged") && rowNamed(rows, "time.no"), qPrintable(where));
                QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
                const QRect view = s->rowsViewport();
                // consultation 5: the question, the time and the answers are what is in view; the zone sentence stands under them and may be scrolled to
                for (const char* id : {"time.question", "time.clock", "time.no", "time.confirm"})
                    QVERIFY2(view.contains(s->rowRect(QString::fromLatin1(id))), qPrintable(fitReport(s, where) + QStringLiteral(" -- not in view: ") + QString::fromLatin1(id)));
                // no sentence of the tab says that nothing more will be asked after an answer (a question may follow at the next start, ruling 657)
                for (const Row& r : rows)
                    for (const QString& t : {r.label, r.hint, r.value})
                        QVERIFY2(!t.contains(QStringLiteral("لن يُسأل")) && !t.contains(QStringLiteral("لن تُسأل")) && !t.contains(QStringLiteral("لا يُسأل")), qPrintable(t));
            }
    }

    void aZoneChangeShowsTheTimeBeforeItAsTextWithNoButtonToTakeItBack() {
        for (const bool withWindows : {false, true}) {
            SettingsFixture f;
            f.startSettings();
            FakePort port;
            port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::ZoneChanged, wallIf(withWindows, 12, 40),
                                     wallAt(9, 0));
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            const QVector<Row> rows = s->currentRows();
            const Row* before = rowNamed(rows, "time.before");
            QVERIFY(before && rowNamed(rows, "time.zonechanged"));
            // one day: the two times alone, as the wall writes them; and the button it sends to is on the screen, by its label
            QCOMPARE(before->hint, str(Str::TimeBeforeChange).arg(s->model()->clockTimeText(wallAt(9, 0)), s->model()->clockTimeText(wallAt(12, 0))));
            QVERIFY(rowNamed(rows, "time.set"));
            QVERIFY(before->hint.contains(QStringLiteral("«%1»").arg(rowNamed(rows, "time.set")->label)));
            QCOMPARE(rowNamed(rows, "time.windows") != nullptr, withWindows);
            for (const Row& r : rows) QVERIFY2(r.kind != RowKind::Action || r.id != QLatin1String("time.before"), "the old time has no button");
            QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        }
        // less than 2 minutes from the wall: no line about it
        SettingsFixture g;
        g.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::ZoneChanged);
        SettingsOverlay* s = g.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        QVERIFY(!rowNamed(s->currentRows(), "time.before"));
        QVERIFY(rowNamed(s->currentRows(), "time.zonechanged"));
    }

    // ---- the re-read that the window being active again causes (review N1) and a focus that is out of view (N2) ----------------------------------

    // The click that wakes the window reads the clock again; it must not then land on a button and confirm a time nobody has read.
    void aClickThatWakesTheWindowAfterWindowsWasSetAnswersNothing() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        QVERIFY(s->rowsViewport().contains(s->rowRect(QStringLiteral("time.confirm"))));
        port.reading = readingOf(wallAt(3, 0), kDoubtBits, time::TimeQuestion::Confirm);   // wrong 03:00 set in Windows' dialog
        QEvent activate(QEvent::WindowActivate);
        QCoreApplication::sendEvent(&f.win(), &activate);                                  // the click activates the window: the tab reads 03:00
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());   // and the same click reaches the button
        QCOMPARE(port.acks, 0);
        QVERIFY(f.win().toasts()->current());
        QCOMPARE(f.win().toasts()->current()->title, str(Str::TimeMoved));
        f.guardNowMs += kClickGuardMs - 1;
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 0);
        f.key(Qt::Key_Return);   // the keys are held back the same way
        QCOMPARE(port.acks, 0);
        f.guardNowMs += kClickGuardMs - 1;   // a refused press starts the guard again: the second press of a double click that straddles it answers nothing (ruling 890)
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 0);
        f.guardNowMs += kClickGuardMs;       // a whole second without a press: the time on the tab is the time that was read
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 1);
    }

    void anOrdinaryRunningMinuteStartsNoGuard() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        port.reading = readingOf(wallAt(12, 1), kDoubtBits, time::TimeQuestion::Confirm);
        s->refreshClock();   // the minute reading (the window is not activated: an activation always holds the buttons back, ruling 735)
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 1);
    }

    // R1: a double click on the panel's «لا» (or a panel that expires under a press of «نعم») must not land its second press on the tab's own «وقت الشاشة صحيح»
    // beneath it. The proposals' `changed` holds the buttons back every time, though neither the time nor the shape changed.
    void aDoubleClickOnThePanelsButtonConfirmsNothingOnTheTabBeneath_data() {
        QTest::addColumn<bool>("expiry");
        QTest::newRow("a double click on «لا»") << false;
        QTest::newRow("the panel expires under a press of «نعم»") << true;
    }
    void aDoubleClickOnThePanelsButtonConfirmsNothingOnTheTabBeneath() {
        QFETCH(bool, expiry);
        // the case only exists where the panel's button lies over the tab's «وقت الشاشة صحيح»: the sizes below are tried in turn, the first where they overlap
        // runs it (at the default text size, then the others), and a run where none does fails instead of skipping the case for ever
        bool ran = false;
        for (const char* textSize : {"large", "x-large", "normal"}) {
        for (const QSize size : {QSize(1280, 720), QSize(1000, 1000), QSize(1366, 768), QSize(1920, 1080), QSize(800, 1000), QSize(1280, 480), QSize(1280, 400),
                                 QSize(1280, 360), QSize(1280, 330), QSize(1280, 300), QSize(1280, 270)}) {
            if (ran) break;
            SettingsFixture f;
            f.guardRuns = true;
            f.startSettings();
            f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
            f.win().resize(size);
            FakePort port;
            port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
            FakeTime fake;
            fake.changedOnAnswer = true;
            if (expiry) fake.confirmResult = common::Status::failure("time.proposal_expired", "the time shown has changed");
            f.hub->setTimeProposalBackend(&fake);
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->grab();
            TimeProposalInfo info;
            info.id = 9;
            info.ackOnly = true;
            info.expiresInMs = 50000;
            fake.set(info);
            auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
            QVERIFY(p);
            // «لا» is right of the middle and lies over «وقت الشاشة صحيح» (the first half button); «نعم» is left of it and lies over «وقت ويندوز صحيح»
            const QString under = expiry ? QStringLiteral("time.windows") : QStringLiteral("time.confirm");
            const QRect hit = (expiry ? p->applyButtonRect() : p->declineButtonRect()).intersected(s->rowRect(under));
            if (hit.isEmpty()) continue;
            ran = true;
            f.guardNowMs += 5000;   // well past the opening: the panel answers
            QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, hit.center());
            QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, hit.center());   // the second press of the double click falls on the tab
            QCOMPARE(port.acks + port.windows, 0);
            s->grab();   // the frame a person sees before pressing again: the pressed button is scrolled clear of the message now at the foot
            QVERIFY(s->listClip().contains(s->rowRect(under).center()));
            f.guardNowMs += kClickGuardMs;
            QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(under).center());
            QCOMPARE(expiry ? port.windows : port.acks, 1);
            break;
        }
        }
        QVERIFY2(ran, "at no tried window size does the panel's button lie over a button of the tab: the case cannot be built");
    }

    // S1: any card that closes on its first press leaves the second press of the double click to the tab beneath (the USB card's «لا» is one). The overlay manager's
    // closed(id) holds the tab's buttons back for every card at once.
    void aCardThatClosesOnTheFirstPressLeavesNothingToTheSecondOnTheTab() {
        // the card covers the window, so any point is "over" the tab's button: both answers of the two-times tab are tried
        for (const char* id : {"time.windows", "time.confirm"}) {
            SettingsFixture f;
            f.guardRuns = true;
            f.startSettings();
            FakePort port;
            port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->grab();
            const QRect spot = s->rowRect(QString::fromLatin1(id));
            QVERIFY(!spot.isEmpty());
            auto* card = new ClosingCard;
            f.ov().open(card);
            f.guardNowMs += 5000;   // the tab's own guard has long run out
            QTest::mouseClick(card, Qt::LeftButton, Qt::NoModifier, spot.center());   // closes the card
            QVERIFY(!f.ov().isOpen(QStringLiteral("test.card")));
            QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, spot.center());     // the second press of the double click falls on the tab
            QCOMPARE(port.acks + port.windows, 0);
            f.guardNowMs += kClickGuardMs;
            QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, spot.center());
            QCOMPARE(port.acks + port.windows, 1);
        }
    }

    // T1: a toast lies above the tab, closes on one press and is no overlay (the stick's «update is ready», the guard's own refusal): the tab holds its buttons back
    // on the toast's dismissal as well. While it is up the list ends above it, so it lies over no row (held at every tried size); once it leaves, the list is back
    // under the pointer and the second press falls on what stands there. The case is chosen by measuring where the toast lay over one of the tab's answers in
    // that list; none overlapping is a failure.
    void aToastThatClosesOnThePressLeavesNothingToTheSecondOnTheTab_data() {
        QTest::addColumn<QString>("id");
        QTest::newRow("«وقت ويندوز صحيح»") << QStringLiteral("time.windows");
        QTest::newRow("«وقت الشاشة صحيح»") << QStringLiteral("time.confirm");
    }
    void aToastThatClosesOnThePressLeavesNothingToTheSecondOnTheTab() {
        QFETCH(QString, id);
        bool ran = false;   // one per row: each answer is pressed
        for (const char* textSize : {"x-large", "large", "normal"}) {
            for (const QSize size : {QSize(1280, 720), QSize(1000, 1000), QSize(1366, 768), QSize(1920, 1080), QSize(800, 1000), QSize(1280, 480), QSize(1280, 300)}) {
                {
                    SettingsFixture f;
                    f.guardRuns = true;
                    f.startSettings();
                    f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                    f.win().resize(size);
                    FakePort port;
                    port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
                    SettingsOverlay* s = f.openSettings();
                    s->model()->setTimePort(&port);
                    s->setTab(Tab::Time);
                    s->grab();
                    const QRect list = s->listClip();   // as it is with no message, and again once this one has left
                    shell::ToastSpec t;
                    t.key = QStringLiteral("test.toast");
                    t.title = QStringLiteral("تحديث جاهز للتثبيت من العصا");
                    t.hint = QStringLiteral("اضغط هنا ثم أعد تشغيل البرنامج حين يناسبك الوقت");   // two lines: the taller the toast, the likelier it lies over a button
                    t.durationMs = 0;
                    f.win().toasts()->post(t);
                    const QRect toast = f.win().toasts()->geometry();
                    QVERIFY2(!toast.intersects(s->rowsViewport()), qPrintable(QStringLiteral("%1 %2x%3").arg(QLatin1String(textSize)).arg(size.width()).arg(size.height())));
                    const QRect hit = toast.intersected(s->rowRect(id)).intersected(list);
                    if (ran || hit.isEmpty()) continue;
                    ran = true;
                    f.guardNowMs += 5000;   // the tab's own guard has long run out
                    QTest::mouseClick(f.win().toasts(), Qt::LeftButton, Qt::NoModifier, f.win().toasts()->mapFromParent(hit.center()));   // dismisses the toast
                    QVERIFY(!f.win().toasts()->current());
                    QVERIFY(s->listClip().contains(hit.center()));   // the second press does fall on the answer: only the guard stands between it and a confirmation
                    QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, hit.center());   // the second press of the double click falls on the tab
                    QCOMPARE(port.acks + port.windows, 0);
                    f.win().toasts()->dismissCurrent();   // the refusal's own message leaves (on a small screen it is over the whole list); that holds them back too
                    f.guardNowMs += kClickGuardMs;
                    QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, hit.center());
                    QCOMPARE(port.acks + port.windows, 1);
                }
            }
        }
        QVERIFY2(ran, qPrintable(QStringLiteral("at no tried size and text size does the toast lie over ") + id + QStringLiteral(": the case cannot be built")));
    }

    // T1 on the phone's panel: a toast that lies over one of its buttons and closes on the press holds both answers back, «لا» as well.
    void aToastThatClosesOnThePressLeavesNothingToTheSecondOnThePhonesPanel_data() {
        QTest::addColumn<bool>("decline");
        QTest::newRow("«نعم»") << false;
        QTest::newRow("«لا»") << true;
    }
    void aToastThatClosesOnThePressLeavesNothingToTheSecondOnThePhonesPanel() {
        QFETCH(bool, decline);
        bool ran = false;   // one per row: each button is pressed
        for (const char* textSize : {"x-large", "large", "normal"}) {
            for (const QSize size : {QSize(1280, 720), QSize(1000, 1000), QSize(1366, 768), QSize(1920, 1080), QSize(800, 1000), QSize(1280, 480), QSize(1280, 300)}) {
                {
                    if (ran) break;
                    SettingsFixture f;
                    f.guardRuns = true;
                    f.startSettings();
                    f.rt->host().theme.setTextSize(QString::fromLatin1(textSize));
                    f.win().resize(size);
                    FakeTime fake;
                    f.hub->setTimeProposalBackend(&fake);
                    TimeProposalInfo info;
                    info.id = 31;
                    info.expiresInMs = 500000;
                    fake.set(info);
                    auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
                    QVERIFY(p);
                    shell::ToastSpec t;
                    t.key = QStringLiteral("test.toast");
                    t.title = QStringLiteral("تحديث جاهز للتثبيت من العصا");
                    t.hint = QStringLiteral("اضغط هنا ثم أعد تشغيل البرنامج حين يناسبك الوقت");   // two lines: the taller the toast, the likelier it lies over a button
                    t.durationMs = 0;
                    f.win().toasts()->post(t);
                    const QRect button = decline ? p->declineButtonRect() : p->applyButtonRect();
                    const QRect hit = f.win().toasts()->geometry().intersected(button);
                    if (hit.isEmpty()) continue;
                    ran = true;
                    f.guardNowMs += 5000;   // the panel's own guard has long run out
                    QTest::mouseClick(f.win().toasts(), Qt::LeftButton, Qt::NoModifier, f.win().toasts()->mapFromParent(hit.center()));   // dismisses the toast
                    QVERIFY(!f.win().toasts()->current());
                    QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, hit.center());
                    QCOMPARE(fake.confirmed, 0);
                    QCOMPARE(fake.declined, 0);
                    QVERIFY(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
                    f.guardNowMs += kClickGuardMs;
                    QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, hit.center());
                    QCOMPARE(decline ? fake.declined : fake.confirmed, 31);
                }
            }
        }
        QVERIFY2(ran, decline ? "at no tried size and text size does the toast lie over «لا» of the panel: the case cannot be built"
                              : "at no tried size and text size does the toast lie over «نعم» of the panel: the case cannot be built");
    }

    // S3 (ruling 735 on the phone's own panel): the panel stood behind Windows' dialog past its guard; the first click back wakes the window and answers nothing.
    void theFirstClickBackOnThePhonesPanelAnswersNothing() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 21;
        info.expiresInMs = 500000;
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        f.guardNowMs += 40000;   // far past the guard of the opening
        QEvent activate(QEvent::WindowActivate);
        QCoreApplication::sendEvent(&f.win(), &activate);
        QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->applyButtonRect().center());
        QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->declineButtonRect().center());
        QCOMPARE(fake.confirmed, 0);
        QCOMPARE(fake.declined, 0);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        f.guardNowMs += kClickGuardMs;
        QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->applyButtonRect().center());
        QCOMPARE(fake.confirmed, 21);
    }

    void theFirstClickBackOnThePhonesPanelNeverDeclinesEither() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakeTime fake;
        f.hub->setTimeProposalBackend(&fake);
        TimeProposalInfo info;
        info.id = 22;
        info.expiresInMs = 500000;
        fake.set(info);
        auto* p = qobject_cast<TimeConfirmPanel*>(f.ov().find(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        QVERIFY(p);
        f.guardNowMs += 40000;
        QEvent activate(QEvent::WindowActivate);
        QCoreApplication::sendEvent(&f.win(), &activate);
        QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->declineButtonRect().center());
        QCOMPARE(fake.declined, 0);
        QVERIFY(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        f.guardNowMs += kClickGuardMs;
        QTest::mouseClick(p, Qt::LeftButton, Qt::NoModifier, p->declineButtonRect().center());
        QCOMPARE(fake.declined, 22);
    }

    // Ruling 747: a phone asks, the operator answers the time in the settings: the phone's panel goes and the next key answers nothing.
    void answeringTheTimeInTheSettingsTakesThePhonesPanelAway() {
        for (const char* answer : {"time.confirm", "time.windows"}) {
            SettingsFixture f;
            f.startSettings();
            FakePort port;
            port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
            FakeTime fake;
            fake.changedOnAnswer = true;   // as the real backend: declining the question says `changed`
            f.hub->setTimeProposalBackend(&fake);
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            TimeProposalInfo info;
            info.id = 12;
            info.expiresInMs = 50000;
            fake.set(info);
            QVERIFY(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
            s->activateRow(QString::fromLatin1(answer));    // answered in the settings
            QCOMPARE(port.acks + port.windows, 1);
            QCOMPARE(fake.declined, 12);
            QVERIFY2(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)), "the phone's panel is gone");
            f.key(Qt::Key_Return);
            f.key(Qt::Key_Space);
            QCOMPARE(fake.confirmed, 0);                      // the keys after it answered nothing of the phone's
            QCOMPARE(fake.declined, 12);
            QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
        }
    }

    // R4 and ruling 735: a trusted time with one «نعم» is held back after a window activation too, though its button is not an answersTime row.
    void aClickThatWakesTheWindowOnATrustedTimeConfirmsNothing() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), 0, time::TimeQuestion::None);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        QVERIFY(s->rowsViewport().contains(s->rowRect(QStringLiteral("time.confirm"))));
        f.guardNowMs += 30000;
        QEvent activate(QEvent::WindowActivate);
        QCoreApplication::sendEvent(&f.win(), &activate);
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 0);
        QCOMPARE(f.win().toasts()->current()->title, str(Str::TimeMoved));
        s->grab();   // the frame a person sees before pressing again: the pressed button is scrolled clear of the message now at the foot
        QVERIFY(s->listClip().contains(s->rowRect(QStringLiteral("time.confirm")).center()));
        f.guardNowMs += kClickGuardMs;
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 1);
    }

    // Ruling 735, the case it was written for: the clock is set in Windows' dialog, the minute reading behind the dialog already reads it, and the first click back
    // (long after the guard of that reading has run out) only wakes the window.
    void theFirstClickBackFromWindowsDialogNeverAnswersEvenWhenTheWallHadAlreadyReadTheNewTime() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        port.reading = readingOf(wallAt(3, 0), kDoubtBits, time::TimeQuestion::Confirm);   // set in the dialog
        s->refreshClock();                                                                // the minute reading behind the dialog
        f.guardNowMs += 40000;                                                            // the operator reads the dialog; the guard of that reading is long over
        QEvent activate(QEvent::WindowActivate);
        QCoreApplication::sendEvent(&f.win(), &activate);                                 // the click back wakes the window ...
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());   // ... and is the same click
        QCOMPARE(port.acks, 0);
        f.guardNowMs += kClickGuardMs;
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 1);
    }

    // R5: a time that passes midnight takes the date line away (and may change the form that fits) with no change of shape; the buttons move, so they are held back.
    void aDateLineThatGoesWhenOneTimePassesMidnightHoldsTheButtonsBack() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakePort port;
        const common::CivilDateTime late{{2025, 10, 9}, 23, 59, 0};
        port.reading = readingOf(late, kDoubtBits, time::TimeQuestion::Confirm, late);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        QVERIFY(rowNamed(s->currentRows(), "time.date"));
        port.reading = readingOf(common::CivilDateTime{{2025, 10, 10}, 0, 0, 0}, kDoubtBits, time::TimeQuestion::Confirm, late);   // the wall's minute turned; Windows' has not yet
        s->refreshClock();
        QVERIFY2(!rowNamed(s->currentRows(), "time.date"), "the two times are on different days now: each carries its date");
        s->grab();
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 0);
        f.guardNowMs += kClickGuardMs;
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 1);
    }

    // A screen that changes shape under an open tab (the minute reading brings a question, a proposal ends) holds the buttons back the same way.
    void aScreenThatChangesShapeHoldsTheButtonsBackForAMoment() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), 0, time::TimeQuestion::None);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm);
        s->refreshClock();
        s->grab();
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 0);
        f.guardNowMs += kClickGuardMs;
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 1);
    }

    // The re-read inside the call (the model finds the clock moved when the button is pressed) shows the new time on the screen; a second click at once, such as
    // the second of a double-click, must not confirm it.
    void aSecondClickRightAfterARefusedAnswerConfirmsNothing() {
        SettingsFixture f;
        f.guardRuns = true;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        port.reading = readingOf(wallAt(3, 0), kDoubtBits, time::TimeQuestion::Confirm);   // set in Windows' dialog, no window activation seen
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 0);
        f.guardNowMs += kClickGuardMs;
        QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QStringLiteral("time.confirm")).center());
        QCOMPARE(port.acks, 1);
    }

    // N2: the zone warning appearing under an open Doubt moves the buttons (a step and a line come in above them): the focus goes back to the safe answer.
    void aZoneWarningThatAppearsDuringADoubtTakesTheFocusOffTheConfirmingButton() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->focusRow(QStringLiteral("time.confirm"));
        s->grab();
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.confirm"));
        port.reading = readingOf(wallAt(12, 0), kDoubtBits | time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::Confirm);
        QEvent activate(QEvent::WindowActivate);
        QCoreApplication::sendEvent(&f.win(), &activate);
        QVERIFY(s->focusedRowId() != QStringLiteral("time.confirm"));
        f.key(Qt::Key_Return);
        QCOMPARE(port.acks, 0);
    }

    // N2: Enter on a confirming button that is not fully in view (the wheel moved the list) scrolls to it and answers nothing; the next one answers.
    void enterOnAConfirmingButtonOutOfViewOnlyScrollsToIt() {
        SettingsFixture f;
        f.startSettings();
        f.win().resize(1280, 120);   // the screen unit has a floor of 0.4 (tokens.cpp): only a window this low is shorter than the design height
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->focusRow(QStringLiteral("time.confirm"));
        s->grab();
        QWheelEvent wheel(QPointF(20, 200), QPointF(20, 200), QPoint(), QPoint(0, 4000), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(s, &wheel);   // the list is scrolled away from the focused button
        s->grab();
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.confirm"));
        QVERIFY2(!s->rowsViewport().contains(s->rowRect(QStringLiteral("time.confirm"))), "the window is too short for the button: this is the case under test");
        f.key(Qt::Key_Return);
        QCOMPARE(port.acks, 0);
        s->grab();
        QVERIFY(s->rowsViewport().contains(s->rowRect(QStringLiteral("time.confirm"))));
        f.key(Qt::Key_Return);
        QCOMPARE(port.acks, 1);
    }

    // Ruling 691: when the default answer sits below the view (a window too short for the screen), the tab still opens at its top, with the question in
    // view: the list scrolls to a control when the focus MOVES, not when it is first given.
    void aTabThatOpensOnAControlBelowTheViewStaysAtItsTop() {
        SettingsFixture f;
        f.startSettings();
        f.win().resize(1280, 200);   // the screen unit has a floor of 0.4 (tokens.cpp): only a window this low is shorter than the design height
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        QCOMPARE(s->scrollOffset(), 0);
        QVERIFY(s->rowsViewport().contains(s->rowRect(QStringLiteral("time.question")).topLeft()));
        QVERIFY2(!s->rowsViewport().contains(s->rowRect(QStringLiteral("time.no"))), "the window is too short for the third answer: this is the case under test");
        f.key(Qt::Key_Up);   // a move of the focus brings the control it lands on into view
        s->grab();
        QVERIFY(s->rowsViewport().contains(s->rowRect(QStringLiteral("time.windows"))));
    }

    // Ruling 686: on the two-times screen the date is visible once at every size when the days are equal, and with each time when they differ.
    void theTwoTimesScreenShowsTheDateOnceWhenTheDaysAreEqual() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        QVector<Row> rows = s->currentRows();
        const QString date = s->model()->clockDateText(wallAt(12, 0));
        int shown = 0;
        for (const Row& r : rows)
            for (const QString& t : {r.label, r.hint, r.value}) shown += (t == date);
        QCOMPARE(shown, 1);
        QCOMPARE(rowNamed(rows, "time.date")->hint, date);
        QStringList order;
        for (const Row& r : rows) order << r.id;
        QVERIFY(order.indexOf(QStringLiteral("time.question")) < order.indexOf(QStringLiteral("time.date")));
        QVERIFY(order.indexOf(QStringLiteral("time.date")) < order.indexOf(QStringLiteral("time.clock")));
        QVERIFY(rowNamed(rows, "time.clock")->label.isEmpty() && rowNamed(rows, "time.windowsclock")->label.isEmpty());
        // two days: each time has its own date and there is no separate line
        port.reading = readingOf(wallAt(23, 50), kDoubtBits, time::TimeQuestion::Confirm, common::CivilDateTime{{2025, 10, 10}, 0, 30, 0});
        s->refreshClock();
        rows = s->currentRows();
        QVERIFY(!rowNamed(rows, "time.date"));
        QVERIFY(!rowNamed(rows, "time.clock")->label.isEmpty() && !rowNamed(rows, "time.windowsclock")->label.isEmpty());
        QVERIFY(rowNamed(rows, "time.clock")->label != rowNamed(rows, "time.windowsclock")->label);
    }

    // Ruling 685: the steps name the phone page's own button as it is on the page (remote/web/index.html: «اقتراح وقت هذا الجوال»), and the zone step
    // quotes no Windows button.
    void theStepsNameTheRealButtonOfThePhonePageAndQuoteNoWindowsButton() {
        // the label is read from the phone page itself, not typed here a second time: when the page's button is renamed this test says so
        QFile page(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/web/index.html"));
        QVERIFY2(page.open(QIODevice::ReadOnly), "remote/web/index.html is not readable from the test");
        const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("<button id=\"time-sync\"[^>]*>([^<]+)</button>")).match(QString::fromUtf8(page.readAll()));
        QVERIFY2(m.hasMatch(), "the phone page has no button with id time-sync");
        QVERIFY(str(Str::TimeStepPhone).contains(QStringLiteral("«") + m.captured(1).trimmed() + QStringLiteral("»")));
        QVERIFY(!str(Str::TimeStepPhone).contains(QStringLiteral("مئذنة")));
        QVERIFY(!str(Str::TimeStepZone).contains(QStringLiteral("«")));
        QVERIFY(str(Str::TimeOpenFailed).endsWith(QLatin1Char('.')));
    }

    // Ruling 151 for every state: Enter, Enter and Space on a tab that has just opened confirm nothing, whichever screen the reading gives.
    void noStateOpensOnAButtonThatConfirmsATime() {
        struct Case {
            const char* name;
            unsigned warnings;
            time::TimeQuestion question;
            bool windows;
        };
        const Case cases[] = {
            {"doubt-one", kDoubtBits, time::TimeQuestion::Confirm, false},
            {"doubt-two", kDoubtBits, time::TimeQuestion::Confirm, true},
            {"zonechanged-one", kDoubtBits, time::TimeQuestion::ZoneChanged, false},
            {"zonechanged-two", kDoubtBits, time::TimeQuestion::ZoneChanged, true},
            {"unset-one", time::kTimeWarningBeforeBuild, time::TimeQuestion::BeforeBuild, false},
            {"unset-two", time::kTimeWarningBeforeBuild, time::TimeQuestion::BeforeBuild, true},
            {"zone-one", time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::None, false},
            {"zone-two", time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::None, true},
            {"trusted-two", 0, time::TimeQuestion::None, true},
        };
        for (const Case& c : cases) {
            SettingsFixture f;
            f.startSettings();
            FakePort port;
            port.reading = readingOf(wallAt(12, 0), c.warnings, c.question, wallIf(c.windows, 12, 40));
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            const QString focused = s->focusedRowId();
            QVERIFY2(focused != QLatin1String("time.confirm") && focused != QLatin1String("time.windows"), c.name);
            f.key(Qt::Key_Return);
            f.key(Qt::Key_Enter);
            f.key(Qt::Key_Space);
            QVERIFY2(port.acks == 0 && port.windows == 0 && port.saved.isEmpty(), c.name);
            f.ov().forceClose(QString::fromLatin1(dialog_ids::kTimeSet));   // Enter opens it where the time is not set
        }
    }

    void aScreenThatChangesUnderAnOpenTabTakesTheFocusOffTheButtonsThatConfirm() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), 0, time::TimeQuestion::None);   // a good clock: «نعم» is the one button, as it has always been
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.confirm"));
        port.reading = readingOf(wallAt(12, 1), 0, time::TimeQuestion::None, wallAt(12, 30));   // the minute reading: one time becomes two
        s->refreshClock();
        QVERIFY(rowNamed(s->currentRows(), "time.windows"));
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        f.key(Qt::Key_Return);
        QCOMPARE(port.acks + port.windows, 0);
        port.reading = readingOf(wallAt(12, 2), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 31));   // a question comes up over the same two times
        s->refreshClock();
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        f.key(Qt::Key_Space);
        QCOMPARE(port.acks + port.windows, 0);
    }

    void anAnswerIsRefusedWhenTheTimeUnderTheButtonsMovedSinceItWasRead() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        port.reading = readingOf(wallAt(12, 1), kDoubtBits, time::TimeQuestion::Confirm, wallAt(13, 10));   // Windows' clock was set in the dialog meanwhile
        s->activateRow(QStringLiteral("time.windows"));
        QCOMPARE(port.windows, 0);
        QCOMPARE(f.win().toasts()->current()->title, str(Str::TimeMoved));
        QCOMPARE(s->model()->clockView()->windowsWall->hour, 13);   // the screen reads again, and the operator chooses again
        s->activateRow(QStringLiteral("time.confirm"));
        QCOMPARE(port.acks, 1);
    }

    // The reviewer's B1. In core the wall is Windows plus the correction, so setting Windows' clock moves BOTH times by the same amount and the gap
    // between them stays: a guard that looked only at the gap confirmed a time that was never read. Real TimeSource, a correction in force.
    void anAnswerIsRefusedWhenWindowsWasSetAndBothTimesMovedTogether() {
        for (const char* answer : {"time.confirm", "time.windows"}) {
            SettingsFixture f;
            f.startSettings();
            time::MemoryTimeStore store;
            time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
            f.rt->host().setTimeSource(&ts);
            const common::UtcMs now = f.clock.read().utc;
            const time::TimeProposal p = ts.proposeFromPhone(common::plusMs(now, 10 * common::kMsPerMinute));
            QVERIFY(ts.confirmProposal(p.id).ok());
            store.setLastSeen(common::UtcMs{now.ms + 6 * 3600LL * 1000});   // a doubt: the question is up, and the correction makes the two times differ
            SettingsOverlay* s = f.openSettings();
            s->setTab(Tab::Time);
            QVERIFY(s->model()->clockView()->windowsWall.has_value());
            QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::Confirm);
            // somebody sets Windows' clock an hour forward in its dialog: wall and Windows both move, the gap does not
            f.clock.setUtc(common::plusMs(now, 60 * common::kMsPerMinute));
            const std::int64_t lastSeen = store.lastSeen()->ms;
            s->activateRow(QString::fromLatin1(answer));
            QCOMPARE(f.win().toasts()->current()->title, str(Str::TimeMoved));
            QVERIFY2(store.lastSeen()->ms >= lastSeen, "nothing was confirmed");
            QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::Confirm);   // the question is still up, on the time as it is now
        }
    }

    // The reviewer's B2: after a refused answer the focus leaves the button, so a second Enter or a held key confirms nothing.
    void aSecondEnterAfterARefusedAnswerConfirmsNothing() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->focusRow(QStringLiteral("time.confirm"));
        port.reading = readingOf(wallAt(13, 10), kDoubtBits, time::TimeQuestion::Confirm, wallAt(13, 50));   // the clock was set meanwhile
        f.key(Qt::Key_Return);
        QCOMPARE(port.acks + port.windows, 0);
        QVERIFY2(s->focusedRowId() != QStringLiteral("time.confirm") && s->focusedRowId() != QStringLiteral("time.windows"), "the focus left the button");
        f.key(Qt::Key_Return);
        QCOMPARE(port.acks + port.windows, 0);   // the second Enter acted on the safe button
    }

    void aClockSetUnderAnOpenTabTakesTheFocusOffTheButtonsThatConfirmEvenWithTheSameScreen() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->focusRow(QStringLiteral("time.confirm"));
        port.reading = readingOf(wallAt(15, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(15, 40));   // same shape, another time
        s->refreshClock();
        QVERIFY(s->focusedRowId() != QStringLiteral("time.confirm"));
        // the minute that merely passed leaves the focus where the operator put it
        s->focusRow(QStringLiteral("time.confirm"));
        port.reading = readingOf(wallAt(15, 1), kDoubtBits, time::TimeQuestion::Confirm, wallAt(15, 41));
        s->refreshClock();
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.confirm"));
    }

    void theConfirmedToastIsSaidOnlyWhenTheReadingAfterTheAnswerHasNoWarning() {
        for (const bool stillWarned : {true, false}) {
            SettingsFixture f;
            f.startSettings();
            FakePort port;
            port.reading = readingOf(wallAt(12, 0), kDoubtBits | time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::Confirm, wallAt(12, 40));
            port.afterAnswer = readingOf(wallAt(12, 40), stillWarned ? time::kTimeWarningOsOffsetDisagrees : 0u, time::TimeQuestion::None);
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->activateRow(QStringLiteral("time.windows"));
            QCOMPARE(port.windows, 1);
            const shell::ToastSpec* t = f.win().toasts()->current();
            QVERIFY(t);
            QCOMPARE(t->title, stillWarned ? str(Str::TimeStillZone) : str(Str::TimeConfirmedToast));
        }
    }

    // ---- ruling 151: a suspect clock asks "no" first ----------------------------------------------------------------------------------

    void aSuspectClockStartsOnTheNoButtonAndEnterNeverConfirmsTheClock() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        const common::UtcMs ahead{f.clock.read().utc.ms + 3 * 3600LL * 1000};
        store.setLastSeen(ahead);   // a time already shown that lies ahead of this clock: the clock is suspect
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        f.guardRuns = true;
        f.key(Qt::Key_Return);   // the freshly opened tab: Enter is "no", which goes to the first step, and the same press does not press that one
        f.key(Qt::Key_Enter);
        f.key(Qt::Key_Space);
        QCOMPARE(store.lastSeen()->ms, ahead.ms);   // acknowledgeClock() would have replaced it with now
        bool warned = false, step2 = false;
        for (const Row& r : s->currentRows()) {
            warned = warned || r.id == QLatin1String("time.warn");
            step2 = step2 || r.id == QLatin1String("time.open");
        }
        QVERIFY2(warned, "the warning is still there");
        QVERIFY2(step2, "«no» shows the rest of the steps in place");
        QVERIFY(!f.win().toasts()->isShowing());
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.set"));
        QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeSet)));
        f.guardNowMs += kClickGuardMs;
        // «yes» needs a deliberate move: back to the answers, the arrow towards it, then Enter
        s->focusRow(QStringLiteral("time.no"));
        f.key(Qt::Key_Left);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.confirm"));
        f.key(Qt::Key_Right);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        f.key(Qt::Key_Left);
        s->grab();   // the list goes to the button first
        f.key(Qt::Key_Return);
        QCOMPARE(store.lastSeen()->ms, f.clock.read().utc.ms);
    }

    void aClockThatTurnsSuspectWhileTheTabIsOpenMovesTheFocusOffYes() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.confirm"));   // a good clock: «yes» is the only button
        store.setLastSeen(common::UtcMs{f.clock.read().utc.ms + 3 * 3600LL * 1000});
        s->refreshClock();                                               // the minute reading finds the clock wrong
        s->grab();
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        f.key(Qt::Key_Return);
        QVERIFY(store.lastSeen()->ms > f.clock.read().utc.ms);           // nothing was confirmed
    }

    void everyKeyNameInTheTimeTextsIsInTheFormOfRuling154() {   // «زر الإدخال (Enter)», never a bare Latin key name
        for (Str k : {Str::TimeOpenNote})
            QVERIFY2(str(k).contains(QStringLiteral("زر الإدخال (Enter)")) && !str(k).contains(QStringLiteral(" Enter")), qPrintable(str(k)));
    }

    // M-G5 Phase 3: the typed steps of the old tab are gone as steps (TimeFixSteps, TimeFixStep1, TimeFixStep2 no longer exist: this file would not
    // compile); what is left of them is the fallback under the launcher button (ruling 379), once.
    void theTypedWindowsSearchStepsSurviveOnlyAsTheFallbackUnderTheLauncher() {
        int typed = 0;
        for (const QString& t : allStrings())
            if (t.contains(QStringLiteral("اكتب «التاريخ والوقت»"))) ++typed;
        QCOMPARE(typed, 1);
        QVERIFY(str(Str::TimeOpenNote).contains(QStringLiteral("اكتب «التاريخ والوقت»")));
    }

    void theSuspectTimeTabIsDrawnInTheBundledFontOnly() {   // ruling 206: no system font, whatever the row says
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        s->model()->showClockFix();
        QVector<Row> rows = s->model()->rows(Tab::Time);
        QVERIFY(!rows.isEmpty());
        for (Str k : {Str::TimeOpenNote, Str::TimeStepPhone, Str::TimeStepZone, Str::TimeBattery, Str::TimeThenYes, Str::TimeFixHeader, Str::TimeQuestion, Str::TimeYes, Str::TimeNo, Str::TimeWhich, Str::TimeKeepWall, Str::TimeTakeWindows, Str::TimeNeither, Str::TimeBeforeChange, Str::TimeZoneChanged}) rows.push_back(Row{QStringLiteral("x"), RowKind::Info, str(k), QString(), QString()});
        for (const Row& r : rows)
            for (const QString& t : {r.label, r.value, r.hint})
                for (int px : {28, 32, 40}) {
                    if (t.isEmpty()) continue;
                    const text::LaidText laid = text::layoutText(t, text::uiStyle(px), 4000);
                    QVERIFY2(laid.stats().missing == 0, qPrintable(t));
                    QVERIFY2(laid.stats().families == QSet<QString>{QString::fromLatin1(theme::kUiFamily)}, qPrintable(t + QLatin1Char(' ') + QStringList(laid.stats().families.values()).join(QLatin1Char(','))));
                }
    }

    // 706: what yields is chosen in rows, level by level, and only where it applies: the one-row form only for two times, the one-line zone name only while a
    // time question is open (a zone warning alone keeps its sentence).
    void theLevelsOfTheTimeTabChangeOnlyTheRowsTheyAreMeantFor() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
        FakePort port;
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        port.reading = fitReading(FitVariant::ZoneWarning, true, true);
        s->setTab(Tab::Time);
        for (const int level : {0, 1}) {
            const QVector<Row> rows = s->model()->rows(Tab::Time, level);
            QVERIFY(!rowNamed(rows, "time.no")->third && rowNamed(rows, "time.confirm")->half);
            QCOMPARE(rowNamed(rows, "time.zone")->hint, str(Str::TimeWarnZone));
        }
        QVector<Row> rows = s->model()->rows(Tab::Time, 2);
        for (const char* id : {"time.confirm", "time.windows", "time.no"}) QVERIFY2(rowNamed(rows, id)->third && !rowNamed(rows, id)->half, id);
        QCOMPARE(rowNamed(rows, "time.zone")->hint, str(Str::TimeWarnZone));   // (c) is not applied yet
        // consultation 5 amends 706 (c) and 736 (c2): under an open question the zone sentence and the time before the change stand under the answers, so the
        // sentence keeps its full form and the line its place at every level
        auto indexOf = [](const QVector<Row>& rs, const char* id) {
            for (int i = 0; i < rs.size(); ++i)
                if (rs[i].id == QLatin1String(id)) return i;
            return -1;
        };
        rows = s->model()->rows(Tab::Time, 3);
        QCOMPARE(rowNamed(rows, "time.zone")->hint, str(Str::TimeWarnZone));
        QVERIFY(indexOf(rows, "time.zone") > indexOf(rows, "time.no"));
        QVERIFY(indexOf(rows, "time.fix") > indexOf(rows, "time.zone"));
        port.reading = fitReading(FitVariant::ZoneChangedWithBefore, true, true);
        s->model()->refreshClock();
        for (int level = 0; level <= 4; ++level) {
            const QVector<Row> at = s->model()->rows(Tab::Time, level);
            QVERIFY(indexOf(at, "time.question") >= 0 && indexOf(at, "time.question") < indexOf(at, "time.clock"));
            QVERIFY(indexOf(at, "time.no") > indexOf(at, "time.clock"));
            QVERIFY(indexOf(at, "time.zonechanged") > indexOf(at, "time.no"));
            QVERIFY(indexOf(at, "time.before") > indexOf(at, "time.zonechanged"));
            QVERIFY(rowNamed(at, "time.question")->lead);
        }
        // one time: date and time, the question, the answers, then the zone sentence
        port.reading = fitReading(FitVariant::ZoneWarning, false, true);
        s->model()->refreshClock();
        rows = s->model()->rows(Tab::Time, 0);
        QVERIFY(indexOf(rows, "time.clock") >= 0 && indexOf(rows, "time.clock") < indexOf(rows, "time.question"));
        QVERIFY(indexOf(rows, "time.question") < indexOf(rows, "time.no"));
        QVERIFY(indexOf(rows, "time.no") < indexOf(rows, "time.confirm"));
        QVERIFY(indexOf(rows, "time.confirm") < indexOf(rows, "time.zone"));
        port.reading = fitReading(FitVariant::ZoneWarning, true, true);
        s->model()->refreshClock();
        // a zone warning with no question open keeps the sentence at every level, and one time has no one-row form
        port.reading = readingOf(wallAt(12, 0), time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::None);
        s->model()->refreshClock();
        QCOMPARE(rowNamed(s->model()->rows(Tab::Time, 3), "time.zone")->hint, str(Str::TimeWarnZone));
        port.reading = fitReading(FitVariant::Plain, false, true);
        s->model()->refreshClock();
        rows = s->model()->rows(Tab::Time, 3);
        QVERIFY(!rowNamed(rows, "time.no")->third && rowNamed(rows, "time.no")->half);
        // what lies in view by ruling 691 is marked, and the first step only counts at normal and large text
        QCOMPARE(rowNamed(rows, "time.question")->essential, 1);
        QCOMPARE(rowNamed(rows, "time.set")->essential, 2);   // the first step (1.0.6, E-1b)
        QCOMPARE(rowNamed(rows, "time.fix")->essential, 0);
    }

    // 706 b: the one-row form keeps the default focus on «كلاهما خاطئ» and the arrow keys follow the row, right to left; the labels are the long ones where
    // they fit and the short ones (the same answer without its last word) where they do not.
    void theThreeAnswersInOneRowFollowTheArrowKeysRightToLeftAndUseTheLabelThatFits() {
        SettingsFixture f;
        f.startSettings();
        f.win().resize(1280, 240);   // low enough that the screen has to yield through (b) whatever the layout of the day
        f.rt->host().theme.setTextSize(QStringLiteral("x-large"));
        FakePort port;
        port.reading = fitReading(FitVariant::ZoneWarning, true, true);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        s->grab();
        QVERIFY2(s->fitLevel() >= 2, qPrintable(fitReport(s, QStringLiteral("the one-row form was expected"))));
        const QVector<Row> rows = s->currentRows();
        for (const char* id : {"time.confirm", "time.windows", "time.no"}) QVERIFY(rowNamed(rows, id)->third);
        QCOMPARE(rowNamed(rows, "time.confirm")->shortLabel, str(Str::TimeKeepWallShort));
        QCOMPARE(rowNamed(rows, "time.windows")->shortLabel, str(Str::TimeTakeWindowsShort));
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        f.key(Qt::Key_Right);   // right = towards the start of the row (the first answer, at the right)
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.windows"));
        f.key(Qt::Key_Right);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.confirm"));
        f.key(Qt::Key_Left);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.windows"));
        f.key(Qt::Key_Left);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.no"));
        QVERIFY(str(Str::TimeKeepWall).startsWith(str(Str::TimeKeepWallShort)));   // the short label is the long one without its last word
        QVERIFY(str(Str::TimeTakeWindows).startsWith(str(Str::TimeTakeWindowsShort)));
    }

    // R9: each of the three buttons of the one-row form answers to a click on itself and only on itself.
    void eachButtonOfTheOneRowFormAnswersToAClickOnItself() {
        for (const char* clicked : {"time.confirm", "time.windows", "time.no"}) {
            SettingsFixture f;
            f.startSettings();
            f.win().resize(1280, 240);
            f.rt->host().theme.setTextSize(QStringLiteral("x-large"));
            FakePort port;
            port.reading = fitReading(FitVariant::Plain, true, true);
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            QVERIFY2(s->fitLevel() >= 2, qPrintable(fitReport(s, QStringLiteral("the one-row form was expected"))));
            s->focusRow(QString::fromLatin1(clicked));
            s->grab();   // scrolled to it: the whole button is in view
            QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(QString::fromLatin1(clicked)).center());
            QCOMPARE(port.acks, QByteArray(clicked) == "time.confirm" ? 1 : 0);
            QCOMPARE(port.windows, QByteArray(clicked) == "time.windows" ? 1 : 0);
            if (QByteArray(clicked) == "time.no") QCOMPARE(s->focusedRowId(), QStringLiteral("time.set"));   // nothing is confirmed; the first step has the focus
        }
    }

    /// «لا»: the first step of the state is in view with the focus on its control, at the smallest window and the largest text too, and the same press does not
    /// press it. Under a zone warning the first step is the zone's, in words, and its control is Windows' own dialog, not the button above it.
    void afterNoTheFirstStepIsInViewAndNotPressed() {
        for (const FitVariant variant : {FitVariant::Plain, FitVariant::ZoneWarning})
            for (const bool twoTimes : {false, true})
                for (const char* text : {"normal", "x-large"}) {
                    const bool zone = variant == FitVariant::ZoneWarning;
                    const QString where = fitWhere(variant, twoTimes, QSize(1280, 720), text);
                    SettingsFixture f;
                    f.startSettings();   // no paired phone: no word of one
                    f.win().resize(1280, 720);
                    f.rt->host().theme.setTextSize(QString::fromLatin1(text));
                    int launched = 0;
                    f.hub->services.openWindowsTime = [&launched] { ++launched; return true; };
                    FakePort port;
                    port.reading = fitReading(variant, twoTimes, true);
                    SettingsOverlay* s = f.openSettings();
                    s->model()->setTimePort(&port);
                    s->setTab(Tab::Time);
                    s->grab();
                    f.guardRuns = true;
                    f.guardNowMs += kClickGuardMs;
                    const QPoint at = s->rowRect(QStringLiteral("time.no")).center();
                    QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, at);
                    s->grab();
                    const QString control = zone ? QStringLiteral("time.open") : QStringLiteral("time.set");
                    QVERIFY2(s->focusedRowId() == control, qPrintable(fitReport(s, where)));
                    const QRect step = s->rowRect(zone ? QStringLiteral("time.fix") : control);
                    QVERIFY2(!step.isEmpty() && s->rowsViewport().contains(step), qPrintable(fitReport(s, where)));
                    const QString mark = markProblem(s);
                    QVERIFY2(mark.isEmpty(), qPrintable(fitReport(s, where) + mark));
                    QTest::mouseDClick(s, Qt::LeftButton, Qt::NoModifier, at);   // the second press, wherever the list has gone
                    QCOMPARE(s->focusedRowId(), control);   // it takes the focus nowhere, to «نعم» least of all
                    QTest::mouseClick(s, Qt::LeftButton, Qt::NoModifier, s->rowRect(control).center());
                    s->activateRow(control);
                    QCOMPARE(launched, 0);
                    QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeSet)));
                    QCOMPARE(port.acks + port.windows, 0);
                    f.guardNowMs += kClickGuardMs;
                    emit f.rt->host().toasts().dismissed(QString());   // the guard of the answers starts again; the steps are held from «لا» only
                    s->activateRow(control);
                    QCOMPARE(launched, zone ? 1 : 0);
                    QCOMPARE(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeSet)), !zone);
                }
    }

    // ---- ruling 155: one name for the PIN, no PNG / GPS in what the operator reads ---------------------------------------------------------

    void thePinHasOneNameAndNoLatinAbbreviationReachesTheOperator() {
        QCOMPARE(str(Str::PinHeader), QStringLiteral("الرقم السري"));
        for (Str s : {Str::GateText, Str::PinSetAction, Str::PinChangeAction, Str::PinClearAction, Str::PinHint, Str::FlowCurrentText, Str::FlowConfirmTitle,
                      Str::FlowSetDone, Str::FlowClearedDone, Str::FlowClearText})
            QVERIFY2(str(s).contains(QStringLiteral("الرقم السري")), qPrintable(str(s)));
        for (const QString& t : allStrings()) {
            QVERIFY2(!t.contains(QLatin1String("PIN")) && !t.contains(QLatin1String("PNG")) && !t.contains(QLatin1String("GPS")), qPrintable(t));
            QVERIFY2(!t.contains(QStringLiteral("رمز PIN")) && !t.contains(QStringLiteral("رمز الحماية")), qPrintable(t));
        }
    }

    // ---- ruling 171: the file chooser lists local drives only ----------------------------------------------------------------------------

    void theFileChooserSkipsNetworkAndDiscDrivesWithoutTouchingThem() {
        QVERIFY(isLocalDriveType(2));    // DRIVE_REMOVABLE
        QVERIFY(isLocalDriveType(3));    // DRIVE_FIXED
        for (unsigned t : {0u, 1u, 4u, 5u, 6u, 99u}) QVERIFY2(!isLocalDriveType(t), qPrintable(QString::number(t)));   // unknown, no root, remote, cd-rom, ram disk
        for (const char* fs : {"nfs", "NFS4", "cifs", "smb3", "fuse.sshfs", "9p"}) QVERIFY2(isNetworkFileSystem(QString::fromLatin1(fs)), fs);
        for (const char* fs : {"ext4", "vfat", "ntfs", "exfat", "btrfs", "tmpfs"}) QVERIFY2(!isNetworkFileSystem(QString::fromLatin1(fs)), fs);
        // and whatever the machine has, the roots listed never include a network file system (no call here waits for a drive: no thread needed)
        const QStringList roots = defaultFileRoots();
        for (const QString& r : roots) QVERIFY2(!isNetworkFileSystem(QStorageInfo(r).fileSystemType()), qPrintable(r));
    }

    void timeTabWithoutAClockSaysSoAndNeverCrashes() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        bool none = false, confirm = false;
        for (const Row& r : s->currentRows()) {
            none = none || r.id == QLatin1String("time.none");
            confirm = confirm || r.id == QLatin1String("time.confirm");
        }
        QVERIFY(none && !confirm);
        s->activateRow(QStringLiteral("time.confirm"));   // nothing to do, nothing breaks
        s->grab();
    }

    void downArrowPastTheLastButtonScrollsToTheStepsAndUpComesBack() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        s->grab();
        QCOMPARE(s->scrollOffset(), 0);   // the clock, the question and the yes button are all in view when the tab opens
        f.key(Qt::Key_Down);               // the launcher button is the next control, and the time set here the last, under the note
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.open"));
        f.key(Qt::Key_Down);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.set"));
        s->grab();
        QVERIFY2(s->scrollOffset() > 0 || s->rowsViewport().contains(s->rowRect(QStringLiteral("time.fix"))), "the steps are reached with the arrow keys");
        f.key(Qt::Key_Up);
        f.key(Qt::Key_Up);
        f.key(Qt::Key_Up);
        s->grab();
        QCOMPARE(s->scrollOffset(), 0);
    }

    // Ruling 602 (639): the one place a tab opens on «نعم، صحيحان» is a TRUSTED time with NOTHING in question and one time only, as it always has. Every
    // other state is in noStateOpensOnAButtonThatConfirmsATime(); a second «نعم» that opened focused would fail there.
    void onlyATrustedTabWithNothingInQuestionMayOpenOnYes() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), 0, time::TimeQuestion::None);
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Trusted);
        QCOMPARE(s->model()->clockView()->question, time::TimeQuestion::None);
        QVERIFY(!s->model()->clockView()->windowsWall.has_value());
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.confirm"));
    }

    void timeTabHasTheWayToFixTheWindowsClockAsAButtonAndTheTypedStepsBeneathIt() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        // no clock at all: the tab says so and shows nothing to confirm
        QVERIFY(rowNamed(s->currentRows(), "time.none"));
        QVERIFY(!rowNamed(s->currentRows(), "time.confirm"));
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        s->refreshClock();
        QVERIFY(rowNamed(s->currentRows(), "time.open") && !rowNamed(s->currentRows(), "time.fix2"));   // the typed steps come with the press (finding 19)
        s->activateRow(QStringLiteral("time.open"));
        const QVector<Row> rows = s->currentRows();
        QCOMPARE(rowNamed(rows, "time.fix")->hint, str(Str::TimeStepPhone));
        QCOMPARE(rowNamed(rows, "time.open")->label, str(Str::TimeOpen));
        QCOMPARE(rowNamed(rows, "time.open")->kind, RowKind::Action);
        QCOMPARE(rowNamed(rows, "time.fix2")->hint, str(Str::TimeOpenNote));
        int iFix = -1, iOpen = -1, iNote = -1;
        for (int i = 0; i < rows.size(); ++i) {
            if (rows[i].id == QLatin1String("time.fix")) iFix = i;
            if (rows[i].id == QLatin1String("time.open")) iOpen = i;
            if (rows[i].id == QLatin1String("time.fix2")) iNote = i;
        }
        QVERIFY2(iFix < iOpen && iOpen < iNote, "the note with the typed steps is under the button");
        // the steps are in view under a heading of their own: the question asks and gives no order about the keys (ruling 894)
        QCOMPARE(rowNamed(rows, "time.question")->hint, str(Str::TimeQuestion));
        QVERIFY(!str(Str::TimeQuestion).contains(QStringLiteral("السهم")));
    }

    // ---- M-G5 Phase 3, B: the rows by state, and the launcher behind its seam ------------------------------------------------------------------

    void aDateBeforeTheBuildShowsTheBatteryHintThePhoneStepAndTheLauncherAndCallsTheSeamOnce() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
        int launches = 0;
        f.hub->services.openWindowsTime = [&launches] {
            ++launches;
            return true;
        };
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2026, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        const QVector<Row> rows = s->currentRows();
        QCOMPARE(rowNamed(rows, "time.battery")->hint, str(Str::TimeBattery));
        QCOMPARE(rowNamed(rows, "time.fix")->hint, str(Str::TimeStepPhone));
        QVERIFY(rowNamed(rows, "time.open") && !rowNamed(rows, "time.fix2"));
        QVERIFY(!rowNamed(rows, "time.confirm") && !rowNamed(rows, "time.no") && !rowNamed(rows, "time.fix3"));
        QCOMPARE(launches, 0);
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.set"));   // the way that needs neither a phone nor Windows
        s->activateRow(QStringLiteral("time.open"));
        QCOMPARE(launches, 1);
        QVERIFY2(!f.win().toasts()->isShowing(), "a launched dialog needs no message");
        QCOMPARE(rowNamed(s->currentRows(), "time.fix2")->hint, str(Str::TimeOpenNote));   // on every press: a window that silently did not open is not known
        QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Unset);   // and nothing was confirmed
    }

    // ---- 1.0.6: E-1a, E-5 and the battery line --------------------------------------------------------------------------------------------------

    /// E-1a: while the clock is not set, F3 opens on «الوقت», the one tab that mends it, and Enter there confirms no time (Windows' own time is offered in this
    /// state, and its button never has the focus). Before the change: it opened on «الأساسية».
    void settingsOpensOnTheTimeTabWhileTheClockIsUnset() {
        for (const bool windowsOffered : {false, true}) {
            SettingsFixture f;
            f.startSettings();
            time::MemoryTimeStore store;
            if (windowsOffered) {
                time::SavedTime wrong;
                wrong.tiedMs = -std::int64_t(400) * 24 * 3600 * 1000;   // a lost correction: the wall is before the build, Windows after it
                store.put(wrong);
            }
            time::TimeSource ts(f.clock, baghdad(), windowsOffered ? utcAt(2025, 1, 1, 0, 0) : utcAt(2026, 1, 1, 0, 0), store);
            f.rt->host().setTimeSource(&ts);
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            QCOMPARE(int(s->tab()), int(Tab::Time));
            QVERIFY(s->model()->clockView());
            QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Unset);
            const QVector<Row> rows = s->currentRows();
            QCOMPARE(rowNamed(rows, "time.windows") != nullptr, windowsOffered);
            QVERIFY(!s->focusedRowId().isEmpty());
            const Row* focused = rowNamed(rows, s->focusedRowId().toLatin1().constData());
            QVERIFY(focused);
            QVERIFY2(!focused->answersTime && focused->id != QLatin1String("time.confirm"), qPrintable(focused->id));
        }
    }

    /// ... behind the PIN as well: the tab is chosen when the gate opens.
    void settingsOpensOnTheTimeTabAfterThePinToo() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2026, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s && s->isLocked());
        submitGate(s, QStringLiteral("2468"));
        QVERIFY(!s->isLocked());
        QCOMPARE(int(s->tab()), int(Tab::Time));
    }

    /// Only Unset: a time in doubt and a trusted one open on «الأساسية» as always. (A guard: green before the change too.)
    void aDoubtOrATrustedTimeStillOpensOnTheFirstTab() {
        for (const bool doubt : {true, false}) {
            SettingsFixture f;
            f.startSettings();
            time::MemoryTimeStore store;
            if (doubt) store.setLastSeen(common::UtcMs{f.clock.read().utc.ms + 3 * 3600LL * 1000});
            time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
            f.rt->host().setTimeSource(&ts);
            QCOMPARE(time::trustOf(ts.read().warnings), doubt ? time::TimeTrust::Doubt : time::TimeTrust::Trusted);
            SettingsOverlay* s = f.openSettings();
            QVERIFY(s);
            QCOMPARE(int(s->tab()), int(Tab::Mosque));
        }
    }

    /// E-5: with no paired phone the step «من جوال مقترن» cannot be followed; the tab says nothing of phones. Once a phone is paired
    /// the step is back. A zone warning alone is not mended from a phone: no word of it there.
    void withNoPairedPhoneTheTimeTabLeavesThePhoneStepOut() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), 0, time::TimeQuestion::None);
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        const auto phoneWords = [&s] {
            const QVector<Row> rows = s->currentRows();
            return std::any_of(rows.begin(), rows.end(), [](const Row& r) { return r.hint == str(Str::TimeStepPhone); });
        };
        const QVector<time::TimeReading> withPhoneStep = {
            readingOf(wallAt(12, 0), 0, time::TimeQuestion::None), readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm),
            readingOf(wallAt(12, 0), kDoubtBits | time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::Confirm),
            readingOf(wallAt(12, 0), time::kTimeWarningBeforeBuild, time::TimeQuestion::BeforeBuild)};
        for (const time::TimeReading& r : withPhoneStep) {
            port.reading = r;
            s->refreshClock();
            const QVector<Row> rows = s->currentRows();
            QVERIFY(rowNamed(rows, "time.set") && rowNamed(rows, "time.open"));   // the two ways that need no phone
            for (const Row& row : rows) QVERIFY(row.label != shell::strings::menuPairing());   // a phone is paired from the menu
            QVERIFY(!phoneWords());
        }
        QCOMPARE(s->focusedRowId(), QStringLiteral("time.set"));   // Unset: the first thing to do
        port.reading = readingOf(wallAt(12, 0), time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::None);
        s->refreshClock();
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());
        QVERIFY(!phoneWords());   // a zone warning alone is not mended from a phone
        for (const time::TimeReading& r : withPhoneStep) {
            port.reading = r;
            s->refreshClock();
            QVERIFY(phoneWords());
        }
    }

    /// The battery line says what to do, and whom to call stands under it: the written contact, else the line that names whoever installed the device.
    void theBatteryLineIsFollowedByWhomToCall() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2026, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        s->setTab(Tab::Time);
        for (const QString& contact : {QString(), QStringLiteral("0770 123 4567")}) {
            QVERIFY(f.cfg().update([&contact](config::Config& c) { c.supportContact = contact; }).ok());
            const QVector<Row> rows = s->currentRows();
            int battery = -1;
            for (int i = 0; i < rows.size(); ++i)
                if (rows[i].id == QLatin1String("time.battery")) battery = i;
            QVERIFY(battery >= 0 && battery + 1 < rows.size());
            QCOMPARE(rows[battery].hint, QStringLiteral("قد تكون بطارية ساعة الجهاز فارغة، ويلزم تغييرها."));
            QCOMPARE(rows[battery + 1].kind, RowKind::Info);
            QCOMPARE(rows[battery + 1].hint, shell::ErrorPresenter::contactLine(contact, false));
        }
    }

    /// 1.0.6, E-2: whoever has seen «الوقت» while the wall is Unset, whether he goes by the button or by the typed steps, is asked once whether the time
    /// Windows was set to is right. Before the change: a wrong month was Trusted without a word.
    void aClockSetAfterTheTabWasSeenUnsetIsAskedAbout() {
        for (const bool button : {false, true}) {
            SettingsFixture f;
            f.startSettings();
            f.clock.setJudgesJumps(true);   // the shell's fixture has it off
            time::MemoryTimeStore store;
            time::TimeSource ts(f.clock, baghdad(), utcAt(2026, 1, 1, 0, 0), store);
            f.rt->host().setTimeSource(&ts);
            SettingsOverlay* s = f.openSettings();
            s->setTab(Tab::Time);
            QVERIFY(s->model()->clockView());
            QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Unset);
            if (button) s->activateRow(QStringLiteral("time.open"));
            f.clock.setUtc(utcAt(2027, 4, 1, 9, 0));
            s->refreshClock();
            QCOMPARE(s->model()->clockView()->trust, time::TimeTrust::Doubt);
            QVERIFY(rowNamed(s->currentRows(), "time.confirm") && rowNamed(s->currentRows(), "time.no"));
            QVERIFY(s->focusedRowId() != QStringLiteral("time.confirm"));
        }
    }

    /// The source hears of it before Windows' dialog opens, whatever the launcher answers, and only while the time is Unset.
    void theManualSetIsExpectedBeforeTheLauncherAndOnlyWhileUnset() {
        struct CountingPort final : FakePort {
            void expectManualSet() override { ++expected; }
            int expected = 0;
        };
        for (const bool unset : {true, false}) {
            for (const bool opens : {true, false}) {
                SettingsFixture f;
                f.startSettings();
                CountingPort port;
                if (unset) port.reading = readingOf(wallAt(12, 0), time::kTimeWarningBeforeBuild, time::TimeQuestion::BeforeBuild);
                else port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm);
                int atLaunch = -1;
                f.hub->services.openWindowsTime = [&port, &atLaunch, opens] {
                    atLaunch = port.expected;
                    return opens;
                };
                SettingsOverlay* s = f.openSettings();
                s->model()->setTimePort(&port);
                s->setTab(Tab::Time);
                const int shown = port.expected;
                QCOMPARE(shown > 0, unset);   // seeing the tab is enough: the typed steps have no button
                s->activateRow(QStringLiteral("time.open"));
                QCOMPARE(atLaunch, unset ? shown + 1 : 0);
            }
        }
    }

    /// Ruling 902: Windows' own chooser is opened, never answered; the two screens are turned round only where there are two. A double click does either once.
    void theScreensAreChosenInWindowsAndTurnedRoundHere() {
        SettingsFixture f;
        f.startSettings();
        int opened = 0, swapped = 0;
        bool two = false;
        f.hub->services.openWindowsDisplay = [&opened] { ++opened; return true; };
        f.hub->services.twoScreens = [&two] { return two; };
        f.hub->services.swapScreens = [&swapped] { ++swapped; return common::Status::success(); };
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Screen);
        const auto has = [s](const char* id) {
            for (const Row& r : s->model()->rows(Tab::Screen))
                if (r.id == QLatin1String(id)) return true;
            return false;
        };
        QVERIFY(has("screens.choose"));
        QVERIFY(!has("screens.swap"));
        two = true;
        QVERIFY(has("screens.swap"));
        std::int64_t still = 100000;   // the fixture's clock jumps between two presses; a double click does not
        TimeConfirmPanel::setGuardClock([&still] { return still; });
        for (int i = 1; i <= 2; ++i) {
            still += 2000;
            s->activateRow(QStringLiteral("screens.swap"));
            s->activateRow(QStringLiteral("screens.swap"));
            QCOMPARE(swapped, i);
            still += 2000;
            s->activateRow(QStringLiteral("screens.choose"));
            s->activateRow(QStringLiteral("screens.choose"));
            QCOMPARE(opened, i);
        }
    }

    void aZoneWarningAloneShowsTheZoneStepAndTheLauncherAndNoPhoneStep() {
        SettingsFixture f;
        f.startSettings();
        int launches = 0;
        f.hub->services.openWindowsTime = [&launches] {
            ++launches;
            return true;
        };
        f.clock.setOsOffsetSeconds(0);
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        const QVector<Row> rows = s->currentRows();
        QCOMPARE(rowNamed(rows, "time.fix")->hint, str(Str::TimeStepZone));
        QVERIFY(rowNamed(rows, "time.zone") && rowNamed(rows, "time.open"));
        QVERIFY(!rowNamed(rows, "time.battery") && !rowNamed(rows, "time.fix3") && !rowNamed(rows, "time.confirm") && !rowNamed(rows, "time.windows"));
        QCOMPARE(rows.last().id, QStringLiteral("time.set"));   // for a wrong time typed here under the wrong zone; last, since it does not mend the zone
        for (const Row& r : rows) QVERIFY2(r.hint != str(Str::TimeStepPhone), "a zone warning is not mended from a phone");
        f.key(Qt::Key_Return);   // the tab opens on the launcher: the thing there is to do
        QCOMPARE(launches, 1);
    }

    /// The Windows note opens a row under the pointer: the second press of a double click presses no step, and a second later the steps work again.
    void afterTheWindowsButtonTheStepsWaitASecond() {
        SettingsFixture f;
        f.startSettings();
        int launches = 0;
        f.hub->services.openWindowsTime = [&launches] {
            ++launches;
            return true;
        };
        f.clock.setOsOffsetSeconds(0);
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        f.guardRuns = true;
        f.guardNowMs += kClickGuardMs;
        s->activateRow(QStringLiteral("time.open"));
        s->activateRow(QStringLiteral("time.open"));
        QCOMPARE(launches, 1);
        f.guardNowMs += kClickGuardMs;
        s->activateRow(QStringLiteral("time.open"));
        QCOMPARE(launches, 2);
    }

    void aDoubtShowsThePhoneStepTheLauncherTheNoteAndThenTheReturnToYesInThatOrder() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
        time::MemoryTimeStore store;
        store.setLastSeen(common::UtcMs{f.clock.read().utc.ms + 3 * 3600LL * 1000});
        time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
        f.rt->host().setTimeSource(&ts);
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        s->activateRow(QStringLiteral("time.open"));   // the note comes with the press
        const QVector<Row> rows = s->currentRows();
        QStringList order;
        for (const Row& r : rows) order << r.id;
        const int iNo = order.indexOf(QStringLiteral("time.no")), iYes = order.indexOf(QStringLiteral("time.confirm"));
        const int iFix = order.indexOf(QStringLiteral("time.fix")), iOpen = order.indexOf(QStringLiteral("time.open"));
        const int iNote = order.indexOf(QStringLiteral("time.fix2")), iThen = order.indexOf(QStringLiteral("time.fix3"));
        QCOMPARE(order.indexOf(QStringLiteral("time.set")), iYes + 1);
        QVERIFY(iNo >= 0 && iYes == iNo + 1 && iFix > iYes + 1 && iOpen > iFix && iNote > iOpen && iThen > iNote);
        QCOMPARE(rowNamed(rows, "time.fix3")->hint, str(Str::TimeThenYes));
        QCOMPARE(rowNamed(rows, "time.warn")->hint, str(Str::TimeWarnDoubt));
    }

    // Ruling 693: a Doubt with a zone warning shows both steps, the zone step first, and ONE launcher for both.
    void aDoubtWithAZoneWarningShowsBothStepsTheZoneFirstAndOneLauncher() {
        for (const bool two : {false, true}) {
            SettingsFixture f;
            f.startSettings();
            QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());   // a paired phone: its step stands in words
            FakePort port;
            port.reading = readingOf(wallAt(12, 0), kDoubtBits | time::kTimeWarningOsOffsetDisagrees, time::TimeQuestion::Confirm, wallIf(two, 12, 40));
            SettingsOverlay* s = f.openSettings();
            s->model()->setTimePort(&port);
            s->setTab(Tab::Time);
            s->activateRow(QStringLiteral("time.open"));   // the note comes with the press
            const QVector<Row> rows = s->currentRows();
            QStringList order;
            int launchers = 0;
            for (const Row& r : rows) {
                order << r.id;
                if (r.id == QLatin1String("time.open")) ++launchers;
            }
            QCOMPARE(launchers, 1);
            QCOMPARE(rowNamed(rows, "time.fix")->hint, str(Str::TimeStepZone));
            QCOMPARE(rowNamed(rows, "time.fixphone")->hint, str(Str::TimeStepPhone));
            QVERIFY(order.indexOf(QStringLiteral("time.fix")) < order.indexOf(QStringLiteral("time.fixphone")));
            QVERIFY(order.indexOf(QStringLiteral("time.fixphone")) < order.indexOf(QStringLiteral("time.open")));
            QVERIFY(order.indexOf(QStringLiteral("time.open")) < order.indexOf(QStringLiteral("time.fix2")));
        }
    }

    void theTwoTimesQuestionEndsWithTheReturnToTheChoice() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), kDoubtBits, time::TimeQuestion::Confirm, wallAt(12, 40));
        SettingsOverlay* s = f.openSettings();
        s->model()->setTimePort(&port);
        s->setTab(Tab::Time);
        QCOMPARE(rowNamed(s->currentRows(), "time.fix3")->hint, str(Str::TimeThenChoose));
    }

    void theLauncherThatCannotStartSaysSoAndTheTypedStepsStayUnderTheButton() {
        for (const bool noSeam : {false, true}) {
            SettingsFixture f;
            f.startSettings();
            if (noSeam) f.hub->services.openWindowsTime = nullptr;
            else f.hub->services.openWindowsTime = [] { return false; };
            time::MemoryTimeStore store;
            time::TimeSource ts(f.clock, baghdad(), utcAt(2025, 1, 1, 0, 0), store);
            f.rt->host().setTimeSource(&ts);
            SettingsOverlay* s = f.openSettings();
            s->setTab(Tab::Time);
            s->focusRow(QStringLiteral("time.open"));
            s->grab();
            s->activateRow(QStringLiteral("time.open"));
            const shell::ToastSpec* t = f.win().toasts()->current();
            QVERIFY(t);
            QCOMPARE(t->title, str(Str::TimeOpenFailed));
            QVERIFY(rowNamed(s->currentRows(), "time.fix2"));
            s->grab();
            QVERIFY2(s->rowsViewport().contains(s->rowRect(QStringLiteral("time.fix2"))), "the message sends to the steps under the button: they are in sight");
        }
    }

    void theRealLauncherIsWiredByTheFeature() {
        // (the base start: the fixture's own start() installs a stub; nothing is activated here, so nothing is started)
        SettingsFixture f;
        f.ShellFixture::start({{"settings", &mithnah::app::registerFeature_settings}});
        auto* hub = f.win().findChild<SettingsHub*>();
        QVERIFY(hub);
        QVERIFY2(static_cast<bool>(hub->services.openWindowsTime), "registerFeature_settings wires control.exe timedate.cpl");
    }

    // 638: while Windows' own time is before the build, useWindowsTime() refuses (2004), so its button is not offered: windowsWall is absent then.
    void windowsTimeIsNotOfferedWhileWindowsIsBeforeTheBuild() {
        SettingsFixture f;
        f.startSettings();
        time::MemoryTimeStore store;
        time::TimeSource ts(f.clock, baghdad(), utcAt(2026, 1, 1, 0, 0), store);   // the fixture's clock is 2025-10-09: Windows is before the build
        f.rt->host().setTimeSource(&ts);
        const time::TimeProposal p = ts.proposeFromPhone(utcAt(2026, 2, 1, 12, 0));   // a phone's time after the build, confirmed at the wall
        QVERIFY(p.outcome == time::ProposalOutcome::NeedsConfirmation);
        QVERIFY(ts.confirmProposal(p.id).ok());
        SettingsOverlay* s = f.openSettings();
        s->setTab(Tab::Time);
        QVERIFY2(!s->model()->clockView()->windowsWall.has_value(), "no Windows time to take: it is before the build");
        QVERIFY(!rowNamed(s->currentRows(), "time.windows") && !rowNamed(s->currentRows(), "time.windowsclock"));
        QCOMPARE(s->model()->useWindowsTime().error().code, std::string(codes::kClockBeforeBuild));
    }

    // ---- diagnostics: the second copy that cannot be kept ------------------------------------------------------------------------------------

    void diagnosticsSaysInWordsWhenTheSecondCopyOfTheSettingsIsStuck() {
        SettingsFixture clean;
        clean.startSettings();
        {
            SettingsModel m(clean.env());
            m.unlock();
            for (const Row& r : m.rows(Tab::Backup)) QVERIFY2(!r.id.startsWith(QLatin1String("diag.lastgood")), qPrintable(r.id));
        }
        SettingsFixture f;
        f.start({{"settings", &mithnah::app::registerFeature_settings}}, [](const QString& dir) { QDir().mkpath(dir + QStringLiteral("/config.json.last-good")); });
        f.hub = f.win().findChild<SettingsHub*>();
        QVERIFY(!f.cfg().lastGoodIssue().isEmpty());
        SettingsModel m(f.env());
        m.unlock();
        const Row* row = nullptr;
        const QVector<Row> rows = m.rows(Tab::Backup);
        for (const Row& r : rows)
            if (r.id == QLatin1String("diag.lastgood.config")) row = &r;
        QVERIFY(row);
        QCOMPARE(row->hint, str(Str::DiagLastGoodConfig));
        QVERIFY2(!row->hint.contains(f.cfg().lastGoodIssue()) && !row->hint.contains(QLatin1Char('.')), "a sentence, not a code");
        QVERIFY(row->danger);
    }

    void diagnosticsSaysInWordsWhenTheSecondCopyOfTheOwnItemsIsStuck() {
        SettingsFixture f;
        testutil::g_libraryPaths = repoContent();
        f.start({{"library", &testutil::wireTestLibrary}, {"settings", &mithnah::app::registerFeature_settings}},
                [](const QString& dir) { QDir().mkpath(dir + QStringLiteral("/custom-content.json.last-good")); });
        f.hub = f.win().findChild<SettingsHub*>();
        library::LibraryService::find(&f.win())->ensureLoaded();
        QVERIFY(!library::LibraryService::find(&f.win())->custom().lastGoodIssue().isEmpty());
        SettingsModel m(f.env());
        m.unlock();
        bool found = false, configRow = false;
        for (const Row& r : m.rows(Tab::Backup)) {
            if (r.id == QLatin1String("diag.lastgood.custom")) {
                found = true;
                QCOMPARE(r.hint, str(Str::DiagLastGoodCustom));
            }
            configRow = configRow || r.id == QLatin1String("diag.lastgood.config");
        }
        QVERIFY(found);
        QVERIFY(!configRow);
    }

    // ---- a settings file of the old (Electron) app is refused in words, and changes nothing -----------------------------------------------------

    void aSettingsFileOfTheOldAppIsRefusedAndChangesNothing() {
        SettingsFixture f;
        f.startSettingsWithLibrary(repoContent());
        SettingsModel m(f.env());
        m.unlock();
        QTemporaryDir d;
        const config::Config before = f.cfg().config();
        const QByteArray src = QByteArrayLiteral("{\"schemaVersion\":2,\"location\":{\"lat\":32.0256,\"lng\":44.3269,\"name\":\"Najaf\"},\"method\":\"Jafari\"}");
        const QString file = writeFileAt(d.path() + QStringLiteral("/old.json"), src);
        const common::Status st = m.importConfig(file);
        QVERIFY(!st.ok());
        QCOMPARE(st.error().code, std::string(codes::kImportOld));
        QCOMPARE(f.cfg().config(), before);
        QCOMPARE(readAll(file), src);
    }

    // ---- decision 7: the backup is one file with the settings, the own items and the favourites -------------------------------------------------

    void backupIsOneFileWithTheSettingsTheOwnItemsAndTheFavouritesAndNoSecret() {
        BackupRig r;
        r.start();
        QVERIFY(r.f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        r.addItem(0, "دعاء خاص");
        r.addItem(1, "زيارة خاصة");
        r.favouriteFirstOwn(0);
        SettingsModel m(r.f.env());
        m.unlock();
        const auto path = m.exportConfig(r.out.path());
        QVERIFY(path.ok());
        QCOMPARE(QDir(r.out.path()).entryList(QDir::Files).size(), 1);   // ONE file
        const QByteArray bytes = readAll(path.value());
        const QJsonObject o = QJsonDocument::fromJson(bytes).object();
        QCOMPARE(o.value(QStringLiteral("formatVersion")).toInt(), 2);
        QVERIFY(o.value(QStringLiteral("config")).isObject());
        QCOMPARE(o.value(QStringLiteral("custom")).toObject().value(QStringLiteral("duas")).toArray().size(), 1);
        QCOMPARE(o.value(QStringLiteral("custom")).toObject().value(QStringLiteral("ziyarat")).toArray().size(), 1);
        QCOMPARE(o.value(QStringLiteral("favourites")).toArray().size(), 1);
        QCOMPARE(o.value(QStringLiteral("custom")).toObject().value(QStringLiteral("duas")).toArray().at(0).toObject().value(QStringLiteral("title_ar")).toString(),
                 QStringLiteral("دعاء خاص"));
        const QByteArray low = bytes.toLower();
        for (const char* secret : {"pin", "token", "secret", "hash", "salt"}) QVERIFY2(!low.contains(secret), secret);
    }

    void restoreBringsBackAllThreeAtOnce() {
        BackupRig r;
        r.start();
        r.addItem(0, "الأول");
        r.favouriteFirstOwn(0);
        SettingsModel m(r.f.env());
        m.unlock();
        QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("مسجد النسخة")).ok());
        const auto path = m.exportConfig(r.out.path());
        QVERIFY(path.ok());
        // after the backup: everything changes
        QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("بعدها")).ok());
        for (const library::Row& row : r.lib->rows(0, QString()))
            if (row.customTab >= 0) {
                QVERIFY(r.lib->isFavourite(row));
                QVERIFY(r.lib->toggleFavourite(row).ok());
                QVERIFY(r.lib->removeCustom(0, row.storeId).ok());
            }
        r.addItem(0, "الثاني");
        QVERIFY(m.importConfig(path.value()).ok());
        QCOMPARE(r.f.cfg().config().mosqueName, QStringLiteral("مسجد النسخة"));
        QCOMPARE(r.titles(0), QStringList{QStringLiteral("الأول")});
        QCOMPARE(r.lib->prefs().favourites.size(), 1);
        QVERIFY2(r.f.cfg().undoList().isEmpty(), "an import is not undone one change at a time");
    }

    void aBackupWithABrokenMemberChangesNothing() {
        BackupRig r;
        r.start();
        r.addItem(0, "باقٍ");
        SettingsModel m(r.f.env());
        m.unlock();
        const auto path = m.exportConfig(r.out.path());
        QVERIFY(path.ok());
        const QJsonObject good = QJsonDocument::fromJson(readAll(path.value())).object();
        const config::Config before = r.f.cfg().config();
        auto tryFile = [&](const char* name, const QJsonObject& o) {
            const QString p = writeFileAt(r.out.path() + QLatin1Char('/') + QLatin1String(name), QJsonDocument(o).toJson());
            const common::Status st = m.importConfig(p);
            QVERIFY2(!st.ok(), name);
            QCOMPARE(QString::fromStdString(st.error().code), QString::fromLatin1(codes::kImportInvalid));
            QCOMPARE(r.f.cfg().config(), before);
            QCOMPARE(r.titles(0), QStringList{QStringLiteral("باقٍ")});
        };
        QJsonObject noFav = good;
        noFav.remove(QStringLiteral("favourites"));
        tryFile("nofav.json", noFav);
        QJsonObject noCustom = good;
        noCustom.remove(QStringLiteral("custom"));
        tryFile("nocustom.json", noCustom);
        QJsonObject badItem = good;
        QJsonObject c = badItem.value(QStringLiteral("custom")).toObject();
        QJsonArray duas = c.value(QStringLiteral("duas")).toArray();
        QJsonObject it = duas.at(0).toObject();
        it.insert(QStringLiteral("title_ar"), QString());   // an item with no title
        duas.replace(0, it);
        c.insert(QStringLiteral("duas"), duas);
        badItem.insert(QStringLiteral("custom"), c);
        tryFile("badItem.json", badItem);
        QJsonObject tooMany = good;
        QJsonObject c2 = tooMany.value(QStringLiteral("custom")).toObject();
        QJsonArray many;
        for (int i = 0; i < 101; ++i) many.append(QJsonObject{{"id", QStringLiteral("x%1").arg(i)}, {"title_ar", QStringLiteral("ت")}, {"source", QString()}, {"body", QStringLiteral("ن")}});
        c2.insert(QStringLiteral("duas"), many);
        tooMany.insert(QStringLiteral("custom"), c2);
        tryFile("many.json", tooMany);
        QJsonObject badFav = good;
        badFav.insert(QStringLiteral("favourites"), QJsonArray{1, 2});
        tryFile("badfav.json", badFav);
    }

    void aBackupOfAnOlderKindOnlyReplacesTheSettings() {
        BackupRig r;
        r.start();
        r.addItem(0, "يبقى");
        r.favouriteFirstOwn(0);
        SettingsModel m(r.f.env());
        m.unlock();
        QJsonObject v1;
        v1.insert(QStringLiteral("format"), QStringLiteral("mithnah.config-export"));
        v1.insert(QStringLiteral("formatVersion"), 1);
        QJsonObject cfg = config::configToJson(r.f.cfg().config());
        cfg.insert(QStringLiteral("mosqueName"), QStringLiteral("قديم"));
        v1.insert(QStringLiteral("config"), cfg);
        QVERIFY(m.importConfig(writeFileAt(r.out.path() + QStringLiteral("/v1.json"), QJsonDocument(v1).toJson())).ok());
        QCOMPARE(r.f.cfg().config().mosqueName, QStringLiteral("قديم"));
        QCOMPARE(r.titles(0), QStringList{QStringLiteral("يبقى")});
        QCOMPARE(r.lib->prefs().favourites.size(), 1);
    }

    // The three writes of a restore, a failure at each: nothing is left half done (the config goes last because it clears the undo list).
    void aFailureAtAnyWriteOfTheRestoreLeavesTheOldStateWhole() {
        struct Case {
            const char* name;
            const char* file;
        };
        const Case cases[] = {{"the own items file", "/custom-content.json"}, {"the favourites file", "/ui-prefs.json"}, {"the settings file", "/config.json"}};
        for (const Case& c : cases) {
            storage::MemoryFileOps mem;
            BackupRig r;
            r.f.startSettingsWithLibrary(repoContent(), &mem);
            r.lib = library::LibraryService::find(&r.f.win());
            r.addItem(0, "قبل");
            r.favouriteFirstOwn(0);
            SettingsModel m(r.f.env());
            m.unlock();
            QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("قبل")).ok());
            const auto path = m.exportConfig(r.out.path());
            QVERIFY(path.ok());
            // a different state to be restored over
            QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("الآن")).ok());
            for (const library::Row& row : r.lib->rows(0, QString()))
                if (row.customTab >= 0) {
                    QVERIFY(r.lib->toggleFavourite(row).ok());
                    QVERIFY(r.lib->removeCustom(0, row.storeId).ok());
                }
            r.addItem(0, "الآن");
            r.favouriteFirstOwn(0);
            const config::Config configBefore = r.f.cfg().config();
            const QStringList titlesBefore = r.titles(0);
            const QStringList favsBefore = r.lib->prefs().favourites;
            const QByteArray customDisk = mem.readAll(r.f.dir.path() + QLatin1String("/custom-content.json")).value();

            mem.injectFailure(storage::MemoryFileOps::Op::Replace, r.f.dir.path() + QLatin1String(c.file), storage::kErrIo, 1000);
            const common::Status st = m.importConfig(path.value());
            mem.clearFailures();
            QVERIFY2(!st.ok(), c.name);
            QVERIFY2(r.f.cfg().config() == configBefore, c.name);
            QVERIFY2(r.titles(0) == titlesBefore, c.name);
            QVERIFY2(r.lib->prefs().favourites == favsBefore, c.name);
            QVERIFY2(mem.readAll(r.f.dir.path() + QLatin1String("/custom-content.json")).value() == customDisk, c.name);   // the disk too
            // the earlier writes were put back and the old state is whole again: no marker (a cut is the other case, tested below)
            QVERIFY2(!restoreMarkerPresent(mem, r.f.dir.path()), c.name);
            // and the same file restores fine once the disk works again
            QVERIFY2(m.importConfig(path.value()).ok(), c.name);
            QCOMPARE(r.f.cfg().config().mosqueName, QStringLiteral("قبل"));
            QVERIFY2(!restoreMarkerPresent(mem, r.f.dir.path()), c.name);
        }
    }

    // ---- ruling 110: the restore marker -------------------------------------------------------------------------------------------------

    void aFullRestoreWritesTheMarkerFirstAndRemovesItAfterTheLastWrite() {
        storage::MemoryFileOps mem;
        BackupRig r;
        r.f.startSettingsWithLibrary(repoContent(), &mem);
        r.lib = library::LibraryService::find(&r.f.win());
        r.addItem(0, "قبل");
        SettingsModel m(r.f.env());
        m.unlock();
        const auto path = m.exportConfig(r.out.path());
        QVERIFY(path.ok());
        QVERIFY(!restoreMarkerPresent(mem, r.f.dir.path()));
        QVERIFY(m.importConfig(path.value()).ok());
        QVERIFY2(!restoreMarkerPresent(mem, r.f.dir.path()), "a restore that went through leaves no marker");
    }

    void theMarkerIsOnTheDiskBeforeTheFirstWriteAndNothingIsWrittenWithoutIt() {
        storage::MemoryFileOps mem;
        BackupRig r;
        r.f.startSettingsWithLibrary(repoContent(), &mem);
        r.lib = library::LibraryService::find(&r.f.win());
        r.addItem(0, "قبل");
        SettingsModel m(r.f.env());
        m.unlock();
        const auto path = m.exportConfig(r.out.path());
        QVERIFY(path.ok());
        QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("الآن")).ok());
        const config::Config before = r.f.cfg().config();
        const QStringList titles = r.titles(0);
        // the marker cannot be written: the restore does not start, and nothing was changed
        mem.injectFailure(storage::MemoryFileOps::Op::Create, restoreMarkerPath(r.f.dir.path()) + QLatin1String(".tmp"), storage::kErrIo, 1000);
        const common::Status st = m.importConfig(path.value());
        mem.clearFailures();
        QVERIFY(!st.ok());
        QCOMPARE(st.error().code, std::string(codes::kImportMarker));
        QVERIFY(r.f.cfg().config() == before);
        QCOMPARE(r.titles(0), titles);
        QVERIFY(!restoreMarkerPresent(mem, r.f.dir.path()));
    }

    void aMarkerLeftByAnEarlierCutStaysWhenTheNextRestoreFailsCleanly() {
        storage::MemoryFileOps mem;
        BackupRig r;
        r.f.startSettingsWithLibrary(repoContent(), &mem);
        r.lib = library::LibraryService::find(&r.f.win());
        r.addItem(0, "قبل");
        SettingsModel m(r.f.env());
        m.unlock();
        const auto path = m.exportConfig(r.out.path());
        QVERIFY(path.ok());
        QVERIFY(writeRestoreMarker(mem, r.f.dir.path()).ok());   // an earlier restore was cut: the marker is there and the state is half
        // this run fails cleanly at the settings write and puts the (half) state back: that is not a whole state, so the marker must stay
        mem.injectFailure(storage::MemoryFileOps::Op::Replace, r.f.dir.path() + QLatin1String("/config.json"), storage::kErrIo, 1000);
        QVERIFY(!m.importConfig(path.value()).ok());
        mem.clearFailures();
        QVERIFY(restoreMarkerPresent(mem, r.f.dir.path()));
        // and the run after that, which goes through, takes it away
        QVERIFY(m.importConfig(path.value()).ok());
        QVERIFY(!restoreMarkerPresent(mem, r.f.dir.path()));
    }

    // A power cut after every step of the restore (the marker, the three writes and what lies between them). Whatever disk state the cut leaves,
    // when ANY of the three files has changed the marker is there too; the backup file itself is never touched; and the restore run again
    // completes and takes the marker away.
    void aCutAfterAnyStepOfTheRestoreLeavesTheMarkerAndAFullRestoreRemovesIt() {
        const QStringList files = {QStringLiteral("/custom-content.json"), QStringLiteral("/ui-prefs.json"), QStringLiteral("/config.json")};
        QByteArray afterBytes[3];   // what the three files hold when the restore has gone through (the first, uncut round)
        bool sawMarkerBeforeAnyWrite = false, sawAfterFirstWrite = false, sawAfterSecondWrite = false, sawAfterLastWrite = false;
        bool finished = false;
        for (int k = -1; k < 400 && !finished; k += (k < 0 ? 1 : 3)) {   // k = -1: no cut; then a cut every third step (a restore is about sixty steps, a write a dozen)
            storage::MemoryFileOps mem;
            BackupRig r;
            r.f.startSettingsWithLibrary(repoContent(), &mem);
            r.lib = library::LibraryService::find(&r.f.win());
            r.addItem(0, "قبل");
            r.favouriteFirstOwn(0);
            SettingsModel m(r.f.env());
            m.unlock();
            QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("قبل")).ok());
            const auto path = m.exportConfig(r.out.path());
            QVERIFY(path.ok());
            QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("الآن")).ok());
            for (const library::Row& row : r.lib->rows(0, QString()))
                if (row.customTab >= 0) {
                    QVERIFY(r.lib->toggleFavourite(row).ok());
                    QVERIFY(r.lib->removeCustom(0, row.storeId).ok());
                }
            r.addItem(0, "الآن");
            auto bytesOf = [&](storage::MemoryFileOps& disk, const QString& f) {
                const auto b = disk.readAll(r.f.dir.path() + f);
                return b.ok() ? b.value() : QByteArray();
            };
            QByteArray beforeBytes[3];
            for (int i = 0; i < 3; ++i) beforeBytes[i] = bytesOf(mem, files[i]);
            const QByteArray exported = mem.readAll(path.value()).value();
            mem.resetCounters();
            if (k >= 0) mem.failAfterSteps(k);
            const common::Status st = m.importConfig(path.value());
            // (a cut at the very last step, the marker's removal, still reports success)
            if (!mem.powerCut()) {
                mem.failAfterSteps(-1);   // the checks below read the files: they are steps too
                QCOMPARE(mem.readAll(path.value()).value(), exported);   // the backup file is never touched (the cut rounds check it below)
                QVERIFY2(st.ok(), qPrintable(QString::number(k)));
                QVERIFY2(!restoreMarkerPresent(mem, r.f.dir.path()), "a restore that went through leaves no marker");
                if (k < 0) {
                    for (int i = 0; i < 3; ++i) afterBytes[i] = bytesOf(mem, files[i]);
                    QVERIFY(afterBytes[0] != beforeBytes[0] && afterBytes[2] != beforeBytes[2]);
                    continue;
                }
                finished = true;
                break;
            }
            const auto states = mem.powerCutStates(20000);
            QVERIFY2(states.size() < 20000, "the list of cut states was not cut short");
            for (const auto& disk : states) {
                const bool customNew = bytesOf(*disk, files[0]) != beforeBytes[0];
                const bool prefsNew = bytesOf(*disk, files[1]) != beforeBytes[1];
                const bool configNew = bytesOf(*disk, files[2]) != beforeBytes[2];
                const bool changed = customNew || prefsNew || configNew;
                // the settings are the LAST write: when they are the new ones, the restore is complete (the other two carry ids that differ per run)
                const bool whole = bytesOf(*disk, files[2]) == afterBytes[2];
                const bool marker = restoreMarkerPresent(*disk, r.f.dir.path());
                // changed files and no marker is only right when the restore is complete (all three new): the marker's removal had reached the disk
                QVERIFY2(!changed || marker || whole, qPrintable(QStringLiteral("cut after step %1: a half restore without a marker").arg(k)));
                const auto b = disk->readAll(path.value());
                QVERIFY2(b.ok() && b.value() == exported, qPrintable(QStringLiteral("cut after step %1: the backup file changed").arg(k)));
                if (marker && customNew && !prefsNew && !configNew) sawAfterFirstWrite = true;
                if (marker && customNew && prefsNew && !configNew) sawAfterSecondWrite = true;
                if (marker && !changed) sawMarkerBeforeAnyWrite = true;
                if (marker && configNew) sawAfterLastWrite = true;
            }
        }
        QVERIFY2(finished, "the restore was never completed within the steps tried");
        // the cut states with the marker: before the first write, after the first (own items), after the second (favourites), after the last (settings)
        QVERIFY2(sawMarkerBeforeAnyWrite, "a cut after the marker and before any write");
        QVERIFY2(sawAfterFirstWrite, "a cut after the own items were written");
        QVERIFY2(sawAfterSecondWrite, "a cut after the favourites were written");
        QVERIFY2(sawAfterLastWrite, "a cut after the settings were written, before the marker was removed");
    }

    // ---- ruling 119: the logo and the exports go through FileOps (atomic, synced) -------------------------------------------------------

    void aFailedLogoWriteLeavesTheOldLogoWholeAndNoTempFile() {
        storage::MemoryFileOps mem;
        SettingsFixture f;
        f.startSettingsWithLibrary(repoContent(), &mem);
        SettingsModel m(f.env());
        m.unlock();
        QTemporaryDir src;
        QVERIFY(m.setLogo(pngFile(src, "old.png", 'a')).ok());
        const QByteArray oldBytes = mem.readAll(m.logoPath()).value();
        QVERIFY(m.hasLogo());
        const char* steps[] = {"create", "write", "flush", "close", "replace"};
        const storage::MemoryFileOps::Op ops[] = {storage::MemoryFileOps::Op::Create, storage::MemoryFileOps::Op::Write, storage::MemoryFileOps::Op::Flush,
                                                   storage::MemoryFileOps::Op::Close, storage::MemoryFileOps::Op::Replace};
        for (int i = 0; i < 5; ++i) {
            mem.injectFailure(ops[i], QString(), storage::kErrIo, 1000);
            const common::Status st = m.setLogo(pngFile(src, "new.png", 'b'));
            mem.clearFailures();
            QVERIFY2(!st.ok(), steps[i]);
            QCOMPARE(st.error().code, std::string(codes::kFile));
            QVERIFY2(mem.readAll(m.logoPath()).value() == oldBytes, steps[i]);   // the old logo, whole
            for (const QString& p : mem.paths()) QVERIFY2(!p.endsWith(QLatin1String(".tmp")), qPrintable(QString::fromLatin1(steps[i]) + p));
        }
        QVERIFY(m.setLogo(pngFile(src, "new.png", 'b')).ok());   // and it works again
        QVERIFY(mem.readAll(m.logoPath()).value() != oldBytes);
    }

    void aPowerCutDuringTheLogoSaveLeavesTheOldOrTheNewLogoNeverAMix() {
        const QByteArray oldPng = QByteArray::fromHex("89504e470d0a1a0a") + QByteArray(64, 'a');
        const QByteArray newPng = QByteArray::fromHex("89504e470d0a1a0a") + QByteArray(64, 'b');
        bool finished = false;
        for (int k = 0; k < 60 && !finished; ++k) {
            storage::MemoryFileOps mem;
            SettingsFixture f;
            f.startSettingsWithLibrary(repoContent(), &mem);
            SettingsModel m(f.env());
            m.unlock();
            QTemporaryDir src;
            QVERIFY(m.setLogo(pngFile(src, "old.png", 'a')).ok());
            const QString fresh = pngFile(src, "new.png", 'b');
            mem.resetCounters();
            mem.failAfterSteps(k);
            const common::Status st = m.setLogo(fresh);
            if (!mem.powerCut()) {
                QVERIFY(st.ok());
                finished = true;
                break;
            }
            for (const auto& disk : mem.powerCutStates(64)) {
                const auto b = disk->readAll(m.logoPath());
                QVERIFY2(b.ok(), qPrintable(QString::number(k)));
                QVERIFY2(b.value() == oldPng || b.value() == newPng, qPrintable(QStringLiteral("cut after step %1: a mixed logo").arg(k)));
            }
        }
        QVERIFY(finished);
    }

    void aFailedExportLeavesAnEarlierFileOfTheSameNameWholeAndNoHalfFile() {
        storage::MemoryFileOps mem;
        BackupRig r;
        r.f.startSettingsWithLibrary(repoContent(), &mem);
        r.lib = library::LibraryService::find(&r.f.win());
        r.addItem(0, "قبل");
        SettingsModel m(r.f.env());
        m.unlock();
        const auto first = m.exportConfig(r.out.path());
        QVERIFY(first.ok());
        QVERIFY(mem.exists(first.value()));   // written through the seam, not beside it
        QVERIFY(!QFileInfo::exists(first.value()));
        const QByteArray firstBytes = mem.readAll(first.value()).value();
        QVERIFY(m.setText(QStringLiteral("mosqueName"), QStringLiteral("اسم آخر")).ok());   // the same second: the same file name, other contents
        const storage::MemoryFileOps::Op ops[] = {storage::MemoryFileOps::Op::Create, storage::MemoryFileOps::Op::Write, storage::MemoryFileOps::Op::Flush,
                                                   storage::MemoryFileOps::Op::Close, storage::MemoryFileOps::Op::Replace};
        for (int i = 0; i < 5; ++i) {
            mem.injectFailure(ops[i], QString(), storage::kErrIo, 1000);
            const auto again = m.exportConfig(r.out.path());
            mem.clearFailures();
            QVERIFY2(!again.ok(), qPrintable(QString::number(i)));
            QCOMPARE(again.error().code, std::string(codes::kFile));
            QVERIFY2(mem.readAll(first.value()).value() == firstBytes, qPrintable(QString::number(i)));
            for (const QString& p : mem.paths()) QVERIFY2(!p.endsWith(QLatin1String(".tmp")), qPrintable(p));
        }
        const auto good = m.exportConfig(r.out.path());
        QVERIFY(good.ok());
        QVERIFY(mem.readAll(good.value()).value() != firstBytes);
    }

    void theMarkerTextIsShortArabicTheWallCanShow() {
        QVERIFY(!restoreIncompleteNotice().isEmpty());
        QVERIFY(restoreIncompleteNotice().size() < 70);
        QVERIFY(restoreIncompleteNotice().contains(QStringLiteral("الإعدادات")));
        QVERIFY2(restoreIncompleteNotice().contains(QStringLiteral("(F3)")), "names the key that opens the settings");
        QVERIFY2(restoreIncompleteNotice().contains(QStringLiteral("سيزول")), "says when the warning goes away");
        QCOMPARE(restoreMarkerPath(QStringLiteral("/d")), QStringLiteral("/d/restore-incomplete.marker"));
    }

    // ---- ruling 701: an auto-repeated Enter or Space never activates anything ----

    /// A switch goes over once; a row that opens a question or a list opens it, and the same held key does not answer there.
    /// Before the change: six times, so the switch is back where it was, and the dialog is answered, closed and opened again.
    void aHeldKeyActivatesASettingsRowOnce() {
        for (const int key : {int(Qt::Key_Return), int(Qt::Key_Enter), int(Qt::Key_Space)}) {
            SettingsFixture f;
            f.startSettings();
            SettingsOverlay* s = f.openSettings();
            s->setTab(Tab::Update);
            s->focusRow(QStringLiteral("update.auto"));
            QVERIFY(f.cfg().config().updateAuto);
            f.hold(key);
            QVERIFY(!f.cfg().config().updateAuto);
            s->setTab(Tab::Screen);
            s->focusRow(QStringLiteral("textSize"));
            ChangeLog log(f.cfg());
            f.hold(key);
            QVERIFY(qobject_cast<ListDialog*>(f.ov().top()));
            QVERIFY(log.changes.isEmpty());
            f.hold(key);   // a fresh press chooses, once, and does not open the list again
            QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));
        }
    }
    /// The Enter that opens a text dialog does not save it, and the Enter that saves it does not open it again from the row underneath.
    /// Before the change: both.
    void aHeldEnterSavesATextDialogOnce() {
        SettingsFixture f;
        f.startSettings();
        SettingsOverlay* s = f.openSettings();
        s->focusRow(QStringLiteral("mosqueName"));
        ChangeLog log(f.cfg());
        f.hold(Qt::Key_Return);
        auto* d = qobject_cast<TextDialog*>(f.ov().top());
        QVERIFY(d);
        QVERIFY(log.changes.isEmpty());
        d->edit()->setText(QStringLiteral("مسجد الهدى"));
        f.hold(Qt::Key_Return);
        QCOMPARE(f.cfg().config().mosqueName, QStringLiteral("مسجد الهدى"));
        QCOMPARE(log.changes.size(), 1);
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));
    }
    /// The Enter that gives the PIN does nothing in the settings it opens.
    /// Before the change: it opens the focused row.
    void aHeldEnterOnThePinPadOpensTheSettingsAndNoMore() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        f.key(Qt::Key_F3);
        auto* s = qobject_cast<SettingsOverlay*>(f.ov().find(QStringLiteral("settings")));
        QVERIFY(s && s->isLocked());
        f.typeAscii(QStringLiteral("2468"));
        f.sendKey(QEvent::KeyPress, Qt::Key_Return, false);
        f.repeatKey(Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLocked(), 20000);
        s->focusRow(QStringLiteral("mosqueName"));
        f.repeatKey(Qt::Key_Return);
        f.sendKey(QEvent::KeyRelease, Qt::Key_Return, false);
        QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));
    }
    /// "Check now" held while the check ends: one check, and nothing is installed. Before the change: the repeats install it.
    void aHeldEnterOnCheckNowNeverInstalls() {
        for (const int key : {int(Qt::Key_Return), int(Qt::Key_Space)}) {
            SettingsFixture f;
            f.startSettings();
            FakeUpdate fake;
            f.hub->setUpdateBackend(&fake);
            fake.st.version = QStringLiteral("9.9.9");
            fake.set(UpdateStatus::Phase::Idle);
            SettingsOverlay* s = f.openSettings();
            s->setTab(Tab::Update);
            s->focusRow(QStringLiteral("update.action"));
            f.sendKey(QEvent::KeyPress, key, false);
            f.repeatKey(key);
            QCOMPARE(fake.checks, 1);
            fake.set(UpdateStatus::Phase::Ready);
            f.repeatKey(key);
            f.sendKey(QEvent::KeyRelease, key, false);
            QCOMPARE(fake.checks, 1);
            QCOMPARE(fake.installs, 0);
        }
    }
    /// The time question is answered once, and the switch underneath it does not move. Before the change: the repeats turn it over.
    void aHeldKeyAnswersTheTimeQuestionOnce() {
        for (const int key : {int(Qt::Key_Return), int(Qt::Key_Space)}) {
            SettingsFixture f;
            f.startSettings();
            FakeTime fake;
            f.hub->setTimeProposalBackend(&fake);
            SettingsOverlay* s = f.openSettings();
            s->setTab(Tab::Update);
            s->focusRow(QStringLiteral("update.auto"));
            TimeProposalInfo info;
            info.id = 7;
            fake.set(info);
            QVERIFY(f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
            f.repeatKey(key);   // a key held from before the question came answers nothing
            QCOMPARE(fake.declined, 0);
            f.key(Qt::Key_Left);
            f.hold(key);
            QCOMPARE(fake.confirmed, 7);
            QVERIFY(!f.ov().isOpen(QString::fromLatin1(dialog_ids::kTimeConfirm)));
            QCOMPARE(f.ov().top(), static_cast<shell::Overlay*>(s));
            QVERIFY(f.cfg().config().updateAuto);
        }
    }

    // 1.0.6, E-1b: the time typed at the wall is behind the PIN: the model itself refuses while it is locked, whatever screen asks.
    void aTypedTimeIsNeitherBegunNorSavedWhileTheModelIsLocked() {
        SettingsFixture f;
        f.startSettings();
        FakePort port;
        port.reading = readingOf(wallAt(12, 0), 0, time::TimeQuestion::None);
        SettingsModel m(f.env());
        m.setTimePort(&port);
        int confirmed = 0;
        f.hub->services.timeConfirmed = [&] { ++confirmed; };
        QVERIFY(!m.beginWallEntry(wallAt(9, 0)).has_value());
        QCOMPARE(port.begins, 0);
        QVERIFY(port.beginWallEntry(wallAt(9, 0)).ok());   // held by core, by whatever way
        QVERIFY(!m.wallEntry().has_value());
        const common::Status s = m.setTimeAtWall(port.lastId);
        QVERIFY(!s.ok());
        QCOMPARE(QString::fromStdString(s.error().code), QString::fromLatin1(codes::kLocked));
        QCOMPARE(port.saved.size(), 0);
        QCOMPARE(confirmed, 0);
        m.unlock();
        QVERIFY(m.wallEntry().has_value());
        QVERIFY(m.setTimeAtWall(port.lastId).ok());
        QCOMPARE(port.saved.size(), 1);
        QCOMPARE(confirmed, 1);
    }
};

QTEST_MAIN(TestSettingsUi)
#include "test_settings_ui.moc"
