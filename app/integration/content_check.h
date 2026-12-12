// Is the shipped content folder complete enough to call the app healthy (PHASE7-ORDERS, "Healthy is defined")? The readers of these files
// are tolerant by design: without regions.json the wall still shows a clock, without display-order.json the library lists in another order.
// That is right for a wall and wrong for an update: a package that lost its content must not pass its trial. Run after the first paint.
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::integration {

/// Stable codes of what is wrong with <contentDir>/data ("data.missing:<file>") and <contentDir>/tz ("tz.manifest_missing",
/// "tz.zone_unreadable"); empty = fine. Every data file the app reads by name must exist, be readable and look like JSON (its readers
/// parse it). Time zones: the manifest and the zone rules of `zone`; a zone name this version does not ship is the config's fault, not the
/// package's, so the default zone counts then.
QStringList contentProblems(const QString& contentDir, const QString& zone);

/// Of LibraryService::loadProblems(): those that speak about the shipped pack and data files, not about the operator's own files.
QStringList packProblems(const QStringList& libraryProblems);

}  // namespace mithnah::integration
