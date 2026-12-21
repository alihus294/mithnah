// Staging: where a verified update waits for the launcher (DIRECTOR-VERDICT "Updates": "verified files wait in staging\").
// The layout and format are the launcher's contract, launcher/README.md sections 1, 3 and 7 (work order 6A); `updateDir` below is
// R\update (R = install folder):
//
//   update\staging.tmp\              work area while a package is verified and extracted (deleted at the start of every staging run)
//   update\staging\                  the complete staged update, made by ONE directory rename of staging.tmp\ after every check passed
//       staging.txt                  "mithnah-staging 1" descriptor listing EVERY file of the complete new tree (full and delta alike):
//                                        mithnah-staging 1
//                                        version 1.4.0
//                                        base 1.3.2                      (delta only)
//                                        file <sha512 hex> <size> <path>  (one per file, manifest order; path is the rest of the line)
//       files\<path>                 payload files ("source":"package"); a file absent here is taken from app\<path> by the launcher
//   update\bad-versions.txt          written by the launcher ("mithnah-bad-versions 1" + one version per line); never staged again
//
// To replace a staged update: staging.tmp\ is filled and verified first, then staging\ is deleted and staging.tmp\ renamed onto it
// (README section 3). A power cut leaves either no staging\ or a complete one; a leftover staging.tmp\ is ignored by the launcher and
// deleted by the next staging run. Only call this while the app runs, after its healthy signal (launcher/README.md sections
// 1 and 3: until then staging\ still belongs to the launcher).
#pragma once

#include <QByteArray>
#include <QString>

#include <optional>
#include <string>
#include <vector>

#include "common/result.h"
#include "storage/file_ops.h"
#include "update/package.h"

namespace mithnah::update {

constexpr const char* kStagingDir = "staging";
constexpr const char* kStagingTmpDir = "staging.tmp";
constexpr const char* kStagingDescriptor = "staging.txt";
constexpr const char* kStagedFilesDir = "files";
constexpr const char* kBadVersionsFile = "bad-versions.txt";
constexpr const char* kLastResultFile = "last-result.txt";
/// ApplyResult::reason of a build that a power cut ended. From this many in a row on (count >= 3) the app stops arming that version by itself.
constexpr const char* kReasonBuildInterrupted = "build_interrupted";
constexpr int kMaxInterruptedBuilds = 3;
/// The same limit for Kind::Rejected with a count: packages of one version that the launcher had to throw away, in a row.
constexpr int kMaxDiscards = 3;

struct StagedUpdate {
    Version version;
    QString dir;  ///< absolute path of update\staging
};

/// Verifies `mupPath` (package.h, every check; update\bad-versions.txt is added to ctx.badVersions) and, only if all pass, publishes it
/// as update\staging. When verification or writing fails, an existing staged update is left as it was and staging.tmp\ is removed.
/// Only the last step (delete staging\, rename; retried for up to 750 ms each) can fail with the older staged update already gone:
/// errors::kIo, nothing staged, stage again. A refused package is not a bad version: nothing is written to bad-versions.txt.
/// Blocking, worker thread only: every file and folder is flushed to the disk first (README "Staging layout" has the cost).
/// `expected` (rulings 611, 617): the version a person confirmed. A package that passes every check but whose signed manifest names another one
/// is errors::kNotConfirmed, decided before anything is published, so an update staged earlier stays as it was. Nothing: any version that passes.
common::Result<StagedUpdate> stagePackage(const QString& mupPath, const VerifyContext& ctx, const QString& updateDir,
                                          storage::FileOps& files = storage::platformFileOps(), const std::optional<Version>& expected = std::nullopt);

/// The staged update, if any (nothing when update\staging is absent). A staging\ without a readable descriptor header is an error
/// (errors::kIo); the launcher refuses such a directory too.
common::Result<std::optional<StagedUpdate>> readStaged(const QString& updateDir);

/// Ruling 689: the staged update as the launcher would take it. Nothing (and `refused` says why: "not_newer" or "bad_version") when the staged
/// version is not strictly newer than `installed` or is in update\bad-versions.txt (launcher/README.md section 3 refuses both); staging\ is left as it
/// is (ruling 855 Q3: the app gains no write path into staging\, the launcher throws it away at its next start). Errors as readStaged.
common::Result<std::optional<StagedUpdate>> readStagedFor(const QString& updateDir, const Version& installed, std::string* refused = nullptr);

/// Rulings 668, 659 and 855 (Q10), "not staging again": does update\staging hold exactly what the signed manifest of `mupPath` describes? Every check
/// before an install still runs: the package passes checks 1 to 6 (package.h verifyManifestOnly, with bad-versions.txt added as stagePackage adds it);
/// staging.txt is byte for byte the descriptor of that manifest (never trusted alone: it is not signed); every "package" file under staging\files\ has
/// the manifest's size and SHA-512; nothing else is under staging\files\, and staging\ holds nothing but staging.txt and files\. Reads only.
/// `intact` false: `why` names the first check that failed ("package <code>", "descriptor", "files", "hash <path>", "cancelled"); stage afresh.
struct StagedCheck {
    bool intact = false;
    std::string why;
};
StagedCheck checkStaged(const QString& mupPath, const VerifyContext& ctx, const QString& updateDir);

/// Removes staging.tmp\ and staging\.
common::Result<void> clearStaging(const QString& updateDir);

/// staging.txt bytes for a manifest.
QByteArray renderStagingDescriptor(const Manifest& manifest);

/// update\bad-versions.txt, read by the launcher's own rule: every line that is an N.N.N version counts, whatever else is in the file. A file
/// that is missing or cannot be read gives none (the launcher itself still refuses a bad version, and applies nothing while it cannot read the
/// list). Feed into VerifyContext::badVersions.
std::vector<Version> readBadVersions(const QString& updateDir);

/// update\last-result.txt: how the last apply ended (launcher/README.md section 7 has every value and what the app does about it).
struct ApplyResult {
    enum class Kind {
        Confirmed,     ///< `version` runs and was healthy
        RolledBack,    ///< `version` failed its trial: the previous one is back, `version` is in bad-versions.txt
        Rejected,      ///< `version` was refused, its staged files are gone. count > 0: not its fault, stage it again (kMaxDiscards)
        BaseMismatch,  ///< the delta does not fit the installed files; staged files gone, `version` is NOT bad: take its full package
        Postponed,     ///< still staged; reason build_interrupted: the power went during the build, `count` times in a row
    };
    Kind kind = Kind::Rejected;
    QString version;  ///< as written; "unknown" if staging.txt could not be parsed
    QString reason;   ///< "-" when confirmed
    int count = 0;    ///< Postponed: builds cut in a row; Rejected: packages thrown away in a row. Two series, told apart by `kind`
};
/// Nothing if there is no such file, or it is not one (an unknown format, a kind this version does not know).
std::optional<ApplyResult> readApplyResult(const QString& updateDir);

}  // namespace mithnah::update
