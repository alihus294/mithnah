// The launcher's event names: ONE table, owned by the launcher (launcher/README.md section 4b). Every line of update\launcher.log is
// "<local time> event=<name> key=value ...". launcher.exe, its tests and the consumers of the log (tools/ci/rehearsal.py, tests/acceptance,
// tests/soak) all name events by this table; nothing else may spell `event=` in the launcher's sources (tools/ci/test/test_launcher_events.py).
//
//   Normal  part of a clean run's story (a start, an update applied, a stop ...). The rehearsal lets it pass.
//   Fault   something went wrong or was refused. The rehearsal's check "launcher: no rollback, rejection or failed step" fails on any one of them, even
//           if a later attempt went well. The soak and the acceptance run look for fewer: app.failed, backoff and app.start_failed, and the number of
//           app.started; they do not fail on every Fault.
//
// Plain C++ (only <cstdio> and <string>), no Win32, no Qt. The producer-side test tests/unit/launcher/test_launcher_events.cpp makes the
// launcher emit every name of this table and writes the lines to tests/fixtures/launcher/, which the consumers' tests read.
//
// launcher.exe is replaced only by the installer, so walls in the field keep an old launcher next to a newer app and the other way round: a
// name or a line text that a released launcher writes never changes, and a name is never removed (a consumer keeps a "legacy:" entry for it).
#pragma once

#include <cstdio>
#include <string>

#define MITHNAH_LAUNCHER_EVENTS(X) \
    /* the launcher process (launcher/main.cpp; the lines are built by the functions below) */ \
    X(LauncherStart, "launcher.start", Normal) \
    X(LauncherDataDir, "launcher.data_dir", Normal) \
    X(LauncherExit, "launcher.exit", Normal) \
    X(LauncherRefused, "launcher.refused", Fault) \
    /* the supervisor (launcher/core/supervisor.cpp) */ \
    X(PrepareFailed, "prepare.failed", Fault) \
    X(PrepareGaveUp, "prepare.gave_up", Fault) \
    X(AppStartFailed, "app.start_failed", Fault) \
    X(AppStarted, "app.started", Normal) \
    X(AppQuit, "app.quit", Normal) \
    X(Stop, "stop", Normal) \
    X(AppApplyUpdate, "app.apply_update", Normal) \
    X(AppRestart, "app.restart", Normal) \
    X(AppFailed, "app.failed", Fault) \
    X(Backoff, "backoff", Fault) \
    X(RollbackFailed, "rollback.failed", Fault) \
    X(TrialConfirmed, "trial.confirmed", Normal) \
    X(ConfirmFailed, "confirm.failed", Fault) \
    X(Oversleep, "oversleep", Normal) \
    /* the update applier (launcher/core/update_applier.cpp) */ \
    X(Journal, "journal", Normal) \
    X(TreeUnreadable, "tree.unreadable", Fault) \
    X(CleanupFailed, "cleanup.failed", Fault) \
    X(UpdateStaged, "update.staged", Normal) \
    X(UpdatePostponed, "update.postponed", Normal) \
    X(UpdateSpace, "update.space", Normal) \
    X(BadVersionsUnreadable, "bad_versions.unreadable", Fault) \
    X(BadVersionsFailed, "bad_versions.failed", Fault) \
    X(OldTreeChecked, "old_tree.checked", Normal) \
    X(UpdateRejected, "update.rejected", Fault) \
    X(DiscardsFailed, "discards.failed", Fault) \
    X(JournalUnreadable, "journal.unreadable", Fault) \
    X(JournalForeign, "journal.foreign", Fault) \
    X(JournalLost, "journal.lost", Fault) \
    X(BuildFailed, "build.failed", Fault) \
    X(LastResultFailed, "last_result.failed", Fault) \
    X(SwapObsolete, "swap.obsolete", Fault) \
    X(SwapAppNewInvalid, "swap.app_new_invalid", Fault) \
    X(SwapRenameFailed, "swap.rename_failed", Fault) \
    X(SwapUndone, "swap.undone", Fault) \
    X(RestoreFailed, "restore.failed", Fault) \
    X(UpdateConfirmed, "update.confirmed", Normal) \
    X(ConfirmUnfinished, "confirm.unfinished", Fault) \
    X(UpdateRollback, "update.rollback", Fault)

namespace mithnah::launcher {

/// The name of one event of the table above, and nothing else: its only constructor is private (friend EventNames), so a string literal, a std::string
/// or any other text does NOT compile where an EventName is wanted (eventLine("brand.new") is an error). The only values are event::Xyz below, one per
/// row. A constant expression of one pointer: no dynamic initialisation, nothing for launcher.exe to run at load time.
class EventName {
public:
    constexpr const char* text() const { return text_; }

private:
    constexpr explicit EventName(const char* text) : text_(text) {}
    const char* text_;
    friend struct EventNames;
};

struct EventNames {
#define MITHNAH_LAUNCHER_EVENT_MEMBER(id, name, kind) static constexpr EventName id{name};
    MITHNAH_LAUNCHER_EVENTS(MITHNAH_LAUNCHER_EVENT_MEMBER)
#undef MITHNAH_LAUNCHER_EVENT_MEMBER
};

/// The name of every event as a constant: event::AppStarted is "app.started".
namespace event {
#define MITHNAH_LAUNCHER_EVENT_NAME(id, name, kind) inline constexpr EventName id = EventNames::id;
MITHNAH_LAUNCHER_EVENTS(MITHNAH_LAUNCHER_EVENT_NAME)
#undef MITHNAH_LAUNCHER_EVENT_NAME
}  // namespace event

/// The start of a log line: "event=<name>". Every key=value pair that follows begins with one space. Only a name of the table is accepted.
inline std::string eventLine(EventName name) { return std::string("event=") + name.text(); }

// The lines of launcher/main.cpp (Win32 only), built here so that the producer-side test writes them exactly as the exe does.
inline std::string startLine(long long splashPaintedMs) { return eventLine(event::LauncherStart) + " splash_painted_ms=" + std::to_string(splashPaintedMs); }
/// `source` = "flag", "appdata" or "fallback" (core/data_dir.h). Never the folder itself: it holds the user name.
inline std::string dataDirLine(const char* source) { return eventLine(event::LauncherDataDir) + " source=" + source; }
inline std::string exitLine(int code) { return eventLine(event::LauncherExit) + " code=" + std::to_string(code); }
/// `reason` = kRefuseDataDir or kRefuseAppDataDir (core/data_dir.h), never the value.
inline std::string refusedLine(const char* reason) { return eventLine(event::LauncherRefused) + " reason=" + reason; }

/// One line of launcher.log as the file holds it: the stamp (local time), one space, the text, CR LF.
inline std::string stampedLine(unsigned year, unsigned month, unsigned day, unsigned hour, unsigned minute, unsigned second, unsigned millisecond,
                               const std::string& text) {
    char stamp[48];
    std::snprintf(stamp, sizeof stamp, "%04u-%02u-%02uT%02u:%02u:%02u.%03u ", year, month, day, hour, minute, second, millisecond);
    return stamp + text + "\r\n";
}

}  // namespace mithnah::launcher
