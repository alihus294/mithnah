// Field-level diff of two configs and its Arabic summary (the "آخر التغييرات" list and the undo toast).
// A config is compared as a flat map of LEAF keys: "location.lat", "adjustmentsMinutes.fajr", "features.kioskLock", ... ;
// "hijriCorrection" and "imamList" are single leaves (they change as a whole). The labels of the old app
// (src/main/prayer-times/index.js FIELD_LABELS_AR / PRAYER_LABELS_AR / FEATURE_LABELS_AR) are kept byte for byte; fields the old
// table did not cover got new labels (tests/unit/config checks that every leaf has one).
#pragma once

#include <QJsonValue>
#include <QMap>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

#include "config/schema.h"

namespace mithnah::config {

/// Who asked for a change (carried in the changed signal; the store treats every origin the same except Undo and Import). Timer: nobody, a time that
/// was set is over (ConfigStore::endAnnouncement).
enum class Origin { Wall, Phone, Import, Undo, Timer };

struct FieldChange {
    QString key;  ///< leaf key, e.g. "mosqueName", "adjustmentsMinutes.fajr"
    QJsonValue before;
    QJsonValue after;
};

/// The payload of ConfigStore::changed: what changed, from where. Never empty.
struct ConfigChange {
    Origin origin = Origin::Wall;
    QVector<FieldChange> fields;
    bool touches(const QString& leafKey) const;
};

using FlatConfig = QMap<QString, QJsonValue>;

/// The leaves of configToJson(config) (schemaVersion excluded).
FlatConfig flatten(const Config& config);
/// Leaves that differ, in key order.
QVector<FieldChange> diffConfigs(const Config& before, const Config& after);
/// `base` with the given leaves replaced, parsed back STRICTLY: nullopt when the result breaks a rule.
std::optional<Config> withLeaves(const Config& base, const FlatConfig& leaves);

/// The Arabic label of a leaf key; empty for an unknown key.
QString fieldLabelAr(const QString& leafKey);
/// Every leaf key of the schema (for tests and for the settings screen).
QStringList allLeafKeys();
/// "<label>: من <old> إلى <new>" (booleans مُفعَّل / معطَّل, empty or null (فارغ); adjustments "تعديل <prayer>: من a إلى b د").
QString summarizeChangeAr(const FieldChange& change);
QStringList summarizeChangesAr(const QVector<FieldChange>& changes);

}  // namespace mithnah::config

Q_DECLARE_METATYPE(mithnah::config::ConfigChange)
