// One IANA zone from the bundled TZif data: UTC instant -> offset and wall fields, wall fields -> UTC instant, and the list of
// offset changes. The table of the file governs up to its last transition; at and after the last transition the POSIX footer rule
// governs (the same boundary as tests/data/tzif.py, which reproduces tests/golden/tz-offsets.json). Never uses the OS zone
// database, ICU or Qt's QTimeZone. Namespace mithnah::time.
#pragma once

#include "common/civil_date.h"
#include "common/result.h"
#include "time/posix_tz.h"
#include "time/tzif_reader.h"

#include <QString>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mithnah::time {

/// How a wall-clock reading maps to UTC in a zone.
enum class WallKind {
    Unique,   ///< exactly one instant shows these fields
    Gap,      ///< no instant shows them (spring forward): shifted forward by the length of the gap
    Overlap,  ///< two instants show them (fall back): `utc` is the first occurrence, `secondUtc` the second
};

struct WallMapping {
    common::UtcMs utc;        ///< the chosen instant (Gap: shifted forward; Overlap: first occurrence)
    common::UtcMs secondUtc;  ///< Overlap only: the second occurrence (otherwise == utc)
    WallKind kind = WallKind::Unique;
    int offsetSeconds = 0;        ///< offset in effect at `utc`
    int secondOffsetSeconds = 0;  ///< offset in effect at `secondUtc`
};

class Zone {
public:
    /// Builds a zone from parsed TZif data. Rejected: "zone.no_footer" when the file has transitions but no footer (the offset
    /// after its last transition would be a guess).
    static common::Result<Zone> fromTzif(TzifData data, std::string name);
    /// parseTzif + fromTzif.
    static common::Result<Zone> fromBytes(const std::string& bytes, std::string name);

    const std::string& name() const { return name_; }
    const TzifData& data() const { return data_; }

    /// Offset (seconds east of UTC) at an instant. Total.
    int offsetSecondsAt(common::UtcMs t) const;
    int offsetSecondsAtSeconds(std::int64_t utcSeconds) const;
    /// The wall-clock fields shown in this zone at the instant.
    common::CivilDateTime wallAt(common::UtcMs t) const;
    /// Wall fields -> UTC. Gap: shift forward (the wall time is read with the offset before the change). Overlap: the first
    /// occurrence (the second is reported too). Error "zone.invalid_fields" if the fields are not a valid date-time.
    common::Result<WallMapping> fromWall(const common::CivilDateTime& wall) const;
    /// Every real change of the offset with lo <= utcSeconds < hi, ascending (table and footer). The span is capped at
    /// 10,000 years of footer events.
    std::vector<OffsetTransition> transitionsBetween(std::int64_t loSeconds, std::int64_t hiSeconds) const;

private:
    Zone() = default;
    TzifData data_;
    std::string name_;
};

/// True for names like "Asia/Baghdad", "America/Argentina/Buenos_Aires", "Etc/GMT+3", "UTC": ASCII letters, digits, '_', '+', '-'
/// in '/'-separated parts, no empty part, no part starting with '.' or '-', at most 64 characters. Anything else could escape the
/// zone directory and is refused before any file is opened.
bool isSafeZoneName(const QString& name);

/// Reads `<tzDir>/<name>` (QFile, at most kTzifMaxBytes) and builds the zone. Errors: "zone.bad_name", "zone.not_found",
/// "zone.read_failed", plus the parser's "tzif.*" codes.
common::Result<Zone> loadZone(const QString& tzDir, const QString& name);

}  // namespace mithnah::time
