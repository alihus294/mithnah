// The settings as DATA: which row exists, what it shows, what writing it does. No widgets and no painting, so the table-driven test can
// walk every setting and prove it writes the expected config leaf, and so the screen (settings_overlay.h) stays a thin painter.
//
// Rules the model enforces for every caller:
//  - nothing changes before unlock(): the screen unlocks after the PIN gate (core/security) opened it; a model that was never unlocked
//    returns "settings.locked" from every mutation, including import (config replaceAll) and PIN flows are separate objects (pin_flow.h);
//  - every config change is ONE ConfigStore::update(), origin Wall; a refused change (strict validation, read-only store, failed save)
//    returns the store's error and leaves the config as it was, so the row shows the true value on the next read;
//  - the rows read the live config/secrets on every call: nothing is cached, a phone edit or an undo shows up at once.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "common/clock.h"
#include "common/result.h"
#include "config/config_store.h"
#include "security/secrets_store.h"
#include "library/library_service.h"
#include "settings/hub.h"
#include "settings/strings_ar.h"
#include "settings/time_port.h"
#include "storage/file_ops.h"
#include "time/time_source.h"

namespace mithnah::settings {

/// The sections of the settings, in the order of the list at the right of the screen.
enum class Tab { Mosque = 0, Screen, Prayer, Place, Time, Phones, Update, Backup };
inline constexpr int kTabCount = 8;

/// Clock: the date (label) and the time (value) of this PC, shown large (the time tab).
enum class RowKind { Header, Info, Choice, Toggle, Stepper, Text, Action, Clock };

struct Row {
    QString id;
    RowKind kind = RowKind::Info;
    QString label;
    QString value;       ///< the current value as text (Choice, Text, Info, Stepper)
    QString hint;        ///< a second small line (Info rows and warnings)
    bool on = false;     ///< Toggle
    int step = 0, min = 0, max = 0;  ///< Stepper
    bool enabled = true;
    bool danger = false;
    bool newGroup = false;   ///< it starts a ground of its own although no heading stands above it (the rows of a group lie on one ground)
    bool compact = false;   ///< a Clock row drawn smaller, so a warning screen keeps its questions and steps on screen (ruling 206)
    bool half = false;   ///< an Action or a Clock that shares its line with the next half row (side by side; the first at the right)
    bool answersTime = false;   ///< an Action that confirms a time (the wall's or Windows'): never the focus a tab opens on (ruling 151)
    bool seenBeforeEnter = false;   ///< an Action that does something heavy (the update's install): an Enter on it out of view only scrolls to it, as for answersTime, but it is a focus like any other (1.0.4 row 39)
    bool third = false;   ///< an Action that shares its line with the two next/previous `third` rows (three in one row; the first at the right)
    QString shortLabel = QString();   ///< the label of a `third` row where the full one does not fit its button (the same answer without its last word); for an Info row the shorter text of its hint
    bool lead = false;    ///< an Info that is the open time question: drawn at the size of a row label
    int essential = 0;    ///< what ruling 691 puts in view when the tab opens: 1 always, 2 unless the text size is x-large; 0 nothing
    bool focusable() const { return kind != RowKind::Header && kind != RowKind::Info && kind != RowKind::Clock && enabled; }
};

struct Choice {
    QString id;
    QString label;
};

struct TextSpec {
    QString title;
    /// What stands under the field: the layout line (Str::TypeHint) and, for the announcement only, the phone line by the phone's real state.
    /// Paragraphs are separated by "\n"; the dialog drops lines from the end when the window is too small (ruling 663).
    QString hint;
    /// The same with the Latin-letters line in place of the layout line: shown while the text has Latin letters and no Arabic letter (ruling 645).
    QString hintLatin;
    QString initial;
    int maxChars = 0;
    /// Said beside the field when the text is empty and the row does not take an empty text (the mosque's name); empty: an empty text is allowed.
    QString emptyMessage;
};

/// The services the model works on (all outlive it).
struct ModelEnv {
    config::ConfigStore* config = nullptr;
    security::SecretsStore* secrets = nullptr;
    const common::Clock* clock = nullptr;     ///< now, as the wall shows it
    const common::Clock* osClock = nullptr;   ///< the PC's own: the stamps of the exports, and what secrets.json was stamped with
    SettingsHub* hub = nullptr;
    QString dataDir;
    /// The wall's one TimeSource (how far the time can be trusted, its zone, the confirmation), looked up when it is needed: it may be installed late or not at all.
    std::function<time::TimeSource*()> timeSource;
    /// The library service of this window: the own items and favourites that travel in the backup, and the content folder (cities, marjas) the
    /// import of an old settings file needs. Null where the library is not built in (the backup is then the config alone).
    library::LibraryService* library = nullptr;
    /// Every file the model writes (the logo, the exports, the restore marker) and reads back (an import) goes through this seam (ruling 119). Null: the
    /// real file system, which is what the app uses; tests put an in-memory one here to cut the power after any step.
    storage::FileOps* fileOps = nullptr;
};

/// One data-driven setting (a toggle, a choice, a stepper or a text). Special screens (PIN, devices, files) are model methods below.
struct SettingDef {
    QString id;
    Tab tab = Tab::Mosque;
    RowKind kind = RowKind::Toggle;
    Str label = Str::Title;
    /// The config leaves one change of this setting writes (the test asserts the ConfigStore diff equals this set). The announcement's text also switches
    /// `features.announcementBanner` on when it is off: that leaf belongs to the switch's own row.
    QStringList leafKeys;
    std::function<bool(const config::Config&)> visible;  ///< empty: always

    std::function<bool(const config::Config&)> getBool;
    std::function<void(config::Config&, bool)> setBool;

    std::function<QVector<Choice>(const ModelEnv&, const config::Config&)> choices;
    std::function<QString(const ModelEnv&, const config::Config&)> current;
    std::function<void(const ModelEnv&, config::Config&, const QString&)> setChoice;

    int min = 0, max = 0;
    std::function<int(const config::Config&)> getInt;
    std::function<void(config::Config&, int)> setInt;

    std::function<QString(const config::Config&)> getText;
    std::function<void(config::Config&, const QString&)> setText;
    int maxChars = 0;
    Str hint = Str::TextNone;
};

namespace codes {
inline constexpr char kLocked[] = "settings.locked";
inline constexpr char kUnknownRow[] = "settings.unknown_row";
inline constexpr char kFile[] = "settings.file";
inline constexpr char kImportInvalid[] = "settings.import_invalid";
inline constexpr char kImportCutShort[] = "settings.import_cut_short";   ///< a backup of this app that was cut short (ruling 824(c)): not a file that never was one
inline constexpr char kImportNewer[] = "settings.import_newer";
inline constexpr char kImportOld[] = "settings.import_old";
inline constexpr char kImportTooBig[] = "settings.import_too_big";
inline constexpr char kLogoNotPng[] = "settings.logo_not_png";
inline constexpr char kLogoTooBig[] = "settings.logo_too_big";
inline constexpr char kImamListFull[] = "settings.imam_list_full";   ///< config::kMaxImamList names are there: one is deleted before another is added
inline constexpr char kClockUnavailable[] = "settings.clock_unavailable";
inline constexpr char kImportMarker[] = "settings.import_marker";   ///< the restore marker could not be written: nothing was changed (ruling 110)
inline constexpr char kClockBeforeBuild[] = "time.clock_before_build";      ///< core/time: the time shown is before the build, «نعم» is refused
inline constexpr char kClockMoved[] = "settings.clock_moved";   ///< the time under the buttons is not the time that was read: nothing was answered
}  // namespace codes

/// The tab that holds the row «تراجع عن آخر تغيير» (`undo.last`): the second line of the undo toast names it (UX-D22, ruling 818). A test pins that the row is there.
inline constexpr Tab kUndoRowTab = Tab::Backup;
/// The string of a section's name (its item in the list).
Str tabStr(Tab tab);
/// The second line of the «تم الحفظ» toast: «أو اختر «تراجع عن آخر تغيير» في قسم «النسخ والدعم».» The row's label and the section's name come from the strings the row and the list
/// are drawn with, never typed a second time.
QString undoRowHint();

/// The Arabic name of a method id (the 16 of content/data/methods.json); the id itself for an unknown one.
QString methodNameAr(const QString& methodId);

/// What is still wrong with the time after an answer that did not clear every warning (M-G5 Phase 0, R-0): the date older than this build first,
/// then the zone. Said instead of «تم تأكيد الوقت» by «نعم» and by the panel of a phone's proposal alike.
QString timeStillText(unsigned warnings);
/// The ids in display order ("Auto" first).
QStringList methodIds();

/// «الخميس ١٢ ديسمبر ٢٠٢٦»; «٣:٥٦ م» or «١٥:٥٦» by `clockFormat` (the config's "12" or "24"); and the two together, «الخميس ١٢ ديسمبر ٢٠٢٦، ٣:٥٦ م»,
/// or the time alone when `withDate` is false. The one way a time is written in the settings and in the panel of a phone's time.
QString clockDate(const common::CivilDateTime& t);
QString clockTime(const common::CivilDateTime& t, const QString& clockFormat);
QString clockStamp(const common::CivilDateTime& t, const QString& clockFormat, bool withDate);

/// «٢٠٢٦/١٢/١٢» in the wall's digits: the phones' last-seen date.
QString wallStamp(const common::CivilDateTime& t);

class SettingsModel : public QObject {
    Q_OBJECT
public:
    explicit SettingsModel(ModelEnv env, QObject* parent = nullptr);

    /// Called by the screen once the PIN gate granted (or no PIN is set). Never remembered beyond this object.
    void unlock() { unlocked_ = true; }
    bool unlocked() const { return unlocked_; }

    static const std::vector<SettingDef>& definitions();

    QVector<Row> rows(Tab tab) const { return rows(tab, 0); }
    /// The time tab in the form that fits (ruling 706): 0 as it is, 2 the three answers in one row with short labels where the long ones do not fit,
    /// 3 the zone warning in its one-line name while a question is open, 4 the line of the time before a zone change moved below the answers (ruling 736).
    /// (Level 1 is the overlay's own: no subtitle, tight spacing.) Other tabs ignore it.
    QVector<Row> rows(Tab tab, int timeFit) const;
    const Row* findRow(const QString& rowId) const;  ///< searches every tab; valid until the next call

    // data-driven settings
    QVector<Choice> choices(const QString& rowId) const;
    QString currentChoice(const QString& rowId) const;
    common::Status setChoice(const QString& rowId, const QString& choiceId);
    common::Status toggle(const QString& rowId);
    common::Status setBool(const QString& rowId, bool on);
    common::Status setStep(const QString& rowId, int value);
    common::Status setText(const QString& rowId, const QString& text);
    TextSpec textSpec(const QString& rowId) const;
    /// The text the row holds now (what a text dialog compares with the one it was opened on: a phone may have changed it meanwhile); empty for an
    /// unknown row.
    QString currentText(const QString& rowId) const;
    /// The spec of the dialog that adds an imam's name (no row behind it).
    TextSpec imamAddSpec() const;
    /// The line under the announcement field about writing it from a phone, by the phones' real state: none paired, paired and none connected,
    /// one connected. Never used for another row: only the announcement can be written from a phone (README 4.1).
    QString announcementPhoneHint() const;

    // the imam roster
    QStringList imams() const;
    /// Adds the name and selects it, in one change (1.0.6, S-3). A name that is there already (letter case aside) is only selected. A full list refuses a new
    /// name with codes::kImamListFull (row 37).
    common::Status addImam(const QString& name);
    /// No room for another name; the refusal addImam() gives, for the screen to say it before a name is typed. Ok while there is room.
    common::Status imamListRoom() const;
    common::Status removeImam(const QString& name);

    // undo (settings undo list; the store never undoes security or onboarding fields)
    common::Status undo();

    // logo
    QString logoPath() const;
    storage::FileOps& ops() const { return env_.fileOps ? *env_.fileOps : storage::platformFileOps(); }
    bool hasLogo() const;
    common::Status setLogo(const QString& pngFile);
    common::Status removeLogo();
    static constexpr qint64 kMaxLogoBytes = 2 * 1024 * 1024;
    /// A backup with the own items can be large (100 items of 20000 letters in each of three tabs); the config in it keeps its own limit.
    static constexpr qint64 kMaxBackupBytes = 24 * 1024 * 1024;
    static constexpr int kBackupVersion = 2;

    // backup
    /// Writes mithnah-settings-<date>-<time>.json in `dir`: ONE file with the config, the own items and the favourites (decision 7). Never a
    /// secret: no PIN hash, no device token (they are not in the config nor in the library).
    common::Result<QString> exportConfig(const QString& dir) const;
    /// Restores a backup file (this app's, any version of it). A backup with the own items and favourites restores
    /// all three or none (see library::LibraryService::restoreBackup); the file is only ever read. Needs unlock().
    common::Status importConfig(const QString& file);

    // the time tab (ruling 85; the screen of the question: core/time/README.md)
    struct ClockView {
        common::CivilDateTime wall;   ///< what the app (and the wall) shows as now
        unsigned warnings = 0;        ///< time::TimeWarning bits
        time::TimeTrust trust = time::TimeTrust::Trusted;                     ///< time::trustOf(warnings): the rows follow this and `question`, never the bits
        time::TimeQuestion question = time::TimeQuestion::None;
        std::optional<common::CivilDateTime> windowsWall;       ///< what useWindowsTime() would show; set from 2 minutes of difference, question or not
        std::optional<common::CivilDateTime> wallBeforeChange;  ///< ZoneChanged only: what the wall showed before the change
    };
    /// One reading of the application's clock. It advances the clock's last-seen stamp, so the screen takes it when the tab opens and once a
    /// minute while it is shown, never while painting. No reading (null view) when the app has no clock. All the times of the view come from
    /// this one reading.
    void refreshClock();
    /// The clock is Unset now, asked of the source itself: the tab's own reading (clockView) is not touched, so the first reading of the tab stays its first.
    /// Settings opens on «الوقت» then (1.0.6, E-1a). False without a source.
    bool clockIsUnset() const;
    const std::optional<ClockView>& clockView() const { return clock_; }
    /// "The date and time shown are right": the port's acknowledgeClock(). Needs unlock(). Nothing is answered (kClockMoved) when the time
    /// under the buttons is not the one that was read: Windows' clock was set meanwhile.
    common::Status acknowledgeClock();
    /// "Windows' time is right": the port's useWindowsTime(). Same rules.
    common::Status useWindowsTime();
    /// The date and time typed at the wall (the port's four calls; core holds the entry). Nothing is begun, shown or saved before unlock(): none = locked, or no clock.
    std::optional<time::WallEntryAnswer> beginWallEntry(const common::CivilDateTime& wall);
    std::optional<time::WallEntry> wallEntry() const;
    void cancelWallEntry();
    /// "What was read back is right". No kClockMoved here: the tab's reading is not what is saved, and core voids the entry itself when Windows is set.
    common::Status setTimeAtWall(std::uint64_t id);
    /// The tab is open, or is about to open Windows' dialog: while the last reading is Unset the source is told, so that the set is
    /// asked about afterwards. In any other trust it does nothing.
    void expectManualSet();
    /// Replaces the application's clock for what the tab asks of it (tests: a fake source of the question states the real one does not give yet).
    void setTimePort(TimePort* port) { timePortOverride_ = port; }
    /// «لا، غير صحيحين» on the time tab when the clock is suspect: the steps to mend the time are under the buttons, and the view goes to the first.
    void showClockFix() { clockFixShown_ = true; }
    bool clockFixShown() const { return clockFixShown_; }
    /// The button of Windows' date and time was pressed: the typed steps for a window that does not open stand under it from then on.
    void showWindowsNote() { windowsNoteShown_ = true; }
    /// True when the last reading carried a warning (the date is old or the zone disagrees).
    bool clockSuspect() const { return clock_ && clock_->warnings != 0; }
    /// The kind of screen the last reading gives (trust, question, whether two times show): when it changes under an open tab the focus goes
    /// back to the answer that does no harm.
    int clockShape() const;
    /// The last refreshClock() found the time moved against what the screen showed before it (a clock that was set, not the minute that passed): the
    /// overlay takes the focus off the buttons that confirm a time, so that an Enter meant for the old screen does not confirm the new one.
    bool clockMovedAtLastRefresh() const { return clockMoved_; }
    /// clockDate() and clockTime() in the wall's clock format.
    QString clockDateText(const common::CivilDateTime& t) const;
    QString clockTimeText(const common::CivilDateTime& t) const;

    // phones
    common::Status revokeDevice(const QString& deviceId);
    QString deviceName(const QString& deviceId) const;

    // diagnostics
    common::Result<QString> exportDiagnostics(const QString& dir) const;

    static bool isDefaultLocation(const config::Config& c);
    const ModelEnv& env() const { return env_; }

    /// The person pressed «افحص الآن» (UX-D14): a failure of THAT check is answered in full, while the failure of the wall's own automatic look, with no internet, is said calmly.
    void noteCheckAsked() { checkAsked_ = true; }

private:
    const SettingDef* findDef(const QString& id) const;
    QString lastSeenText(std::int64_t lastSeenUtcMs) const;
    common::Status locked() const;
    common::Status finishImport(config::Config next, std::optional<library::LibraryService::BackupData> libraryData);
    common::Status apply(const std::function<void(config::Config&)>& edit);
    QVector<Row> rowsForDefs(Tab tab) const;
    Row rowFromDef(const SettingDef& d, const config::Config& c) const;
    void addCalcDetails(QVector<Row>& rows) const;
    void addPinRows(QVector<Row>& rows) const;
    void addDeviceRows(QVector<Row>& rows) const;
    void addUpdateRows(QVector<Row>& rows) const;
    void addBackupRows(QVector<Row>& rows) const;
    void addTimeRows(QVector<Row>& rows, int timeFit) const;
    TimePort* port() const;   ///< the override, else the real source of the app (null without one)
    bool shownTimeMoved(const time::TimeReading& now) const;
    public:
    /// "٢٠٢٦/١٢/١٢ ٠٩:٣٠" (Arabic-Indic digits, isolated left-to-right); without the time when `withTime` is false.

private:

    ModelEnv env_;
    std::optional<ClockView> clock_;
    bool unlocked_ = false;
    mutable bool checkAsked_ = false;   ///< a check asked for by the button is not over yet (cleared once the status says up to date, downloading or ready)
    bool clockFixShown_ = false;
    bool windowsNoteShown_ = false;
    bool clockMoved_ = false;
    TimePort* timePortOverride_ = nullptr;
    mutable std::unique_ptr<TimeSourcePort> sourcePort_;
    mutable Row lastFound_;
};

}  // namespace mithnah::settings
