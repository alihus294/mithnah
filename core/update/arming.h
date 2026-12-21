// The app's permission to apply the staged update NOW: update\armed (launcher/README.md section 3b, PHASE7-ORDERS decision 2).
// Staging an update changes nothing on the wall. The launcher applies it only when this marker names the staged version and is at most
// 10 minutes old; at any other start it deletes the marker and starts the app. So only the app's quiet-time policy (quiet_time.h) can
// cause the dark minute of an update, never a crash, a reboot or a logon.
//
// The only sequence that applies an update:
//     decideQuiet(...) says ApplyNow  ->  armStagedUpdate(...) succeeds  ->  the app exits with code 75 at once
//
// The marker carries two clocks and the launcher believes it only if BOTH say 0..10 minutes: the PC clock (wrong after a reboot with a
// flat battery, moved by the operator or by time sync) and the time since Windows started (not fooled by any of that, but restarted by a
// reboot). Every disagreement means "do not apply"; the app then simply arms again at its next quiet moment.
#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <optional>
#include <string>

#include "common/clock.h"
#include "common/result.h"
#include "mithnah/version.h"

namespace mithnah::update {

constexpr const char* kArmedFile = "armed";

/// Writes `updateDir`\armed for the version in `updateDir`\staging. Call it only right before exiting with code 75.
/// `osClock`: the RAW clock of the PC, common::systemClock(). Not a corrected or persisted app time: the launcher compares with the PC clock.
/// `uptimeMs`: mithnah::launcher::LauncherClient::uptimeMs() (GetTickCount64; core does not read it itself).
/// Fails with errors::kNoPackage if nothing is staged, errors::kIo if staging\ is unreadable or the marker cannot be written. After a
/// failure do not exit with 75: no marker is left behind and the launcher would only restart the app.
/// `installed` (ruling 689): a staged version that is not newer than it, or is in bad-versions.txt, counts as nothing staged (staging.h
/// readStagedFor), so no marker is written for an update the launcher would refuse. Nothing: any staged version (the tests of the marker itself).
common::Result<void> armStagedUpdate(const QString& updateDir, const common::Clock& osClock, std::int64_t uptimeMs,
                                     const std::optional<Version>& installed = std::nullopt);

/// Deletes the marker, if any (the app armed but then did not exit).
common::Result<void> disarmStagedUpdate(const QString& updateDir);

/// The marker's bytes.
QByteArray renderArmedMarker(const std::string& version, common::UtcMs utc, std::int64_t uptimeMs);

}  // namespace mithnah::update
