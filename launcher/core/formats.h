// The launcher's on-disk text formats (launcher/README.md sections 2, 3, 6, 7): tree manifest, staging descriptor, journal,
// bad-version list, last-result. Parsers are total: any input gives a value or an error, never a crash. Pure C++17, no Qt, no OS.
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
inline constexpr const char kErrBadVersion[] = "staging.bad_version";
inline constexpr const char kErrSameVersion[] = "staging.same_version";
inline constexpr const char kErrBuildIo[] = "build.io";
inline constexpr const char kErrIo[] = "launcher.io";
inline constexpr const char kErrJournal[] = "journal.malformed";
inline constexpr const char kErrNoRollbackSource[] = "rollback.no_source";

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

/// README section 2 path rule. Exposed for tests.
bool isSafeRelativePath(const std::string& path);
bool isValidVersion(const std::string& version);
/// ASCII case folding (NTFS compares names case-insensitively).
std::string foldCase(const std::string& s);

enum class Phase { Build, Swap, Trial, Rollback };

struct Journal {
    Phase phase = Phase::Build;
    std::string version;
    std::string previous = "unknown";
    int attempts = 0;
    std::string reason = "-";  ///< rollback reason (README section 7 codes)
};

Result<Journal> parseJournal(const std::string& text);
std::string serializeJournal(const Journal& j);
const char* phaseName(Phase p);

/// bad-versions.txt. A missing or unparsable file reads as an empty list (the list only ever adds safety).
std::vector<std::string> parseBadVersions(const std::string& text);
std::string serializeBadVersions(const std::vector<std::string>& versions);

struct LastResult {
    std::string result;  ///< confirmed | rolled-back | rejected
    std::string version;
    std::string reason;
};
std::string serializeLastResult(const LastResult& r);
Result<LastResult> parseLastResult(const std::string& text);

}  // namespace mithnah::launcher
