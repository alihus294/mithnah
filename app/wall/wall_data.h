// The read-only data the wall computes from: the region table ("Auto" method), the Hijri events and the folder of the bundled TZif zones.
// Loaded once, off the first frame's critical path is not needed (three small files), but a missing or broken file must never stop the
// app: the wall then shows the clock, the dates and a friendly "prayer times unavailable" line (WallData::problems says what).
//
// Where the files live at run time is a packaging decision (Phase 7: the installer stages content/ next to the exe). Until then the
// folder is MITHNAH_CONTENT_DIR (environment) or "<folder of the exe>/content".
#pragma once

#include <QString>
#include <QStringList>

#include <optional>

#include "events/events.h"
#include "prayer/regions.h"

namespace mithnah::wall {

struct WallData {
    std::optional<prayer::RegionTable> regions;
    std::optional<events::EventTable> events;
    QString tzDir;           ///< <content>/tz (empty when no folder was given)
    QStringList problems;    ///< stable codes of what could not be read ("regions.read_failed", "events.json_invalid", ...)
};

/// MITHNAH_CONTENT_DIR, else <application dir>/content.
QString resolveContentDir();
/// Reads <dir>/data/regions.json and <dir>/data/events.json, and notes <dir>/tz. Never fails: see WallData::problems.
WallData loadWallData(const QString& contentDir);

}  // namespace mithnah::wall
