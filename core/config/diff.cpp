#include "config/diff.h"

#include <QJsonArray>
#include <QJsonObject>

#include <iterator>

#include "prayer/prayer_names.h"

namespace mithnah::config {

namespace {

struct Label {
    const char* key;
    const char* ar;
};

// From src/main/prayer-times/index.js (FIELD_LABELS_AR, PRAYER_LABELS_AR, FEATURE_LABELS_AR), byte for byte except the ten labels that ruling 858
// (lane S1, rows 11.1-11.10) put into the glossary's words; test_config_undo.cpp lists those ten with their old text. The old
// `hijriShift` label matched no key and is gone (its field, the global offset, is replaced by hijriCorrection).
// The entries marked "new" are labels for fields the old table did not diff (spec-domain defect 19) or did not have.
const Label kLabels[] = {
    {"mosqueName", "اسم المسجد"},
    {"imamName", "اسم الإمام"},
    {"location.name", "اسم الموقع"},
    {"method", "طريقة الحساب"},
    {"calendar", "التقويم الهجري"},
    {"marja", "المرجعية"},
    {"clockFormat", "نظام عرض الساعة"},
    {"announcementText", "نص الإعلان"},
    {"announcementAutoHideSeconds", "إخفاء الإعلان تلقائياً"},
    {"supportContact", "الدعم"},
    {"features.announcementBanner", "شريط الإعلان"},
    {"features.ramadanCountdown", "عدّاد الإفطار"},
    {"features.qiblaDisplay", "عرض القبلة"},
    {"features.maghribPivot", "احتساب المناسبات من المغرب إلى المغرب"},
    {"features.autoContentToday", "إظهار بطاقة دعاء اليوم في المكتبة"},
    {"features.autoLaunch", "التشغيل التلقائي مع ويندوز"},
    {"features.kioskLock", "قفل الشاشة"},
    {"features.configBackup", "النسخ الاحتياطي للإعدادات"},
    // new
    {"location.lat", "خط العرض"},
    {"location.lng", "خط الطول"},
    {"zone", "المنطقة الزمنية"},
    {"madhab", "المذهب"},
    {"fiqh", "الفقه"},
    {"onboardingCompleted", "الإعداد الأول"},
    {"locationAccuracyMeters", "دقة الموقع"},
    {"locationSource", "مصدر الموقع"},
    {"locationFixedAt", "وقت تحديد الموقع"},
    {"hijriCorrection", "تصحيح الشهر الهجري الحالي"},
    {"maghribDelayMinutes", "تأخير المغرب"},
    {"hideAsr", "إخفاء العصر"},
    {"hideIsha", "إخفاء العشاء"},
    {"occasionOverride", "وضع المناسبة"},
    {"imamList", "قائمة الأئمة"},
    {"textSize", "حجم الخط"},
    {"update.auto", "تحديث التطبيق تلقائياً"},
};

// PRAYER_LABELS_AR, byte for byte: the six names with an adjustment, from the one table (the old labels are the same words, test_config_undo.cpp).
constexpr Label prayerLabel(const prayer::names::Name& n) { return {n.key, n.ar}; }
const Label kPrayerLabels[] = {
    prayerLabel(prayer::names::kFajr), prayerLabel(prayer::names::kDhuhr), prayerLabel(prayer::names::kAsr),
    prayerLabel(prayer::names::kMaghrib), prayerLabel(prayer::names::kIsha), prayerLabel(prayer::names::kSunrise),
};

const Label kTextSizeValues[] = {{"normal", "عادي"}, {"large", "كبير"}, {"x-large", "كبير جداً"}};

const QString kAdjPrefix = QStringLiteral("adjustmentsMinutes.");

QString lookup(const Label* table, std::size_t n, const QString& k) {
    for (std::size_t i = 0; i < n; ++i) {
        if (k == QLatin1String(table[i].key)) return QString::fromUtf8(table[i].ar);
    }
    return QString();
}

QString formatValue(const QString& leafKey, const QJsonValue& v) {
    if (v.isNull() || v.isUndefined()) return QStringLiteral("(فارغ)");
    if (v.isBool()) return v.toBool() ? QStringLiteral("مُفعَّل") : QStringLiteral("معطَّل");
    if (v.isDouble()) return QString::number(v.toDouble(), 'g', 10);
    if (v.isString()) {
        const QString s = v.toString();
        if (s.isEmpty()) return QStringLiteral("(فارغ)");
        if (leafKey == QLatin1String("textSize")) {
            const QString ar = lookup(kTextSizeValues, std::size(kTextSizeValues), s);
            if (!ar.isEmpty()) return ar;
        }
        return s;
    }
    if (v.isArray()) {
        QStringList parts;
        for (const QJsonValue& e : v.toArray()) parts.append(e.toString());
        return parts.isEmpty() ? QStringLiteral("(فارغ)") : parts.join(QStringLiteral("، "));
    }
    if (v.isObject()) {  // hijriCorrection
        const QJsonObject o = v.toObject();
        const int d = o.value(QStringLiteral("deltaDays")).toInt();
        return (d > 0 ? QStringLiteral("+") : QString()) + QString::number(d) + QStringLiteral(" (") +
               QString::number(o.value(QStringLiteral("year")).toInt()) + QLatin1Char('/') +
               QString::number(o.value(QStringLiteral("month")).toInt()) + QLatin1Char(')');
    }
    return QStringLiteral("(فارغ)");
}

void flattenInto(FlatConfig& out, const QString& prefix, const QJsonObject& obj) {
    for (auto it = obj.begin(); it != obj.end(); ++it) {
        const QString k = prefix + it.key();
        const bool nested = it.value().isObject() && (k == QLatin1String("location") || k == QLatin1String("adjustmentsMinutes") ||
                                                       k == QLatin1String("features") || k == QLatin1String("update"));
        if (nested) flattenInto(out, k + QLatin1Char('.'), it.value().toObject());
        else out.insert(k, it.value());
    }
}

}  // namespace

bool ConfigChange::touches(const QString& leafKey) const {
    for (const FieldChange& f : fields) {
        if (f.key == leafKey) return true;
    }
    return false;
}

FlatConfig flatten(const Config& config) {
    FlatConfig out;
    QJsonObject j = configToJson(config);
    j.remove(QStringLiteral("schemaVersion"));
    flattenInto(out, QString(), j);
    return out;
}

QVector<FieldChange> diffConfigs(const Config& before, const Config& after) {
    const FlatConfig a = flatten(before);
    const FlatConfig b = flatten(after);
    QVector<FieldChange> out;
    for (auto it = a.begin(); it != a.end(); ++it) {
        const QJsonValue nv = b.value(it.key());
        if (nv != it.value()) out.append(FieldChange{it.key(), it.value(), nv});
    }
    return out;
}

std::optional<Config> withLeaves(const Config& base, const FlatConfig& leaves) {
    QJsonObject j = configToJson(base);
    for (auto it = leaves.begin(); it != leaves.end(); ++it) {
        const int dot = it.key().indexOf(QLatin1Char('.'));
        if (dot < 0) {
            j.insert(it.key(), it.value());
            continue;
        }
        const QString parent = it.key().left(dot);
        QJsonObject sub = j.value(parent).toObject();
        sub.insert(it.key().mid(dot + 1), it.value());
        j.insert(parent, sub);
    }
    ParseOutcome p = parseConfig(j);
    if (!p.issues.isEmpty() || !validateConfig(p.config).isEmpty()) return std::nullopt;
    // A leaf the parser would have changed (e.g. an unknown key) means the request was not a valid config.
    const FlatConfig got = flatten(p.config);
    for (auto it = leaves.begin(); it != leaves.end(); ++it) {
        if (got.value(it.key()) != it.value()) return std::nullopt;
    }
    return p.config;
}

QString fieldLabelAr(const QString& leafKey) {
    const QString direct = lookup(kLabels, std::size(kLabels), leafKey);
    if (!direct.isEmpty()) return direct;
    if (leafKey.startsWith(kAdjPrefix)) {
        const QString prayer = lookup(kPrayerLabels, std::size(kPrayerLabels), leafKey.mid(kAdjPrefix.size()));
        if (!prayer.isEmpty()) return QStringLiteral("تعديل ") + prayer;
    }
    return QString();
}

QStringList allLeafKeys() { return flatten(defaultConfig()).keys(); }

QString summarizeChangeAr(const FieldChange& change) {
    QString label = fieldLabelAr(change.key);
    if (label.isEmpty()) label = change.key;  // not reachable for schema keys (tested); never an empty line
    // words, not an arrow: the bundled UI font has no «←» (it drew as an empty box); tools/ci/test/test_ui_glyphs.py holds every string to the font
    QString line = label + QStringLiteral(": من ") + formatValue(change.key, change.before) + QStringLiteral(" إلى ") +
                   formatValue(change.key, change.after);
    if (change.key.startsWith(kAdjPrefix) || change.key == QLatin1String("maghribDelayMinutes")) line += QStringLiteral(" د");
    return line;
}

QStringList summarizeChangesAr(const QVector<FieldChange>& changes) {
    QStringList out;
    for (const FieldChange& c : changes) out.append(summarizeChangeAr(c));
    return out;
}

}  // namespace mithnah::config
