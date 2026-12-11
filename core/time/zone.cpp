#include "time/zone.h"

#include <algorithm>
#include <limits>
#include <utility>

#include <QFile>
#include <QFileInfo>
#include <QStringList>

namespace mithnah::time {

namespace {

using common::CivilDateTime;
using common::Error;
using common::Result;
using common::UtcMs;

constexpr std::int64_t kSecondsPerDay = 86400;
// Offsets are bounded by the parsers (TZif types +-26 h, footer +-25 h), so every instant showing a given wall time lies within
// this window around the wall time read as UTC.
constexpr std::int64_t kWallWindowSeconds = 2 * kSecondsPerDay;

UtcMs secondsToMs(std::int64_t s) { return UtcMs{s * common::kMsPerSecond}; }

}  // namespace

Result<Zone> Zone::fromTzif(TzifData data, std::string name) {
    if (!data.transitions.empty() && !data.hasFooter)
        return Error{"zone.no_footer", "zone '" + name + "' has transitions but no footer rule"};
    Zone z;
    z.data_ = std::move(data);
    z.name_ = std::move(name);
    return z;
}

Result<Zone> Zone::fromBytes(const std::string& bytes, std::string name) {
    Result<TzifData> parsed = parseTzif(bytes);
    if (!parsed.ok()) return parsed.error();
    return fromTzif(std::move(parsed).value(), std::move(name));
}

int Zone::offsetSecondsAtSeconds(std::int64_t t) const {
    const std::vector<std::int64_t>& tr = data_.transitions;
    if (tr.empty()) return data_.hasFooter ? data_.footer.offsetAt(t) : data_.types[0].utOffset;
    if (t < tr.front()) return data_.types[0].utOffset;  // RFC 8536 3.2: before the first transition, time type 0
    const std::size_t i = static_cast<std::size_t>(std::upper_bound(tr.begin(), tr.end(), t) - tr.begin()) - 1;
    if (i == tr.size() - 1) return data_.footer.offsetAt(t);  // fromTzif guarantees a footer here
    return data_.types[data_.typeIndex[i]].utOffset;
}

int Zone::offsetSecondsAt(UtcMs t) const {
    return offsetSecondsAtSeconds(common::floorDiv(t.ms, common::kMsPerSecond));
}

CivilDateTime Zone::wallAt(UtcMs t) const {
    // Saturate at the ends of the int64 range instead of overflowing (offsets are at most +-26 h).
    constexpr std::int64_t kMargin = 2 * kSecondsPerDay * common::kMsPerSecond;
    const UtcMs c{std::max(std::numeric_limits<std::int64_t>::min() + kMargin, std::min(std::numeric_limits<std::int64_t>::max() - kMargin, t.ms))};
    return common::utcFieldsFromUtcMs(common::plusMs(c, static_cast<std::int64_t>(offsetSecondsAt(c)) * common::kMsPerSecond));
}

std::vector<OffsetTransition> Zone::transitionsBetween(std::int64_t lo, std::int64_t hi) const {
    std::vector<OffsetTransition> out;
    if (lo >= hi) return out;
    std::vector<std::int64_t> candidates;
    const std::vector<std::int64_t>& tr = data_.transitions;
    for (auto it = std::lower_bound(tr.begin(), tr.end(), lo); it != tr.end() && *it < hi; ++it) candidates.push_back(*it);
    if (data_.hasFooter) {
        const std::int64_t footerFrom = tr.empty() ? lo : std::max(lo, tr.back() + 1);
        const std::vector<std::int64_t> ev = data_.footer.eventInstants(footerFrom, hi);
        candidates.insert(candidates.end(), ev.begin(), ev.end());
    }
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
    for (const std::int64_t c : candidates) {
        const int before = offsetSecondsAtSeconds(c - 1);
        const int after = offsetSecondsAtSeconds(c);
        if (before != after) out.push_back(OffsetTransition{c, before, after});
    }
    return out;
}

Result<WallMapping> Zone::fromWall(const CivilDateTime& wall) const {
    if (!common::isValid(wall)) return Error{"zone.invalid_fields", "wall fields are not a valid date-time"};
    const std::int64_t localMs = common::utcMsFromUtcFields(wall).ms;
    const std::int64_t L = common::floorDiv(localMs, common::kMsPerSecond);
    const std::int64_t frac = localMs - L * common::kMsPerSecond;

    // Piecewise-constant offsets around L: intervals [start, end) separated by the transitions in the window.
    const std::vector<OffsetTransition> tr = transitionsBetween(L - kWallWindowSeconds, L + kWallWindowSeconds);
    struct Candidate {
        std::int64_t utc;
        int offset;
    };
    std::vector<Candidate> found;
    const std::size_t n = tr.size();
    for (std::size_t k = 0; k <= n; ++k) {
        const int off = (k == 0) ? offsetSecondsAtSeconds(L - kWallWindowSeconds) : tr[k - 1].after;
        const std::int64_t u = L - off;
        const bool afterStart = (k == 0) || u >= tr[k - 1].utcSeconds;
        const bool beforeEnd = (k == n) || u < tr[k].utcSeconds;
        if (afterStart && beforeEnd) found.push_back(Candidate{u, off});
    }

    WallMapping m;
    if (found.empty()) {
        // Gap: find the change that jumps over L and read L with the offset before it (shift forward by the gap).
        for (const OffsetTransition& t : tr) {
            if (t.after > t.before && t.utcSeconds + t.before <= L && L < t.utcSeconds + t.after) {
                m.kind = WallKind::Gap;
                m.utc = UtcMs{secondsToMs(L - t.before).ms + frac};
                m.secondUtc = m.utc;
                m.offsetSeconds = t.after;
                m.secondOffsetSeconds = t.after;
                return m;
            }
        }
        return Error{"zone.wall_unmappable", "no instant found for the wall time"};  // not reachable with bounded offsets
    }
    m.kind = found.size() == 1 ? WallKind::Unique : WallKind::Overlap;
    m.utc = UtcMs{secondsToMs(found.front().utc).ms + frac};
    m.offsetSeconds = found.front().offset;
    m.secondUtc = UtcMs{secondsToMs(found.back().utc).ms + frac};
    m.secondOffsetSeconds = found.back().offset;
    return m;
}

bool isSafeZoneName(const QString& name) {
    if (name.isEmpty() || name.size() > 64) return false;
    const QStringList parts = name.split(QLatin1Char('/'));
    for (const QString& part : parts) {
        if (part.isEmpty() || part.startsWith(QLatin1Char('.')) || part.startsWith(QLatin1Char('-'))) return false;
        for (const QChar c : part) {
            const ushort u = c.unicode();
            const bool ok = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || u == '_' || u == '+' ||
                            u == '-';
            if (!ok) return false;
        }
    }
    return true;
}

Result<Zone> loadZone(const QString& tzDir, const QString& name) {
    if (!isSafeZoneName(name)) return Error{"zone.bad_name", "refused zone name"};
    const QString path = tzDir + QLatin1Char('/') + name;
    const QFileInfo info(path);
    if (!info.exists()) return Error{"zone.not_found", "no TZif file for zone " + name.toStdString()};
    if (!info.isFile()) return Error{"zone.read_failed", "not a file: zone " + name.toStdString()};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return Error{"zone.read_failed", "cannot open TZif file for zone " + name.toStdString()};
    const QByteArray bytes = f.read(static_cast<qint64>(kTzifMaxBytes) + 1);
    if (f.error() != QFileDevice::NoError) return Error{"zone.read_failed", "read error for zone " + name.toStdString()};
    return Zone::fromBytes(std::string(bytes.constData(), static_cast<std::size_t>(bytes.size())), name.toStdString());
}

}  // namespace mithnah::time
