// The launcher's on-disk text formats (launcher/README.md sections 2, 3, 3b, 6, 7): tree manifest, staging descriptor, armed marker,
// journal, bad-version list, last-result. Parsers are total: any input gives a value or an error, never a crash. Pure C++17, no Qt, no OS.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/common/result.h"

namespace mithnah::launcher {

using common::Error;
using common::Result;
using common::Status;

// Error codes ("area.reason"); last-result.txt carries some of them as the reason.
inline constexpr const char kErrMalformed[] = "staging.malformed";
inline constexpr const char kErrHashMismatch[] = "staging.hash_mismatch";
inline constexpr const char kErrBaseMismatch[] = "staging.base_mismatch";
inline constexpr const char kErrIncomplete[] = "staging.incomplete";
inline constexpr const char kErrBadVersion[] = "staging.bad_version";
inline constexpr const char kErrSameVersion[] = "staging.same_version";
inline constexpr const char kErrNotNewer[] = "staging.not_newer";
inline constexpr const char kErrBuildIo[] = "build.io";
inline constexpr const char kErrIo[] = "launcher.io";
inline constexpr const char kErrJournal[] = "journal.malformed";
inline constexpr const char kErrNoRollbackSource[] = "rollback.no_source";
inline constexpr const char kErrTrialUnrecorded[] = "trial.unrecorded";
inline constexpr const char kBuildInterrupted[] = "build_interrupted";
inline constexpr const char kConfirmed[] = "confirmed";  // reason of a trial journal: the version was healthy

struct ManifestEntry {
    std::string sha512;  ///< 128 lowercase hex
    std::uint64_t size = 0;
    std::string path;  ///< relative, '/' separators, validated
};

struct TreeManifest {
    std::string version;
    std::string base;  ///< staging only, optional
    std::vector<ManifestEntry> files;
};

enum class ManifestKind { Tree, Staging };

/// Parses `app\.mithnah-tree` (Tree) or `staging\staging.txt` (Staging). Every rule of README section 2 is enforced.
Result<TreeManifest> parseManifest(const std::string& text, ManifestKind kind);
/// Serializes as a Tree manifest (no base line); parseManifest(serializeTree(m), Tree) round-trips.
std::string serializeTree(const TreeManifest& m);

/// The path rules P1-P11 of docs/rebuild/UPDATE-PACKAGE-RULES.md: the same verdict as the app's validatePackagePath (core/update/path_rules.h) on every
/// path, in both directions (ruling 447). tests/unit/launcher/test_launcher_rules.cpp runs the shared vectors through it.
bool isSafeRelativePath(const std::string& path);
/// True if Win32 maps this file or folder name (UTF-8, one segment) to a device in any folder: CON, PRN, AUX, NUL, CONIN$, CONOUT$,
/// CLOCK$, COM0-9 and LPT0-9 (also with the superscript digits 1, 2, 3), in any case, with or without an extension, with spaces before
/// the dot ignored ("CON .txt"), and with U+0131 for the I of CONIN$, as the app's rule has it. The one copy of this rule: isSafeRelativePath and the data-folder rule (data_dir.h) both use it.
bool isReservedDeviceName(const std::string& segment);
bool isValidVersion(const std::string& version);
/// True if `version` is strict "N.N.N" (what 6B stages and the installer writes), the only form the launcher can put in order.
bool isOrderedVersion(const std::string& version);
/// Is `candidate` a later version than `installed`? Compared number by number (1.10.0 > 1.9.0). A candidate that is not N.N.N is never
/// newer (fail closed). An installed version that is not N.N.N ("unknown": app/ without a tree file) is older than any N.N.N.
bool isNewerVersion(const std::string& candidate, const std::string& installed);
/// ASCII case folding (NTFS compares names case-insensitively).
std::string foldCase(const std::string& s);

/// update/armed (README section 3b): the app's permission to apply the staged update now.
struct ArmedMarker {
    std::string version;         ///< the staged version the app armed
    std::int64_t utcMs = 0;      ///< OS clock when it was written, ms since 1970 UTC
    std::int64_t uptimeMs = 0;   ///< GetTickCount64() when it was written
};
/// The launcher's reading of the same two clocks.
struct ArmClock {
    std::int64_t utcMs = 0;
    std::int64_t uptimeMs = 0;
};
inline constexpr std::int64_t kArmedMaxAgeMs = 10 * 60 * 1000;

Result<ArmedMarker> parseArmedMarker(const std::string& text);
/// What tells one arming from the next: both times, "<utc_ms> <uptime_ms>".
std::string markerId(const ArmedMarker& marker);
/// "" if the marker allows applying `stagedVersion` now, else why not (for the log): version | future | stale. BOTH clocks must say that
/// the marker is 0..10 minutes old, so a PC clock that was set back, set forward or lost its battery can only ever refuse.
std::string armedRefusal(const ArmedMarker& marker, const std::string& stagedVersion, const ArmClock& now);

enum class Phase { Build, Swap, Trial, Rollback };

struct Journal {
    Phase phase = Phase::Build;
    std::string version;
    std::string previous = "unknown";
    int attempts = 0;
    /// rollback: why (README section 7 codes). build: how the attempt of `marker` ended: "-" = it did not (it is running, or was cut),
    /// build.io = with an error, build_interrupted = it was cut and that is dealt with. trial: "confirmed" = it was healthy.
    std::string reason = "-";
    std::string marker;        ///< build: the armed marker (markerId()) that `attempts` was last counted for; "" = none
    int interrupted = 0;       ///< build: how many builds of this version in a row were cut (README section 3)
    bool restored = false;     ///< rollback: the data folder is back as it was; never restored a second time
};

Result<Journal> parseJournal(const std::string& text);
std::string serializeJournal(const Journal& j);
const char* phaseName(Phase p);

/// bad-versions.txt: every line that is an N.N.N version counts, whatever else is in the file (a damaged header, blank lines, garbage), each
/// version once. So a rewrite keeps the valid lines and drops only the garbage. (A file that cannot be READ is another matter: README section 7.)
std::vector<std::string> parseBadVersions(const std::string& text);
std::string serializeBadVersions(const std::vector<std::string>& versions);

struct LastResult {
    std::string result;  ///< confirmed | rolled-back | rejected | base-mismatch | postponed
    std::string version;
    std::string reason;
    int count = 0;  ///< how many times in a row: postponed the builds that were cut, rejected the packages thrown away; 0 = no such line
};
std::string serializeLastResult(const LastResult& r);
Result<LastResult> parseLastResult(const std::string& text);

}  // namespace mithnah::launcher
