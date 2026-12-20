// The exit codes between mithnah.exe and launcher.exe, in one place (launcher/README.md section 4 is this table in words).
// Plain C++: no includes, no Win32, no Qt, nothing to link. The launcher core, the app and the tests include it; nothing may spell these numbers
// again (tools/ci/test/test_exit_codes.py). tools/ci/rehearsal.py reads the app's log line "armed <version> (<reason>): exit 75", which the app
// builds from kExitApplyUpdate.
//
// An old launcher stays in the field next to a newer app (only the installer replaces launcher.exe): a value here never changes.
#pragma once

namespace mithnah::launcher {

/// The operator quit the app: the launcher exits 0 too.
inline constexpr int kExitQuit = 0;
/// "Apply the staged update now" (the app chose a quiet moment and wrote the armed marker, README section 3b). Without a valid marker: only a restart.
inline constexpr int kExitApplyUpdate = 75;
/// "Restart me" (the weekly restart): start again at once, no backoff.
inline constexpr int kExitRestart = 76;
/// The app only: an uncaught exception in main(). The launcher treats it as a crash (restart with backoff; rollback during an update trial).
inline constexpr int kExitFatal = 70;
/// The app only: a command line the app refuses. The launcher treats it as a crash too.
inline constexpr int kExitBadCommandLine = 2;

}  // namespace mithnah::launcher
