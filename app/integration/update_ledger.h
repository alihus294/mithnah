// The app's own memory of the update path: update-state.json in the data folder. The launcher's last-result.txt is read once after a start
// and deleted (launcher/README.md section 7), so whatever it said that must outlive it is kept here, together with what only the app sees.
//
// Three back-off series, kept apart (rulings 65, 89, 102; core/update/README.md "Notes for the Phase 7 wiring"; CR-1d):
//   buildsCut     `postponed build_interrupted`, count N in a row   -> from 3 (kMaxInterruptedBuilds): stop ARMING this version by itself
//   discards      `rejected` with a count N in a row               -> from 3 (kMaxDiscards): stop STAGING this version by itself
//   badDownloads  packages of this version that failed their own signed manifest (the launcher never sees them; counted here)
//                                                                  -> from 3 (kMaxBadDownloads): stop staging it by itself
// Plus "full package only" after a `base-mismatch`, kept with its version until that version is confirmed, and the night something was last
// armed in (at most one arming per quiet window: an app that arms again right after a failed build would use up its three tries in one night).
//
// The counts are about ONE version: a result or a bad download of another version starts them again; a confirmed version clears them. The
// operator's "check now" and a USB package clear the stops (they are someone at the wall choosing to try again).
//
// And what the wall and the settings say about the last update (D8, ruling 569): the version that last ran here, the version that failed here, and
// one notice, which a newer event replaces. These keys change words only: nothing is staged, armed or refused by them.
//
// Pure data and pure functions: the controller (update_controller.h) loads, changes and saves it.
#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <optional>

#include "mithnah/version.h"
#include "update/quiet_time.h"
#include "update/staging.h"

namespace mithnah::integration {

constexpr int kMaxBadDownloads = 3;
/// How long the wall shows the notice: a day in which the row is drawn (ruling 815), so that everyone who comes to pray in a day can see it.
constexpr int kNoticeMinutes = 24 * 60;

/// The notice of the last update; D8.
enum class UpdateNotice {
    None,
    Updated,      ///< a newer version runs than before
    RolledBack,   ///< a new version failed its trial, and the one before it runs again
};

struct UpdateLedger {
    QString version;            ///< the version the counts and fullOnly are about; empty: none
    int buildsCut = 0;
    int discards = 0;
    int badDownloads = 0;
    bool fullOnly = false;      ///< take the full package of `version`, not its delta (base-mismatch)
    std::int64_t lastArmNight = -1;   ///< see nightOf(); -1: never
    /// When the update now waiting was staged, by the wall's time (for the 48 h grace); -1: unknown, only the night window then (ruling 626).
    /// 1.0.2 and older wrote Windows' own clock here: the controller ignores a value that cannot be true.
    std::int64_t stagedAtMs = -1;
    /// Ruling 672: the version the stamp was taken for. The stamp counts only for that version on the disk; empty: the stamp counts for none.
    /// 1.0.3 and older do not write it (stampVersionMissing): the controller takes `version` for it only when that is the version staged at the start,
    /// else the stamp is dropped, so the reading errs only towards "no grace" (ruling 855).
    QString stagedVersion;
    /// Set by parseLedger alone: the file had no "stagedVersion" key (1.0.3 and older). Not written, not compared.
    bool stampVersionMissing = false;
    /// Row 56 (rulings 717, 751): the operator's request to install ("install now", the stick's «نعم», "check now"), for this staged version only;
    /// empty: none. Consumed in the save before the launcher's marker is written, and ended by any result of the launcher, so that a request never
    /// bypasses the back-off (rulings 65, 89). 1.0.3 and older do not read it: the request is lost there, the safe direction.
    QString requestVersion;
    /// The clock's hold the operator was told when he asked (ruling 751); judged again at the first tick after a restart (requestStands).
    update::ClockHold requestHold = update::ClockHold::None;
    void forgetRequest() {
        requestVersion.clear();
        requestHold = update::ClockHold::None;
    }
    QString lastVersion;        ///< the version that last reached UpdateController::start(); empty: not known (1.0.2 and older do not write it)
    QString failedVersion;      ///< the version that was rolled back here, until that one or a newer one runs; empty: none
    UpdateNotice notice = UpdateNotice::None;
    /// How long the notice still has to be drawn, in minutes of drawn time (ruling 815). Before this change the same key counted minutes of the app running:
    /// the unit is the same, so a ledger of either reads alike, and 1.0.2, which has no such key, ignores it.
    int noticeMinutes = 0;

    bool stopArming() const { return buildsCut >= update::kMaxInterruptedBuilds; }
    bool stopStaging() const { return discards >= update::kMaxDiscards || badDownloads >= kMaxBadDownloads; }
    bool needsAttention() const { return stopArming() || stopStaging(); }
    bool operator==(const UpdateLedger& o) const {
        return version == o.version && buildsCut == o.buildsCut && discards == o.discards && badDownloads == o.badDownloads && fullOnly == o.fullOnly &&
               lastArmNight == o.lastArmNight && stagedAtMs == o.stagedAtMs && stagedVersion == o.stagedVersion && requestVersion == o.requestVersion &&
               requestHold == o.requestHold && lastVersion == o.lastVersion &&
               failedVersion == o.failedVersion &&
               notice == o.notice && noticeMinutes == o.noticeMinutes;
    }
};

/// What the app does after reading last-result.txt.
enum class ResultAction {
    None,            ///< nothing to do (no file, or a refusal where trying again is of no use)
    Updated,         ///< `version` is confirmed
    RolledBack,      ///< `version` failed its trial and is in bad-versions.txt: wait for the next one
    StageAgain,      ///< the launcher threw the package away, not its fault: stage the same version again
    TakeFull,        ///< base-mismatch: fetch or accept the full package of the same version
    ArmAgain,        ///< the build was cut; still staged: arm it at the next quiet window
    NeedsAttention,  ///< one of the series reached 3: stop by itself, the settings panel says "needs attention"
};

/// Applies one last-result.txt to the ledger. `installed` runs now: that it, or an older version, was rolled back is old news and changes nothing.
/// A confirmation or a rollback ends only what is about its own version or an older one (ruling 689): the counts and the stamp of a newer version,
/// staged before the result was read, stay.
ResultAction applyResult(UpdateLedger& ledger, const update::ApplyResult& result, const Version& installed);
/// `before` (the ledger as this start read it) already records `result`: it is a last-result.txt that could not be deleted, read again. Decided by what
/// its first reading wrote: the count of its series (Rejected, Postponed build_interrupted), "full only" (BaseMismatch), the failed version (RolledBack),
/// and for Confirmed the version that last ran here (a confirmation the launcher wrote after the app looked, ruling 689, is about a version that has run).
/// Row 56: such a result does not end a request saved after it.
bool resultAlreadyApplied(const UpdateLedger& before, const update::ApplyResult& result);
/// `installed` runs now. `known`: there was a ledger; without one this is a first install, and nothing is announced. A newer version than the last
/// is announced, also when the ledger is of 1.0.2 or older, which did not name its version; the same or an older one (an installer put it back)
/// is not. It does not wait for the launcher's "confirmed", which is mostly written after the app has looked for it.
void noteRunning(UpdateLedger& ledger, const Version& installed, bool known);
/// The notice was drawn for `minutes` more. True when the notice has ended by that.
bool noticeRan(UpdateLedger& ledger, int minutes);
/// A downloaded or USB package of `version` failed its own signed manifest (it was deleted). True when that makes it stop.
bool countBadDownload(UpdateLedger& ledger, const QString& version);
/// The operator asked again (check now, install now) or put in a USB package: the stops of the current version are lifted.
void operatorRetry(UpdateLedger& ledger);

/// The quiet window an instant belongs to: the local date of (local time - 12 h), so one night from noon to noon. Arming happens at most once
/// per such night.
std::int64_t nightOf(int year, int month, int day, int hour);

QByteArray renderLedger(const UpdateLedger& ledger);
/// Nothing when the bytes are not a ledger (the file is then treated as empty: at worst one more try).
std::optional<UpdateLedger> parseLedger(const QByteArray& bytes);

}  // namespace mithnah::integration
