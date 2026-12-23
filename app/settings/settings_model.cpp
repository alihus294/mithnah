#include "settings/settings_model.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

#include "config/day.h"
#include "config/migrations.h"
#include "config/undo.h"
#include "diagnostics/export.h"
#include "errors/catalogue.h"
#include "hijri/hijri_calendar.h"
#include "legacy_import/city_index.h"
#include "legacy_import/config_v3.h"
#include "legacy_import/errors.h"
#include "library/atomic_write.h"
#include "library/content_paths.h"
#include "library/library_service.h"
#include "settings/restore_marker.h"
#include "shell/error_presenter.h"
#include "shell/place_text.h"
#include "text/arabic_digits.h"

namespace mithnah::settings {

namespace {

using config::Config;

struct MethodName {
    const char* id;
    const char* ar;
};
// content/data/methods.json "ar" (tests/unit/settings_ui compares every name with the file, so a rename there cannot drift unseen).
// TWO documented exceptions (tests/unit/settings_ui): "Auto" and "JafariWide" differ on purpose. The file keeps «GPS» (pinned to the old app's data); operator text has no Latin
// abbreviations (ruling 155), and the wall has no GPS, the place is the mosque's. "JafariWide" drops «(الفجر الفلكي ١٨°)»: the angle is shown only
// in the advanced part (ruling 204, SettingsModel::addAdvancedSpecials).
const MethodName kMethods[] = {
    {"Auto", "تلقائي — حسب موقع المسجد"},
    {"Jafari", "الجعفري — مؤسسة ليوا للأبحاث (قم)"},
    {"JafariWide", "الجعفري — تقويم الأحساء والقطيف"},
    {"QatifShia", "جمعية الفلك بالقطيف — الرصد الميداني"},
    {"Tehran", "الجعفري — مؤسسة الجيوفيزياء (طهران)"},
    {"UmmAlQura", "أم القرى (مكة المكرمة)"},
    {"MuslimWorldLeague", "رابطة العالم الإسلامي"},
    {"Egyptian", "الهيئة المصرية العامة للمساحة"},
    {"Karachi", "جامعة العلوم الإسلامية، كراتشي"},
    {"Dubai", "الإمارات — دبي"},
    {"Qatar", "قطر"},
    {"Kuwait", "الكويت"},
    {"Singapore", "مجلس العلماء الإسلامي — سنغافورة"},
    {"Turkey", "رئاسة الشؤون الدينية — تركيا"},
    {"NorthAmerica", "الجمعية الإسلامية لأمريكا الشمالية"},
    {"MoonsightingCommittee", "لجنة رؤية الهلال العالمية"},
};

constexpr Str kPrayerLabels[6] = {Str::Fajr, Str::Sunrise, Str::Dhuhr, Str::Asr, Str::Maghrib, Str::Isha};

Choice ch(const char* id, Str label) { return Choice{QString::fromLatin1(id), str(label)}; }

QString signedNumber(int v) {
    // Arabic-Indic digits after a hyphen would reorder inside right-to-left text ("3-"): isolate the number as left-to-right
    return text::ltrIsolate(text::toArabicIndic(QString::number(v)));
}

QVector<Choice> clockChoices(const ModelEnv&, const Config&) { return {ch("12", Str::Clock12), ch("24", Str::Clock24)}; }
QVector<Choice> textSizeChoices(const ModelEnv&, const Config&) {
    return {ch("normal", Str::TextNormal), ch("large", Str::TextLarge), ch("x-large", Str::TextXLarge)};
}
QVector<Choice> occasionChoices(const ModelEnv&, const Config&) {
    return {ch("auto", Str::OccAuto), ch("normal", Str::OccNormal), ch("shahadah", Str::OccShahadah), ch("wiladah", Str::OccWiladah),
            ch("eid", Str::OccEid)};
}
QVector<Choice> hideChoices(const ModelEnv&, const Config&) {
    return {ch("0", Str::BannerHideNever),  ch("30", Str::BannerHide30s),   ch("60", Str::BannerHide1m),
            ch("120", Str::BannerHide2m),   ch("300", Str::BannerHide5m),   ch("600", Str::BannerHide10m),
            ch("1800", Str::BannerHide30m), ch("3600", Str::BannerHide1h)};
}
QVector<Choice> methodChoices(const ModelEnv&, const Config&) {
    QVector<Choice> v;
    for (const MethodName& m : kMethods) v.push_back({QString::fromLatin1(m.id), QString::fromUtf8(m.ar)});
    return v;
}
QVector<Choice> calendarChoices(const ModelEnv&, const Config&) {
    return {ch("jafari", Str::CalJafari), ch("umm-al-qura", Str::CalUmmAlQura), ch("islamic-civil", Str::CalCivil)};
}
QVector<Choice> hijriChoices(const ModelEnv&, const Config&) {
    return {ch("none", Str::HijriNone), ch("earlier", Str::HijriEarlier), ch("later", Str::HijriLater)};
}
QVector<Choice> imamChoices(const ModelEnv&, const Config& c) {
    QVector<Choice> v;
    v.push_back({QString(), str(Str::ImamNone)});
    for (const QString& n : c.imamList) v.push_back({n, n});
    return v;
}

/// The Hijri month a correction would belong to: the one the wall shows now, as for the phone (config/day.h).
std::optional<hijri::HijriDate> baseHijriMonth(const ModelEnv& env, const Config& c) {
    const common::ClockReading now = env.clock->read();
    const bool wall = env.hub && env.hub->services.maghribOn;
    return config::baseHijriDay(c, now.wall.date, now.utc, wall ? env.hub->services.maghribOn(now.wall.date) : std::nullopt);
}

SettingDef toggleDef(const char* id, Str label, bool config::Features::*member, const char* leaf, Tab tab = Tab::Advanced) {
    SettingDef d;
    d.id = QString::fromLatin1(id);
    d.tab = tab;
    d.kind = RowKind::Toggle;
    d.label = label;
    d.leafKeys = QStringList{QString::fromLatin1(leaf)};
    d.getBool = [member](const Config& c) { return c.features.*member; };
    d.setBool = [member](Config& c, bool v) { c.features.*member = v; };
    return d;
}

SettingDef choiceDef(const char* id, Tab tab, Str label, const char* leaf, std::function<QVector<Choice>(const ModelEnv&, const Config&)> choices,
                     std::function<QString(const ModelEnv&, const Config&)> current,
                     std::function<void(const ModelEnv&, Config&, const QString&)> set) {
    SettingDef d;
    d.id = QString::fromLatin1(id);
    d.tab = tab;
    d.kind = RowKind::Choice;
    d.label = label;
    d.leafKeys = QStringList{QString::fromLatin1(leaf)};
    d.choices = std::move(choices);
    d.current = std::move(current);
    d.setChoice = std::move(set);
    return d;
}

SettingDef textDef(const char* id, Tab tab, Str label, const char* leaf, int maxChars, std::function<QString(const Config&)> get,
                   std::function<void(Config&, const QString&)> set) {
    SettingDef d;
    d.id = QString::fromLatin1(id);
    d.tab = tab;
    d.kind = RowKind::Text;
    d.label = label;
    d.leafKeys = QStringList{QString::fromLatin1(leaf)};
    d.maxChars = maxChars;
    d.getText = std::move(get);
    d.setText = std::move(set);
    return d;
}

std::vector<SettingDef> buildDefinitions() {
    std::vector<SettingDef> v;
    auto bannerOn = [](const Config& c) { return c.features.announcementBanner; };

    v.push_back(textDef("mosqueName", Tab::Basics, Str::MosqueName, "mosqueName", config::kMaxMosqueName,
                        [](const Config& c) { return c.mosqueName; }, [](Config& c, const QString& s) { c.mosqueName = s; }));
    v.push_back(choiceDef("imamName", Tab::Basics, Str::Imam, "imamName", imamChoices, [](const ModelEnv&, const Config& c) { return c.imamName; },
                          [](const ModelEnv&, Config& c, const QString& id) { c.imamName = id; }));
    v.push_back(choiceDef("clockFormat", Tab::Basics, Str::Clock, "clockFormat", clockChoices,
                          [](const ModelEnv&, const Config& c) { return c.clockFormat; },
                          [](const ModelEnv&, Config& c, const QString& id) { c.clockFormat = id; }));
    v.push_back(choiceDef("textSize", Tab::Basics, Str::TextSize, "textSize", textSizeChoices, [](const ModelEnv&, const Config& c) { return c.textSize; },
                          [](const ModelEnv&, Config& c, const QString& id) { c.textSize = id; }));
    v.push_back(choiceDef("occasionOverride", Tab::Basics, Str::Occasion, "occasionOverride", occasionChoices,
                          [](const ModelEnv&, const Config& c) { return c.occasionOverride; },
                          [](const ModelEnv&, Config& c, const QString& id) { c.occasionOverride = id; }));
    v.push_back(toggleDef("feature.announcementBanner", Str::Banner, &config::Features::announcementBanner, "features.announcementBanner", Tab::Basics));
    // Saving a text shows it (1.0.6, S-4): the wall switches the announcement off when its time is over, and a text written after that must not stay off the
    // wall without a word. The text and the switch are one change, so one undo takes back both. An empty text has nothing to show and leaves the switch alone.
    v.push_back(textDef("announcementText", Tab::Basics, Str::BannerText, "announcementText", config::kMaxAnnouncement,
                        [](const Config& c) { return c.announcementText; }, [](Config& c, const QString& s) {
                            c.announcementText = s;
                            if (!s.trimmed().isEmpty()) c.features.announcementBanner = true;
                        }));
    {
        SettingDef d = choiceDef("announcementAutoHideSeconds", Tab::Basics, Str::BannerHide, "announcementAutoHideSeconds", hideChoices,
                                 [](const ModelEnv&, const Config& c) { return QString::number(c.announcementAutoHideSeconds); },
                                 [](const ModelEnv&, Config& c, const QString& id) { c.announcementAutoHideSeconds = id.toInt(); });
        d.visible = bannerOn;
        v.push_back(d);
    }

    v.push_back(choiceDef("method", Tab::Prayer, Str::Method, "method", methodChoices, [](const ModelEnv&, const Config& c) { return c.method; },
                          [](const ModelEnv&, Config& c, const QString& id) { c.method = id; }));
    v.push_back(choiceDef("calendar", Tab::Prayer, Str::Calendar, "calendar", calendarChoices, [](const ModelEnv&, const Config& c) { return c.calendar; },
                          [](const ModelEnv&, Config& c, const QString& id) { c.calendar = id; }));
    v.push_back(choiceDef(
        "hijriCorrection", Tab::Prayer, Str::HijriCorrection, "hijriCorrection", hijriChoices,
        [](const ModelEnv& env, const Config& c) -> QString {
            if (!c.hijriCorrection) return QStringLiteral("none");
            const auto base = baseHijriMonth(env, c);
            if (!base || base->y != c.hijriCorrection->year || base->m != c.hijriCorrection->month) return QStringLiteral("none");
            return c.hijriCorrection->deltaDays > 0 ? QStringLiteral("later") : QStringLiteral("earlier");
        },
        [](const ModelEnv& env, Config& c, const QString& id) {
            if (id == QLatin1String("none")) {
                c.hijriCorrection.reset();
                return;
            }
            const auto base = baseHijriMonth(env, c);
            if (!base) return;  // no correction can be built for a date outside the calendar: the store keeps the old one
            c.hijriCorrection = config::HijriCorrection{base->y, base->m, id == QLatin1String("later") ? 1 : -1};
        }));
    for (int i = 0; i < 6; ++i) {
        SettingDef d;
        d.id = QStringLiteral("adjust.") + QString::fromLatin1(config::kPrayerKeys[i]);
        d.tab = Tab::Prayer;
        d.kind = RowKind::Stepper;
        d.label = kPrayerLabels[i];
        d.leafKeys = QStringList{QStringLiteral("adjustmentsMinutes.") + QString::fromLatin1(config::kPrayerKeys[i])};
        d.min = config::kMinAdjustment;
        d.max = config::kMaxAdjustment;
        d.getInt = [i](const Config& c) { return c.adjustmentsMinutes[static_cast<size_t>(i)]; };
        d.setInt = [i](Config& c, int x) { c.adjustmentsMinutes[static_cast<size_t>(i)] = x; };
        v.push_back(d);
    }
    v.push_back(toggleDef("feature.maghribPivot", Str::MaghribPivot, &config::Features::maghribPivot, "features.maghribPivot", Tab::Prayer));

    v.push_back(textDef("location.name", Tab::Location, Str::LocName, "location.name", config::kMaxLocationName,
                        [](const Config& c) { return c.location.name; }, [](Config& c, const QString& s) { c.location.name = s; }));

    // Decision 3: autoLaunch, kioskLock, qiblaDisplay and ramadanCountdown have no row (reserved keys, "no UI by design"). The old toggle
    // "open today's dua at start" stays as the key that shows today's dua card in the library (the screen does not open by itself any more).
    v.push_back(toggleDef("feature.autoContentToday", Str::AutoContent, &config::Features::autoContentToday, "features.autoContentToday"));
    v.push_back(toggleDef("feature.configBackup", Str::ConfigBackup, &config::Features::configBackup, "features.configBackup"));
    {
        // Decision 4: one row for the automatic update (update.auto, on unless switched off). It is not a feature flag, so no toggleDef.
        SettingDef d;
        d.id = QStringLiteral("update.auto");
        d.tab = Tab::Advanced;
        d.kind = RowKind::Toggle;
        d.label = Str::UpdAuto;
        d.leafKeys = QStringList{QStringLiteral("update.auto")};
        d.getBool = [](const Config& c) { return c.updateAuto; };
        d.setBool = [](Config& c, bool v) { c.updateAuto = v; };
        v.push_back(d);
    }
    v.push_back(textDef("supportContact", Tab::Advanced, Str::SupportContact, "supportContact", config::kMaxSupportContact,
                        [](const Config& c) { return c.supportContact; }, [](Config& c, const QString& s) { c.supportContact = s; }));
    return v;
}

common::Status fail(const char* code, const char* what) { return common::Status::failure(code, what); }

}  // namespace

Str tabStr(Tab tab) {
    switch (tab) {
        case Tab::Basics: return Str::TabBasics;
        case Tab::Prayer: return Str::TabPrayer;
        case Tab::Location: return Str::TabLocation;
        case Tab::Time: return Str::TabTime;
        case Tab::Advanced: return Str::TabAdvanced;
    }
    return Str::TabBasics;
}

QString undoRowHint() { return str(Str::UndoToastHint).arg(str(Str::UndoLast), str(tabStr(kUndoRowTab))); }

QString methodNameAr(const QString& id) {
    for (const MethodName& m : kMethods)
        if (id == QLatin1String(m.id)) return QString::fromUtf8(m.ar);
    return id;
}

QStringList methodIds() {
    QStringList l;
    for (const MethodName& m : kMethods) l << QString::fromLatin1(m.id);
    return l;
}

const std::vector<SettingDef>& SettingsModel::definitions() {
    static const std::vector<SettingDef> defs = buildDefinitions();
    return defs;
}

SettingsModel::SettingsModel(ModelEnv env, QObject* parent) : QObject(parent), env_(std::move(env)) {}

const SettingDef* SettingsModel::findDef(const QString& id) const {
    for (const SettingDef& d : definitions())
        if (d.id == id) return &d;
    return nullptr;
}

common::Status SettingsModel::locked() const {
    if (unlocked_) return common::Status();
    return fail(codes::kLocked, "settings model used before the PIN gate opened it");
}

common::Status SettingsModel::apply(const std::function<void(Config&)>& edit) {
    if (const common::Status l = locked(); !l.ok()) return l;
    const auto r = env_.config->update(edit, config::Origin::Wall);
    if (!r.ok()) return common::Status::failure(r.error().code, r.error().message);
    return common::Status();
}

// ---- rows ------------------------------------------------------------------------------------------------------------------------

Row SettingsModel::rowFromDef(const SettingDef& d, const Config& c) const {
    Row r;
    r.id = d.id;
    r.kind = d.kind;
    r.label = str(d.label);
    switch (d.kind) {
        case RowKind::Toggle: r.on = d.getBool(c); break;
        case RowKind::Choice: {
            const QString cur = d.current(env_, c);
            r.value = cur;
            for (const Choice& x : d.choices(env_, c))
                if (x.id == cur) r.value = x.label;
            break;
        }
        case RowKind::Stepper:
            r.step = d.getInt(c);
            r.min = d.min;
            r.max = d.max;
            r.value = signedNumber(r.step);
            break;
        case RowKind::Text: r.value = d.getText(c); break;
        default: break;
    }
    return r;
}

// «آخر اتصال» (ruling 622). secrets.json keeps the PC's own clock, so the line shows how long ago that was, counted back from the wall's now: right
// unless Windows was set since that visit. While the clock is not set there is no day to name.
QString SettingsModel::lastSeenText(std::int64_t lastSeenUtcMs) const {
    const common::ClockReading now = env_.clock->read();
    const common::UtcMs seen = common::plusMs(common::UtcMs{lastSeenUtcMs}, common::diffMs(now.utc, env_.osClock->nowUtc()));
    common::CivilDateTime wall;
    if (time::TimeSource* source = env_.timeSource ? env_.timeSource() : nullptr) {
        if (time::trustOf(source->read().warnings) == time::TimeTrust::Unset) return QString();
        wall = source->zone().wallAt(seen);
    } else {
        wall = common::utcFieldsFromUtcMs(common::plusMs(seen, static_cast<std::int64_t>(now.osOffsetSeconds) * 1000));
    }
    return str(Str::DeviceLastSeen).arg(formatWall(wall, false));
}

bool SettingsModel::clockIsUnset() const {
    TimePort* p = port();
    return p && time::trustOf(p->read().warnings) == time::TimeTrust::Unset;
}

void SettingsModel::refreshClock() {
    TimePort* p = port();
    if (!p) {
        clock_.reset();
        return;
    }
    const time::TimeReading r = p->read();
    clockMoved_ = clock_ && shownTimeMoved(r);   // what the screen shows is not what is on the clock now (somebody set it): see clockMovedAtLastRefresh()
    ClockView v;
    v.wall = r.wall;
    v.warnings = r.warnings;
    v.trust = time::trustOf(r.warnings);
    v.question = r.question;
    v.windowsWall = r.windowsWall;
    v.wallBeforeChange = r.wallBeforeChange;
    clock_ = v;
}

TimePort* SettingsModel::port() const {
    if (timePortOverride_) return timePortOverride_;
    time::TimeSource* source = env_.timeSource ? env_.timeSource() : nullptr;
    if (!source) {
        sourcePort_.reset();
        return nullptr;
    }
    if (!sourcePort_ || sourcePort_->source() != source) sourcePort_ = std::make_unique<TimeSourcePort>(*source);
    return sourcePort_.get();
}

namespace {
std::int64_t minutesOf(const common::CivilDateTime& t) { return common::daysFromCivil(t.date) * 1440 + t.hour * 60 + t.minute; }
}  // namespace

// The buttons answer for the time that is under them. A minute is the most the tab's own reading is behind, so more than that is a clock that was
// set meanwhile (the Windows dialog the steps send the operator to is the usual way): then the screen is read again and nothing is answered.
bool SettingsModel::shownTimeMoved(const time::TimeReading& now) const {
    if (!clock_) return false;
    const ClockView& v = *clock_;
    if (time::trustOf(now.warnings) != v.trust || now.question != v.question || now.windowsWall.has_value() != v.windowsWall.has_value()) return true;
    if (v.windowsWall && now.windowsWall) {
        // the wall and Windows run on together: a gap that has changed means one of them was set
        const std::int64_t before = minutesOf(*v.windowsWall) - minutesOf(v.wall);
        const std::int64_t after = minutesOf(*now.windowsWall) - minutesOf(now.wall);
        if (before - after > 1 || after - before > 1) return true;
    }
    // ... and in either case the wall itself runs on by about the time that passed. In core wall = Windows + correction, so setting Windows moves
    // BOTH times by the same amount and the gap stays: only the wall's own drift sees that (the reviewer's B1).
    const std::int64_t drift = minutesOf(now.wall) - minutesOf(v.wall);
    return drift > 3 || drift < -1;
}

int SettingsModel::clockShape() const {
    if (!clock_) return -1;
    // the zone warning is part of the shape: it adds a step (and a line) above the buttons, which moves them
    return static_cast<int>(clock_->trust) * 100 + static_cast<int>(clock_->question) * 10 + (clock_->windowsWall ? 1 : 0) + (clock_->wallBeforeChange ? 1000 : 0) +
           ((clock_->warnings & time::kTimeWarningOsOffsetDisagrees) ? 10000 : 0);
}

common::Status SettingsModel::acknowledgeClock() {
    if (const common::Status l = locked(); !l.ok()) return l;
    TimePort* p = port();
    if (!p) return fail(codes::kClockUnavailable, "the application has no clock to confirm");
    if (shownTimeMoved(p->read())) {
        refreshClock();
        return fail(codes::kClockMoved, "the time under the button is not the time that was read");
    }
    const common::Status s = p->acknowledgeClock();
    refreshClock();   // the warning (if any) is gone from the next reading
    if (s.ok() && env_.hub && env_.hub->services.timeConfirmed) env_.hub->services.timeConfirmed();
    return s;
}

common::Status SettingsModel::useWindowsTime() {
    if (const common::Status l = locked(); !l.ok()) return l;
    TimePort* p = port();
    if (!p) return fail(codes::kClockUnavailable, "the application has no clock to take Windows' time from");
    if (shownTimeMoved(p->read())) {
        refreshClock();
        return fail(codes::kClockMoved, "the time under the button is not the time that was read");
    }
    const common::Status s = p->useWindowsTime();
    refreshClock();
    if (s.ok() && env_.hub && env_.hub->services.timeConfirmed) env_.hub->services.timeConfirmed();   // the wall shows the time it has now, as after «نعم»
    return s;
}

std::optional<time::WallEntryAnswer> SettingsModel::beginWallEntry(const common::CivilDateTime& wall) {
    TimePort* p = port();
    if (!locked().ok() || !p) return std::nullopt;
    return p->beginWallEntry(wall);
}

std::optional<time::WallEntry> SettingsModel::wallEntry() const {
    TimePort* p = port();
    if (!locked().ok() || !p) return std::nullopt;
    return p->wallEntry();
}

void SettingsModel::cancelWallEntry() {
    if (TimePort* p = port()) p->cancelWallEntry();   // always allowed: it only drops
}

common::Status SettingsModel::setTimeAtWall(std::uint64_t id) {
    if (const common::Status l = locked(); !l.ok()) return l;
    TimePort* p = port();
    if (!p) return fail(codes::kClockUnavailable, "the application has no clock to set");
    const common::Status s = p->setTimeAtWall(id);
    refreshClock();
    if (s.ok() && env_.hub && env_.hub->services.timeConfirmed) env_.hub->services.timeConfirmed();
    return s;
}

void SettingsModel::expectManualSet() {
    if (!clock_ || clock_->trust != time::TimeTrust::Unset) return;
    if (TimePort* p = port()) p->expectManualSet();
}

QString SettingsModel::clockDateText(const common::CivilDateTime& t) const {
    return weekdayName(common::weekday(t.date)) + QLatin1Char(' ') + text::toArabicIndic(QString::number(t.date.d)) + QLatin1Char(' ') + monthName(t.date.m) +
           QLatin1Char(' ') + text::toArabicIndic(QString::number(t.date.y));
}

QString SettingsModel::clockTimeText(const common::CivilDateTime& t) const {
    const QString mm = QStringLiteral("%1").arg(t.minute, 2, 10, QLatin1Char('0'));
    if (env_.config->config().clockFormat == QLatin1String("24"))
        return text::ltrIsolate(text::toArabicIndic(QStringLiteral("%1:%2").arg(t.hour, 2, 10, QLatin1Char('0')).arg(mm)));
    const int h12 = t.hour % 12 == 0 ? 12 : t.hour % 12;
    return text::ltrIsolate(text::toArabicIndic(QStringLiteral("%1:%2").arg(h12).arg(mm))) + QLatin1Char(' ') + (t.hour < 12 ? str(Str::TimeAm) : str(Str::TimePm));
}

QString wallStamp(const common::CivilDateTime& t, bool withTime) {
    auto two = [](int n) { return QStringLiteral("%1").arg(n, 2, 10, QLatin1Char('0')); };
    QString s = QStringLiteral("%1/%2/%3").arg(t.date.y).arg(two(t.date.m)).arg(two(t.date.d));
    if (withTime) s += QStringLiteral(" %1:%2").arg(two(t.hour)).arg(two(t.minute));
    // its own isolate and order (not free text, ruling 630): the date, then the time, left to right as «٢٠٢٦/١٢/٢٠ ٠٩:٣٠»; the space between two
    // numbers of Arabic-Indic digits would swap them in a right-to-left run
    const QString arabic = text::toArabicIndic(s);
    return withTime ? text::ltrIsolate(QString(QChar(0x202D)) + arabic + QString(QChar(0x202C))) : text::ltrIsolate(arabic);
}

QString SettingsModel::formatWall(const common::CivilDateTime& t, bool withTime) const { return wallStamp(t, withTime); }

bool SettingsModel::isDefaultLocation(const Config& c) {
    const Config d = config::defaultConfig();
    // The old test compared the NAME with one Arabic spelling (defect 16): a real Najaf mosque always saw the warning and a fresh
    // install never did. The truth is "nobody chose a location yet": no recorded source and the default coordinates.
    return !c.locationSource && c.location.lat == d.location.lat && c.location.lng == d.location.lng;
}

QVector<Row> SettingsModel::rows(Tab tab, int timeFit) const {
    const Config& c = env_.config->config();
    QVector<Row> out;
    auto D = [&](const char* id) {
        const SettingDef* d = findDef(QString::fromLatin1(id));
        if (d && (!d->visible || d->visible(c))) out.push_back(rowFromDef(*d, c));
    };
    auto header = [&](Str s) {
        Row r;
        r.id = QStringLiteral("header.") + QString::number(static_cast<int>(s));
        r.kind = RowKind::Header;
        r.label = str(s);
        out.push_back(r);
    };
    auto info = [&](const QString& id, const QString& label, const QString& value, const QString& hint = QString()) {
        Row r;
        r.id = id;
        r.kind = RowKind::Info;
        r.label = label;
        r.value = value;
        r.hint = hint;
        out.push_back(r);
    };
    auto action = [&](const QString& id, const QString& label, bool enabled = true, bool danger = false, const QString& value = QString()) {
        Row r;
        r.id = id;
        r.kind = RowKind::Action;
        r.label = label;
        r.value = value;
        r.enabled = enabled;
        r.danger = danger;
        out.push_back(r);
    };

    switch (tab) {
        case Tab::Basics: {
            // the announcement first: it is what changes from week to week. Its text row is there while the announcement is off, and says so
            D("announcementText");
            if (!c.features.announcementBanner && !c.announcementText.trimmed().isEmpty()) out.back().value = str(Str::BannerNotShown);
            D("feature.announcementBanner");
            D("announcementAutoHideSeconds");
            D("mosqueName");
            action(QStringLiteral("logo.choose"), str(Str::LogoChoose), true, false, hasLogo() ? str(Str::LogoSet) : str(Str::LogoNotSet));
            if (hasLogo()) action(QStringLiteral("logo.remove"), str(Str::LogoRemove), true, true);
            D("imamName");
            action(QStringLiteral("imam.list"), str(Str::ImamList), true, false, text::toArabicIndic(QString::number(c.imamList.size())));
            D("clockFormat");
            D("textSize");
            D("occasionOverride");
            break;
        }
        case Tab::Prayer: {
            D("method");
            D("calendar");
            D("hijriCorrection");
            info(QStringLiteral("hijri.hint"), QString(), QString(), str(Str::HijriHint));
            header(Str::Adjust);
            info(QStringLiteral("adjust.hint"), QString(), QString(), str(Str::AdjustHint));
            for (const char* k : config::kPrayerKeys) D((QStringLiteral("adjust.") + QString::fromLatin1(k)).toLatin1().constData());
            D("feature.maghribPivot");
            break;
        }
        case Tab::Location: {
            if (isDefaultLocation(c)) info(QStringLiteral("loc.warning"), QString(), QString(), str(Str::LocDefaultWarning));
            D("location.name");
            // ruling 152: Arabic-Indic digits and «،» in the coordinates; the zone as its offset from Greenwich, never the id (and the row is left
            // out when the rules cannot be read). The settings hold no country: nothing to name, nothing to hide.
            // ruling 204: a named place shows its name only; the coordinates belong to a place the operator typed in, the zone to the advanced part
            if (c.locationSource && *c.locationSource == QLatin1String("manual"))
                info(QStringLiteral("loc.coords"), str(Str::LocCoords), shell::place::coordinatesText(c.location.lat, c.location.lng));
            action(QStringLiteral("loc.pick"), str(Str::LocPick), true);
            info(QStringLiteral("loc.hint"), QString(), QString(), str(Str::LocHint));
            break;
        }
        case Tab::Time: addTimeRows(out, timeFit); break;
        case Tab::Advanced: {
            header(Str::Features);
            for (const char* id : {"feature.autoContentToday", "feature.configBackup"}) D(id);
            addAdvancedSpecials(out);
            break;
        }
    }
    return out;
}

// The rows of the time tab, by what the reading says (core/time/README.md): the question that is up (TimeReading::question), how far the time is
// trusted (time::trustOf), and whether Windows' time differs from the wall's (windowsWall). Never from the warning bits themselves (ruling 549).
//  - the wall and Windows differ: BOTH times, each with its own button; a third button says that neither is right and is what the tab opens on;
//  - one time: the question, «لا» first and with the focus, «نعم» after it (ruling 151), and "compare with a phone";
//  - before the build: no «نعم» at all (core refuses it); a zone warning alone is not a question and has none either (only Windows can fix it).
void SettingsModel::addTimeRows(QVector<Row>& out, int timeFit) const {
    auto header = [&](Str s) {
        Row r;
        r.id = QStringLiteral("header.") + QString::number(static_cast<int>(s));
        r.kind = RowKind::Header;
        r.label = str(s);
        out.push_back(r);
    };
    auto info = [&](const QString& id, const QString& hint, bool danger = false, int essential = 0) {
        Row r;
        r.id = id;
        r.kind = RowKind::Info;
        r.hint = hint;
        r.danger = danger;
        r.essential = essential;
        out.push_back(r);
    };
    auto action = [&](const QString& id, const QString& label, bool half = false, bool answers = false, int essential = 0) {
        Row r;
        r.id = id;
        r.kind = RowKind::Action;
        r.label = label;
        r.half = half;
        r.answersTime = answers;
        r.essential = essential;
        out.push_back(r);
    };
    auto clockRow = [&](const QString& id, const common::CivilDateTime& t, const QString& caption, bool compact, bool half, bool withDate = true, int essential = 0) {
        Row r;
        r.id = id;
        r.kind = RowKind::Clock;
        r.label = withDate ? clockDateText(t) : QString();
        r.value = clockTimeText(t);
        r.hint = caption;
        r.compact = compact;
        r.half = half;
        r.essential = essential;
        out.push_back(r);
    };

    // The way to put the time right (M-G5 Phase 3): from a paired phone, or in Windows' own dialog behind a button, with the typed steps beneath it
    // for a PC where the dialog does not open (ruling 379). A zone warning has only the second, with the step that changes the zone.
    // A zone warning gets its step FIRST, whatever else is wrong with the time (ruling 693: a Doubt with a zone warning shows both, one launcher for both).
    auto fixBlock = [&](bool zoneStep, bool phoneStep) {
        if (zoneStep) info(QStringLiteral("time.fix"), str(Str::TimeStepZone));
        // no phone is paired: the words cannot be followed, so the button that pairs one stands in their place (1.0.6, E-5)
        if (phoneStep && env_.secrets->devices().isEmpty()) action(QStringLiteral("time.pair"), str(Str::TimePair));
        else if (phoneStep) info(zoneStep ? QStringLiteral("time.fixphone") : QStringLiteral("time.fix"), str(Str::TimeStepPhone));
        action(QStringLiteral("time.open"), str(Str::TimeOpen));
        info(QStringLiteral("time.fix2"), str(Str::TimeOpenNote));
    };

    // The date and time set here, on the wall (1.0.6, E-1b): the one way that needs no phone and no Windows password. It confirms no time by itself.
    // Where the state needs a time it is the first step, right under the answers; everywhere else it is last. A zone warning alone has it too: a wrong time
    // typed here under a wrong Windows zone leaves that state, and must be mended where it was typed.
    auto setHere = [&](int essential = 0) { action(QStringLiteral("time.set"), str(Str::TimeSetOpen), false, false, essential); };

    auto beforeLine = [&] {
        info(QStringLiteral("time.before"), str(Str::TimeBeforeChange).arg(formatWall(*clock_->wallBeforeChange), formatWall(clock_->wall)));
    };

    if (!clock_) {
        info(QStringLiteral("time.none"), str(Str::TimeNoSource));
        header(Str::TimeFixHeader);
        fixBlock(false, true);
        return;
    }
    const ClockView& v = *clock_;
    const bool zoneBit = (v.warnings & time::kTimeWarningOsOffsetDisagrees) != 0;
    const bool unset = v.trust == time::TimeTrust::Unset;
    const bool trusted = v.trust == time::TimeTrust::Trusted;
    const bool asks = v.question == time::TimeQuestion::Confirm || v.question == time::TimeQuestion::ZoneChanged;
    const bool two = v.windowsWall.has_value();
    const bool pair = two && (asks || trusted);   // both times, a button for each: only where «the wall's time is right» can be answered

    if (trusted && !two) {
        // nothing to ask: today's screen
        header(Str::TimeTabHeader);
        // the date, the question and «نعم» are in view when the tab opens: at the largest text on 1366x768 the button was cut at its bottom, so the
        // screen yields as a question does (ruling 706's levels), and at level 2 the time is drawn in the compact size
        clockRow(QStringLiteral("time.clock"), v.wall, QString(), timeFit >= 2, false, true, 1);
        info(QStringLiteral("time.question"), str(Str::TimeQuestion), false, 1);
        action(QStringLiteral("time.confirm"), str(Str::TimeYes), false, false, 1);
        header(Str::TimeFixHeader);
        fixBlock(false, true);
        setHere();
        return;
    }

    // (two times side by side need the room of the screen: the question itself says that the time is in doubt, so the doubt line is left out there)
    if (unset) info(QStringLiteral("time.warn"), str(Str::TimeWarnOld), true);
    else if (v.trust == time::TimeTrust::Doubt && !pair) info(QStringLiteral("time.warn"), str(Str::TimeWarnDoubt), true);
    // A time question that is open puts the zone warning in its one-line name when the sentence does not leave the question room (ruling 706 c); the zone step
    // stays below, and the tab already says that something lies below.
    if (v.warnings & time::kTimeWarningOsOffsetDisagrees) {
        const bool oneLine = asks && timeFit >= 3;
        info(QStringLiteral("time.zone"), str(oneLine ? Str::TimeWarnZoneShort : Str::TimeWarnZone), true);
        if (oneLine) out.back().shortLabel = str(Str::TimeWarnZoneShorter);   // the painter takes it only where the first does not fit one line
    }
    if (v.question == time::TimeQuestion::ZoneChanged) {
        info(QStringLiteral("time.zonechanged"), str(Str::TimeZoneChanged));
        if (v.wallBeforeChange && timeFit < 4) beforeLine();
    }

    if (pair) {
        info(QStringLiteral("time.question"), str(Str::TimeWhich), false, 1);
        // each time carries its date only when the two are on different days; on one day the date is said once, above them, and 720p has room for one
        const bool sameDay = v.wall.date == v.windowsWall->date;
        if (sameDay) info(QStringLiteral("time.date"), clockDateText(v.wall), false, 1);   // the date once, above both times (ruling 686)
        clockRow(QStringLiteral("time.clock"), v.wall, str(Str::TimeCapWall), true, true, !sameDay, 1);
        clockRow(QStringLiteral("time.windowsclock"), *v.windowsWall, str(Str::TimeCapWindows), true, true, !sameDay, 1);
        action(QStringLiteral("time.confirm"), str(Str::TimeKeepWall), true, true, 1);
        action(QStringLiteral("time.windows"), str(Str::TimeTakeWindows), true, true, 1);
        action(QStringLiteral("time.no"), str(Str::TimeNeither), false, false, 1);
        if (timeFit >= 2) {
            // ruling 706 b: the three answers in one row, the first at the right: وقت الشاشة / وقت ويندوز / كلاهما خاطئ; the short labels are used where the long do not fit
            for (Row& r : out) {
                if (r.id == QLatin1String("time.confirm")) r.shortLabel = str(Str::TimeKeepWallShort);
                else if (r.id == QLatin1String("time.windows")) r.shortLabel = str(Str::TimeTakeWindowsShort);
                else if (r.id == QLatin1String("time.no")) r.shortLabel = r.label;
                else continue;
                r.half = false;
                r.third = true;
            }
        }
    } else {
        clockRow(QStringLiteral("time.clock"), v.wall, QString(), true, false, true, asks ? 1 : 0);
        if (two && unset) {
            // Unset with Windows' own time after the build (a lost correction): the wall's time is certainly wrong, Windows' can be taken. A zone warning
            // alone offers no such button (ruling 690): a tied time is not mended by Windows' hour, and the zone is mended in Windows' dialog.
            info(QStringLiteral("time.windowsline"), str(Str::TimeCapWindows) + QStringLiteral(": ") + formatWall(*v.windowsWall));
            action(QStringLiteral("time.windows"), str(Str::TimeTakeWindows), false, true);
        }
        if (asks) {
            info(QStringLiteral("time.question"), str(Str::TimeQuestionSuspect), false, 1);
            action(QStringLiteral("time.no"), str(Str::TimeNo), true, false, 1);
            action(QStringLiteral("time.confirm"), str(Str::TimeYes), true, true, 1);
        }
    }
    // Doubt with one time: «the first step is in view at normal and large text» (ruling 691), so it is marked as essential, but not with a zone warning
    // (ruling 706 c).
    const bool needsTime = asks || unset || v.trust == time::TimeTrust::Doubt;
    if (needsTime) setHere(asks && !pair && !zoneBit ? 2 : 0);
    if (v.question == time::TimeQuestion::ZoneChanged && v.wallBeforeChange && timeFit >= 4) beforeLine();   // below the answers (ruling 736): it stays on the tab
    if (unset) {
        info(QStringLiteral("time.battery"), str(Str::TimeBattery));
        info(QStringLiteral("time.contact"), shell::ErrorPresenter::contactLine(env_.config->config().supportContact, false));   // whom to call for it; never empty
    }
    if (asks) {
        fixBlock(zoneBit, true);
        info(QStringLiteral("time.fix3"), str(pair ? Str::TimeThenChoose : Str::TimeThenYes));
    } else if (v.trust == time::TimeTrust::Zone) {
        fixBlock(true, false);
        if (!needsTime) setHere();
    } else if (unset) {
        fixBlock(zoneBit, true);
    } else {
        header(Str::TimeFixHeader);
        fixBlock(zoneBit, true);
        if (!needsTime) setHere();
    }
}

void SettingsModel::addAdvancedSpecials(QVector<Row>& out) const {
    const Config& c = env_.config->config();
    auto header = [&](Str s) {
        Row r;
        r.id = QStringLiteral("header.") + QString::number(static_cast<int>(s));
        r.kind = RowKind::Header;
        r.label = str(s);
        out.push_back(r);
    };
    auto info = [&](const QString& id, const QString& label, const QString& value, const QString& hint = QString()) {
        Row r;
        r.id = id;
        r.kind = RowKind::Info;
        r.label = label;
        r.value = value;
        r.hint = hint;
        out.push_back(r);
    };
    auto action = [&](const QString& id, const QString& label, bool enabled = true, bool danger = false, const QString& value = QString()) {
        Row r;
        r.id = id;
        r.kind = RowKind::Action;
        r.label = label;
        r.value = value;
        r.enabled = enabled;
        r.danger = danger;
        out.push_back(r);
    };

    // --- ruling 204: the zone and the Fajr angle, which the other tabs do not show ---
    {
        const QString zone = shell::place::zoneValue(c.zone, shell::place::defaultTzDir(), env_.clock->nowUtc());
        const bool angle = c.method == QLatin1String("JafariWide");
        if (!zone.isEmpty() || angle) header(Str::CalcHeader);
        if (!zone.isEmpty()) info(QStringLiteral("loc.zone"), str(Str::LocZone), zone);
        if (angle) info(QStringLiteral("method.angle"), str(Str::FajrAngle), text::ltrIsolate(text::toArabicIndic(QStringLiteral("18°"))));
    }

    // --- PIN: the state is the secrets store's, read now, never a config flag (old defect 3: the toggle lied) ---
    header(Str::PinHeader);
    switch (env_.secrets->pinState()) {
        case security::PinState::NotSet:
            info(QStringLiteral("pin.status"), str(Str::PinStatus), str(Str::PinOff));
            action(QStringLiteral("pin.set"), str(Str::PinSetAction));
            break;
        case security::PinState::Set:
            info(QStringLiteral("pin.status"), str(Str::PinStatus), str(Str::PinOn));
            action(QStringLiteral("pin.change"), str(Str::PinChangeAction));
            action(QStringLiteral("pin.clear"), str(Str::PinClearAction), true, true);
            break;
        case security::PinState::Unavailable:
            info(QStringLiteral("pin.status"), str(Str::PinStatus), str(Str::PinUnavailable));
            break;
    }
    info(QStringLiteral("pin.hint"), QString(), QString(), str(Str::PinHint));
    if (const SettingDef* d = findDef(QStringLiteral("supportContact"))) out.push_back(rowFromDef(*d, c));

    // --- phones ---
    header(Str::DevicesHeader);
    const QVector<security::DeviceInfo> devices = env_.secrets->devices();
    const QSet<QString> connected = env_.hub->services.connectedDevices ? env_.hub->services.connectedDevices() : QSet<QString>();
    if (devices.isEmpty()) {
        info(QStringLiteral("devices.none"), QString(), QString(), str(Str::DevicesNone));
    } else {
        for (const security::DeviceInfo& d : devices) {
            Row r;
            r.id = QStringLiteral("device:") + d.id;
            r.kind = RowKind::Action;
            r.label = d.name;
            r.danger = true;
            if (connected.contains(d.id)) {
                r.value = str(Str::DeviceConnected);
            } else {
                r.value = lastSeenText(d.lastSeenUtcMs);
            }
            out.push_back(r);
        }
    }

    // --- undo list ---
    header(Str::UndoHeader);
    const QVector<config::UndoListItem> undo = env_.config->undoList();
    if (undo.isEmpty()) {
        info(QStringLiteral("undo.none"), QString(), QString(), str(Str::UndoNone));
    } else {
        int n = 0;
        for (const config::UndoListItem& u : undo) {
            if (++n > config::kUndoDepth) break;   // the store keeps ten; the list shows all of them (it showed five)
            info(QStringLiteral("undo.item.") + QString::number(n), QString(), QString(), u.summariesAr.join(QStringLiteral(" · ")));
        }
        action(QStringLiteral("undo.last"), str(Str::UndoLast));
    }

    // --- backup, diagnostics ---
    header(Str::BackupHeader);
    // UX-D24: one sentence for the two buttons that are greyed while the backup feature is off (the toggle is the first row of «الميزات», above).
    if (!c.features.configBackup) info(QStringLiteral("backup.off"), QString(), QString(), str(Str::BackupOffNote));
    action(QStringLiteral("backup.export"), str(Str::Export), c.features.configBackup);
    action(QStringLiteral("backup.import"), str(Str::Import), c.features.configBackup);
    header(Str::DiagHeader);
    info(QStringLiteral("diag.hint"), QString(), QString(), str(Str::DiagText));
    // A second copy that cannot be kept up to date is said in words (never as a code): the settings and the own items are still saved.
    if (!env_.config->lastGoodIssue().isEmpty()) {
        info(QStringLiteral("diag.lastgood.config"), QString(), QString(), str(Str::DiagLastGoodConfig));
        out.last().danger = true;
    }
    if (env_.library && !env_.library->custom().lastGoodIssue().isEmpty()) {
        info(QStringLiteral("diag.lastgood.custom"), QString(), QString(), str(Str::DiagLastGoodCustom));
        out.last().danger = true;
    }
    action(QStringLiteral("diag.export"), str(Str::DiagExport));

    // --- update ---
    header(Str::UpdHeader);
    if (const SettingDef* d = findDef(QStringLiteral("update.auto"))) out.push_back(rowFromDef(*d, c));
    const UpdateStatus us = env_.hub->update()->status();
    const QString version = !us.currentVersion.isEmpty() ? us.currentVersion : env_.hub->services.appVersion;
    if (!version.isEmpty()) info(QStringLiteral("update.version"), QString(), QString(), str(Str::UpdVersion).arg(text::ltrIsolate(version)));
    using P = UpdateStatus::Phase;
    using W = UpdateStatus::Wait;
    QString held;   // why it does not go by itself, while nobody has asked for it
    if (us.wait == W::NotHere) held = str(Str::UpdHeldNotHere);   // ruling 725: and nobody can ask for it here
    else if (us.wait == W::ClockUnset) held = str(Str::UpdHeldUnset);
    else if (us.wait == W::ClockLostAtRestart) held = str(Str::UpdHeldLost);
    else if (us.wait == W::AutoOff) held = str(Str::UpdHeldAutoOff).arg(str(Str::UpdAuto), str(Str::Off));
    // once he has asked: what it waits for. This line says when, so the heading does not (ruling 757)
    const QString asked = us.wait == W::AfterPrayer ? str(Str::UpdWaitPrayer) : us.wait == W::CloseSettings ? str(Str::UpdWaitSettings) : QString();
    // D8: after a rollback nothing newer is offered, but "up to date" would hide that the last update failed here
    const QString failedHere = us.failedVersion.isEmpty() ? QString() : str(Str::UpdFailedHere).arg(text::ltrIsolate(us.failedVersion));
    if (us.phase == P::UpToDate || us.phase == P::Downloading || us.phase == P::Ready) checkAsked_ = false;   // the asked check has been answered with something other than a failure
    switch (us.phase) {
        case P::Disabled: info(QStringLiteral("update.status"), QString(), QString(), str(Str::UpdDisabled)); break;
        case P::Idle: info(QStringLiteral("update.status"), QString(), QString(), failedHere.isEmpty() ? str(Str::UpdIdle) : failedHere); break;
        case P::Checking: info(QStringLiteral("update.status"), QString(), QString(), str(Str::UpdChecking)); break;
        case P::UpToDate: info(QStringLiteral("update.status"), QString(), QString(), failedHere.isEmpty() ? str(Str::UpdUpToDate) : failedHere); break;
        case P::Downloading:
            info(QStringLiteral("update.status"), QString(), QString(), str(Str::UpdDownloading).arg(text::toArabicIndic(QString::number(us.percent))));
            break;
        case P::Ready:
            info(QStringLiteral("update.status"), QString(), QString(),
                 str(!asked.isEmpty() ? Str::UpdReadyAsked : !held.isEmpty() ? Str::UpdReadyHeld : Str::UpdReady).arg(text::ltrIsolate(us.version)));
            break;
        case P::Failed: {
            // UX-D1: the title AND the hint of the reason, then what the toast ends with: the support code and whom to call (rulings 651, 753).
            if (us.errorCode.empty()) {
                info(QStringLiteral("update.status"), QString(), QString(), str(Str::UpdFailed));
                break;
            }
            // UX-D14: no internet while the wall looks by itself is not a fault: it works as it is and will look again. A check the person asked for answers in full.
            if (us.errorCode == "update.transport" && c.updateAuto && !checkAsked_) {
                info(QStringLiteral("update.status"), QString(), QString(), str(Str::UpdOffline));
                break;
            }
            info(QStringLiteral("update.status"), QString(), QString(),
                 str(Str::UpdFailed) + QStringLiteral(" — ") +
                     shell::ErrorPresenter::panelText(us.errorCode, shell::ErrorPresenter::Help::CallSupport,
                                                      env_.config ? env_.config->config().supportContact : QString()));
            break;
        }
    }
    // two buttons, two ids: an Enter meant for "check now" must never reach "install now", which took its place meanwhile
    if (us.phase == P::Idle || us.phase == P::UpToDate || us.phase == P::Failed) action(QStringLiteral("update.action"), str(Str::UpdCheckNow));
    if (us.phase == P::Ready) {   // the reason stands above the button; once asked for, what it waits for takes the button's place
        if (!held.isEmpty()) info(QStringLiteral("update.wait"), QString(), QString(), held);
        if (!asked.isEmpty()) info(QStringLiteral("update.wait"), QString(), QString(), asked);
        else if (us.wait != W::NotHere) {   // ruling 725: no button here
            action(QStringLiteral("update.install"), str(Str::UpdInstallNow), true, false);
            out.last().seenBeforeEnter = true;   // an install blanks the wall for about a minute: never from a key press on a button that is not in view (1.0.4 row 39)
        }
    }
}

const Row* SettingsModel::findRow(const QString& rowId) const {
    for (int t = 0; t < kTabCount; ++t) {
        for (const Row& r : rows(static_cast<Tab>(t))) {
            if (r.id == rowId) {
                lastFound_ = r;
                return &lastFound_;
            }
        }
    }
    return nullptr;
}

// ---- data-driven writes ----------------------------------------------------------------------------------------------------------

QVector<Choice> SettingsModel::choices(const QString& rowId) const {
    const SettingDef* d = findDef(rowId);
    return d && d->choices ? d->choices(env_, env_.config->config()) : QVector<Choice>();
}

QString SettingsModel::currentChoice(const QString& rowId) const {
    const SettingDef* d = findDef(rowId);
    return d && d->current ? d->current(env_, env_.config->config()) : QString();
}

common::Status SettingsModel::setChoice(const QString& rowId, const QString& choiceId) {
    const SettingDef* d = findDef(rowId);
    if (!d || !d->setChoice) return fail(codes::kUnknownRow, "no such choice row");
    bool known = false;
    for (const Choice& x : d->choices(env_, env_.config->config())) known = known || x.id == choiceId;
    if (!known) return fail(codes::kUnknownRow, "value is not one of the choices");
    return apply([&](Config& c) { d->setChoice(env_, c, choiceId); });
}

common::Status SettingsModel::setBool(const QString& rowId, bool on) {
    const SettingDef* d = findDef(rowId);
    if (!d || !d->setBool) return fail(codes::kUnknownRow, "no such toggle row");
    return apply([&](Config& c) { d->setBool(c, on); });
}

common::Status SettingsModel::toggle(const QString& rowId) {
    const SettingDef* d = findDef(rowId);
    if (!d || !d->getBool) return fail(codes::kUnknownRow, "no such toggle row");
    return setBool(rowId, !d->getBool(env_.config->config()));
}

common::Status SettingsModel::setStep(const QString& rowId, int value) {
    const SettingDef* d = findDef(rowId);
    if (!d || !d->setInt) return fail(codes::kUnknownRow, "no such stepper row");
    const int v = std::clamp(value, d->min, d->max);
    return apply([&](Config& c) { d->setInt(c, v); });
}

common::Status SettingsModel::setText(const QString& rowId, const QString& t) {
    const SettingDef* d = findDef(rowId);
    if (!d || !d->setText) return fail(codes::kUnknownRow, "no such text row");
    if (t.size() > d->maxChars) return common::Status::failure(config::kErrInvalidValue, "text too long");
    return apply([&](Config& c) { d->setText(c, t); });
}

TextSpec SettingsModel::textSpec(const QString& rowId) const {
    TextSpec s;
    const SettingDef* d = findDef(rowId);
    if (!d || !d->getText) return s;
    s.title = str(d->label);
    s.initial = d->getText(env_.config->config());
    s.maxChars = d->maxChars;
    // UX-D9 (ruling 645): the layout line under every field; the phone line under the announcement only, because the phone sets nothing else
    // (README 4.1: no screen, card or guide sends a person to the phone for the mosque's name or the support contact).
    const QString phone = rowId == QLatin1String("announcementText") ? announcementPhoneHint() : QString();
    s.hint = phone.isEmpty() ? str(Str::TypeHint) : str(Str::TypeHint) + QLatin1Char('\n') + phone;
    s.hintLatin = phone.isEmpty() ? str(Str::TypeHintLatin) : str(Str::TypeHintLatin) + QLatin1Char('\n') + phone;
    if (rowId == QLatin1String("mosqueName")) s.emptyMessage = str(Str::NameEmpty);   // an empty name would silently become «مئذنة» (core/config/schema.cpp)
    return s;
}

QString SettingsModel::currentText(const QString& rowId) const {
    const SettingDef* d = findDef(rowId);
    return d && d->getText ? d->getText(env_.config->config()) : QString();
}

TextSpec SettingsModel::imamAddSpec() const {
    TextSpec s;
    s.title = str(Str::ImamAdd);
    s.maxChars = config::kMaxImamName;
    s.hint = str(Str::TypeHint);
    s.hintLatin = str(Str::TypeHintLatin);
    return s;
}

QString SettingsModel::announcementPhoneHint() const {
    const QVector<security::DeviceInfo> devices = env_.secrets->devices();
    if (devices.isEmpty()) return str(Str::PhoneHintNone);
    const bool served = env_.hub && env_.hub->services.connectedDevices;   // no server wired (a test, a build without phones): nobody is connected
    const QSet<QString> connected = served ? env_.hub->services.connectedDevices() : QSet<QString>();
    for (const security::DeviceInfo& d : devices)
        if (connected.contains(d.id)) return str(Str::PhoneHintConnected);
    return str(Str::PhoneHintOffline);
}

// ---- imams -----------------------------------------------------------------------------------------------------------------------

QStringList SettingsModel::imams() const { return env_.config->config().imamList; }

common::Status SettingsModel::addImam(const QString& name) {
    const QString n = name.trimmed();
    if (n.isEmpty()) return common::Status();
    if (const common::Status l = locked(); !l.ok()) return l;
    // the list as the config keeps it: names that differ in letter case only are one name (normalize), so the one that is selected is the list's own
    QString listed;
    for (const QString& have : imams())
        if (have.toCaseFolded() == n.toCaseFolded()) listed = have;
    if (listed.isEmpty())
        if (const common::Status room = imamListRoom(); !room.ok()) return room;
    return apply([&](Config& c) {
        if (listed.isEmpty()) c.imamList.push_back(n);
        c.imamName = listed.isEmpty() ? n : listed;
    });
}

common::Status SettingsModel::imamListRoom() const {
    if (imams().size() < config::kMaxImamList) return common::Status();
    return fail(codes::kImamListFull, "the imam list is full");
}

common::Status SettingsModel::removeImam(const QString& name) {
    return apply([&](Config& c) {
        c.imamList.removeAll(name);
        // removing the current imam falls back to the first remaining name, or none (old behaviour, spec-renderer-2 imam row)
        if (c.imamName == name) c.imamName = c.imamList.isEmpty() ? QString() : c.imamList.first();
    });
}

common::Status SettingsModel::undo() {
    if (const common::Status l = locked(); !l.ok()) return l;
    const auto r = env_.config->undo();
    if (!r.ok()) return common::Status::failure(r.error().code, r.error().message);
    return common::Status();
}

// ---- logo ------------------------------------------------------------------------------------------------------------------------

QString SettingsModel::logoPath() const { return env_.dataDir + QStringLiteral("/logo.png"); }
bool SettingsModel::hasLogo() const { return ops().exists(logoPath()); }

common::Status SettingsModel::setLogo(const QString& pngFile) {
    if (const common::Status l = locked(); !l.ok()) return l;
    QFile in(pngFile);
    if (!in.open(QIODevice::ReadOnly)) return fail(codes::kFile, "cannot open the logo file");
    if (in.size() > kMaxLogoBytes) return fail(codes::kLogoTooBig, "logo larger than 2 MB");
    const QByteArray bytes = in.readAll();
    static const char magic[8] = {char(0x89), 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (bytes.size() < 8 || bytes.left(8) != QByteArray(magic, 8)) return fail(codes::kLogoNotPng, "not a PNG");
    QDir().mkpath(env_.dataDir);
    // the atomic, synced write (ruling 119): a failure leaves the old logo whole
    if (!library::writeFileAtomically(ops(), logoPath(), bytes).ok()) return fail(codes::kFile, "cannot write the logo");
    return common::Status();
}

common::Status SettingsModel::removeLogo() {
    if (const common::Status l = locked(); !l.ok()) return l;
    if (hasLogo() && !ops().remove(logoPath()).ok()) return fail(codes::kFile, "cannot remove the logo");
    return common::Status();
}

// ---- backup ----------------------------------------------------------------------------------------------------------------------

common::Result<QString> SettingsModel::exportConfig(const QString& dir) const {
    if (!unlocked_) return common::Result<QString>::failure(codes::kLocked, "export before the gate opened");
    const common::CivilDateTime t = env_.osClock->osWallFields();
    auto two = [](int n) { return QStringLiteral("%1").arg(n, 2, 10, QLatin1Char('0')); };
    const QString stamp = QStringLiteral("%1%2%3-%4%5%6").arg(t.date.y, 4, 10, QLatin1Char('0')).arg(two(t.date.m)).arg(two(t.date.d)).arg(two(t.hour)).arg(two(t.minute)).arg(two(t.second));
    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("mithnah.config-export"));
    // version 2: the same file also carries the own items and the favourites (decision 7); a version 1 reader finds its "config" where it was
    root.insert(QStringLiteral("formatVersion"), env_.library ? kBackupVersion : 1);
    root.insert(QStringLiteral("exportedAt"), stamp);
    root.insert(QStringLiteral("config"), config::configToJson(env_.config->config()));
    if (env_.library) {
        const QJsonObject members = env_.library->backupMembers();
        for (auto it = members.begin(); it != members.end(); ++it) root.insert(it.key(), it.value());
    }
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (!QFileInfo(dir).isDir()) return common::Result<QString>::failure(codes::kFile, "destination folder missing");
    QString path = dir + QStringLiteral("/mithnah-settings-") + stamp + QStringLiteral(".json");
    // the atomic, synced write (ruling 119): a failed export never leaves a half file, and an earlier file of the same name stays whole
    if (!library::writeFileAtomically(ops(), path, bytes).ok()) return common::Result<QString>::failure(codes::kFile, "cannot write the export");
    return path;
}

namespace {

QByteArray readContentFile(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QStringList marjaIdsOf(const QByteArray& json) {
    QStringList ids;
    const QJsonArray rows = QJsonDocument::fromJson(json).object().value(QStringLiteral("marjas")).toArray();
    for (const QJsonValue& row : rows) {
        const QString id = row.toObject().value(QStringLiteral("id")).toString();
        if (!id.isEmpty()) ids << id;
    }
    return ids;
}

/// How far from the end of the bytes a parse error may lie and still be «the input ended here» (Qt reports an unterminated string or object at the end, a cut
/// literal or number a few bytes before it).
constexpr qint64 kCutEndSlack = 16;

/// The bytes open with `{` and the "config" member (an optional UTF-8 BOM and white space allowed): the first thing a settings export or a backup says.
bool opensWithTheConfigMember(const QByteArray& bytes) {
    int i = bytes.startsWith("\xEF\xBB\xBF") ? 3 : 0;
    const int n = bytes.size();
    auto skip = [&] {
        while (i < n && (bytes.at(i) == ' ' || bytes.at(i) == '\n' || bytes.at(i) == '\r' || bytes.at(i) == '\t')) ++i;
    };
    auto eat = [&](const QByteArray& token) {
        if (bytes.mid(i, token.size()) != token) return false;
        i += token.size();
        return true;
    };
    skip();
    if (!eat("{")) return false;
    skip();
    if (!eat("\"config\"")) return false;
    skip();
    if (!eat(":")) return false;
    skip();
    return eat("{");
}

}  // namespace

common::Status SettingsModel::importConfig(const QString& file) {
    lastNotices_.clear();
    if (const common::Status l = locked(); !l.ok()) return l;
    if (const QFileInfo info(file); info.exists() && info.size() > kMaxBackupBytes) return fail(codes::kImportTooBig, "import file too large");   // before it is read
    auto read = ops().readAll(file);   // the file is only ever read
    if (!read.ok()) return fail(codes::kFile, "cannot open the import file");
    const QByteArray bytes = read.value();
    const qint64 fileSize = bytes.size();
    if (fileSize > kMaxBackupBytes) return fail(codes::kImportTooBig, "import file too large");
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (fileSize > config::kMaxFileBytes) return fail(codes::kImportTooBig, "import file too large");
        // Ruling 824(c), ruling 861: a backup of the app's own that was cut short is told apart from a file that never was one, by two signals, both only when the parse fails
        // AT THE END of the bytes (a spoiled byte in the middle of a whole file fails in the middle and is no cut):
        //  1. the file names the app's own format, searched in the whole buffer: Qt writes the keys sorted, so in a real export "format" comes near the END (config, custom,
        //     exportedAt, favourites, format) and a cut at 30, 60 or 90 % has usually lost it;
        //  2. so the shape counts too: the file opens (after an optional BOM and spaces) with `{` and the "config" member, which sorts first in an export.
        // A foreign file cut short has neither; a cut so early that the "config" key is not yet whole stays kImportInvalid.
        if (pe.error != QJsonParseError::NoError && pe.offset >= bytes.size() - kCutEndSlack &&
            (bytes.contains("\"mithnah.config-backup\"") || bytes.contains("\"mithnah.config-export\"") || opensWithTheConfigMember(bytes)))
            return fail(codes::kImportCutShort, "a backup of this app that was cut short");
        return fail(codes::kImportInvalid, "not a JSON object");
    }
    QJsonObject cfg = doc.object();
    // a settings file alone is small; only a backup with the own items may be larger
    if (fileSize > config::kMaxFileBytes && !cfg.contains(QStringLiteral("custom"))) return fail(codes::kImportTooBig, "import file too large");
    const QString format = cfg.value(QStringLiteral("format")).toString();
    std::optional<library::LibraryService::BackupData> libraryData;
    Config next;
    if (format.isEmpty() && !cfg.contains(QStringLiteral("format"))) {
        // A settings file of the old app has no marker of its own; a bare config of this app has schema 3 and no location/method pair.
        if (legacy_import::isLegacyExport(cfg)) {   // a string schemaVersion included (core, ruling 109)
            const library::ContentPaths paths = env_.library ? env_.library->paths() : library::defaultContentPaths();
            const auto cities = legacy_import::CityIndex::fromJson(readContentFile(paths.data(QStringLiteral("cities.json"))));
            const QStringList marjas = marjaIdsOf(readContentFile(paths.data(QStringLiteral("marjas.json"))));
            if (!cities.ok() || marjas.isEmpty()) return fail(codes::kImportNoTables, "the city or marja table is missing");
            const auto mapped = legacy_import::importLegacyExport(bytes, {cities.value(), marjas}, env_.config->config());
            if (!mapped.ok()) {
                const std::string& code = mapped.error().code;
                if (code == legacy_import::kErrTooLarge) return fail(codes::kImportTooBig, "import file too large");
                if (code == legacy_import::kErrFutureSchema) return fail(codes::kImportNewer, "written by a newer version");
                return fail(codes::kImportInvalid, "not a settings file this app can read");
            }
            next = mapped.value().config;
            for (const legacy_import::Notice& n : mapped.value().notices) lastNotices_ << n.code;
            return finishImport(std::move(next), std::nullopt);
        }
    } else {
        if (format != QLatin1String("mithnah.config-export") && format != QLatin1String("mithnah.config-backup")) return fail(codes::kImportInvalid, "unknown format");
        if (!cfg.value(QStringLiteral("config")).isObject()) return fail(codes::kImportInvalid, "no config member");
        const int fileVersion = cfg.value(QStringLiteral("formatVersion")).toInt(1);
        if (fileVersion >= kBackupVersion && env_.library) {
            // version 2 is one file with all three: a missing or broken member is a broken file, never "restore what is there"
            auto parsed = library::LibraryService::parseBackupMembers(cfg.value(QStringLiteral("custom")), cfg.value(QStringLiteral("favourites")));
            if (!parsed.ok()) return fail(codes::kImportInvalid, "the own items or favourites in the file are not valid");
            libraryData = std::move(parsed).value();
        }
        cfg = cfg.value(QStringLiteral("config")).toObject();
    }
    if (QJsonDocument(cfg).toJson(QJsonDocument::Compact).size() > config::kMaxFileBytes) return fail(codes::kImportTooBig, "config too large");
    const std::optional<double> ver = config::schemaVersionOf(cfg);
    if (!ver) return fail(codes::kImportInvalid, "no schemaVersion");
    if (*ver > config::kSchemaVersion) return fail(codes::kImportNewer, "written by a newer version");
    const config::MigrationChain chain = config::MigrationChain::production();
    if (*ver < chain.minReadableVersion()) return fail(codes::kImportOld, "too old to migrate");
    if (*ver < config::kSchemaVersion) {
        const auto m = chain.migrate(cfg, static_cast<int>(*ver));
        if (!m.ok()) return fail(codes::kImportOld, "migration failed");
        cfg = m.value();
    }
    next = config::parseConfig(cfg).config;
    return finishImport(std::move(next), std::move(libraryData));
}

common::Status SettingsModel::finishImport(Config next, std::optional<library::LibraryService::BackupData> libraryData) {
    const Config& now = env_.config->config();
    // an import never sends the wall back to the first-run screen, and a lock without a PIN could not be opened again
    if (now.onboardingCompleted) next.onboardingCompleted = true;
    if (env_.secrets->pinState() != security::PinState::Set) next.features.kioskLock = false;
    // Everything that can be checked is checked before the first write: the file is read and valid (above), both stores of the library and the
    // config can be saved now.
    if (!env_.config->isWritable()) return fail(codes::kFile, "the settings cannot be saved now");
    if (libraryData) {
        if (const common::Status s = env_.library->canRestoreBackup(); !s.ok()) return s;
    }
    // The writes: the own items and favourites first (undone if the next one fails), the config last (it clears the undo list and it is
    // what the screen shows). A power cut between them leaves the new items beside the old settings; running the import again completes it.
    // Three files are written one after the other, and no journal covers them together: a marker file is written before the first write and
    // removed after the last (ruling 110). It stays when the state is not known to be whole (a cut, or a put-back that failed too): the wall
    // then says the restore did not finish and the operator runs it again. Only a restore of the own items needs it: the config alone is one
    // atomic write.
    std::optional<library::LibraryService::BackupData> before;
    // A marker already there is an earlier restore that did not finish: the state "before" is a half state, and putting it back is not a
    // whole state. Then a failure of this run leaves the marker, whatever the put-back did.
    const bool markerWasThere = libraryData && restoreMarkerPresent(ops(), env_.dataDir);
    if (libraryData) {
        if (!writeRestoreMarker(ops(), env_.dataDir).ok()) return fail(codes::kImportMarker, "cannot write the restore marker");
        bool rolledBack = false;
        auto done = env_.library->restoreBackup(*libraryData, &rolledBack);
        if (!done.ok()) {
            if (rolledBack && !markerWasThere) removeRestoreMarker(ops(), env_.dataDir);
            return done.error();
        }
        before = std::move(done).value();
    }
    const auto r = env_.config->replaceAll(next, config::Origin::Import);
    if (!r.ok()) {
        if (before && env_.library->putBackBackup(*before).ok() && !markerWasThere) removeRestoreMarker(ops(), env_.dataDir);
        return common::Status::failure(r.error().code, r.error().message);
    }
    if (libraryData) removeRestoreMarker(ops(), env_.dataDir);
    return common::Status();
}

// ---- phones, diagnostics ---------------------------------------------------------------------------------------------------------

common::Status SettingsModel::revokeDevice(const QString& deviceId) {
    if (const common::Status l = locked(); !l.ok()) return l;
    return env_.secrets->revokeDevice(deviceId);
}

QString SettingsModel::deviceName(const QString& deviceId) const {
    for (const security::DeviceInfo& d : env_.secrets->devices())
        if (d.id == deviceId) return d.name;
    return QString();
}

common::Result<QString> SettingsModel::exportDiagnostics(const QString& dir) const {
    if (!unlocked_) return common::Result<QString>::failure(codes::kLocked, "diagnostics before the gate opened");
    diagnostics::DiagnosticsRequest req;
    req.destinationDir = dir;
    req.logDir = env_.dataDir + QStringLiteral("/logs");
    req.configPath = env_.config->configPath();
    req.appVersion = env_.hub->services.appVersion;
    req.appRevision = env_.hub->services.appRevision;
    const auto r = diagnostics::exportDiagnostics(req, *env_.osClock);
    if (!r.ok()) return common::Result<QString>::failure(r.error().code, r.error().message);
    return r.value().folder;
}

}  // namespace mithnah::settings
