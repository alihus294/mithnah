#include "wall/wall_format.h"

#include <algorithm>
#include <cmath>

#include "common/count_text.h"
#include "text/arabic_digits.h"
#include "wall/wall_strings.h"
#include "wall/wall_turns.h"

namespace mithnah::wall {

namespace {
constexpr double kPi = 3.14159265358979323846;   // M_PI is not defined by MinGW's <cmath> under strict -std=c++17

QString hhmm(int hour, int minute) { return text::arabicIndicPadded(hour, 2) + QStringLiteral(":") + text::arabicIndicPadded(minute, 2); }
}  // namespace

ClockText clockText(int hour, int minute, bool twelveHour) {
    if (!twelveHour) return {hhmm(hour, minute), QString()};
    const int h12 = hour % 12 == 0 ? 12 : hour % 12;
    return {hhmm(h12, minute), hour < 12 ? strings::amSuffix() : strings::pmSuffix()};
}

QString timeOfDayText(int hour, int minute, bool twelveHour) {
    const ClockText c = clockText(hour, minute, twelveHour);
    return c.suffix.isEmpty() ? c.time : c.time + QLatin1Char(' ') + c.suffix;
}

QString wallTimeText(int hour, int minute, bool twelveHour) {
    const int shown = !twelveHour ? hour : hour % 12 == 0 ? 12 : hour % 12;
    return text::arabicIndicNumber(shown) + QStringLiteral(":") + text::arabicIndicPadded(minute, 2);
}

QString remainingText(common::UtcMs now, common::UtcMs at) {
    using common::countedUnit;
    using common::Unit;
    const Remaining r = remainingUntil(now, at);
    const std::int64_t h = r.minutes / 60, m = r.minutes % 60;
    QString words;
    if (r.minutes == 0) words = countedUnit(Unit::Second, r.seconds);
    else if (h == 0) words = countedUnit(Unit::Minute, m);
    else if (m == 0) words = countedUnit(Unit::Hour, h);
    else words = common::joinedCounts(countedUnit(Unit::Hour, h), countedUnit(Unit::Minute, m));
    return strings::countdownPrefix() + QLatin1Char(' ') + words;
}

QString wallDateText(const common::CivilDate& day, const hijri::HijriDate& date, bool night) {
    return (night ? strings::nightOf() + QLatin1Char(' ') : QString()) + strings::weekdayName(common::weekday(day)) + QLatin1Char(' ') + hijriDayMonth(date);
}

QString wallGregorianText(const common::CivilDate& date) {
    return text::arabicIndicNumber(date.d) + QLatin1Char(' ') + strings::gregorianMonthName(date.m);
}

bool isHonorific(const QString& title) {
    static const char16_t* const words[] = {u"الإمام", u"الرسول", u"النبي",  u"فاطمة",  u"الزهراء", u"الحسن",  u"الحسين", u"العسكري", u"المهدي",
                                            u"الهادي", u"الجواد", u"الرضا", u"الكاظم", u"الصادق", u"الباقر", u"السجاد", u"علي"};
    for (const char16_t* w : words)
        if (title.contains(QString::fromUtf16(w))) return true;
    return false;
}

QString daysLabel(int days) {
    return common::dayCountText(days);   // G48: the one formatter (core/common/count_text.h); the phone page reads the same rows of remote/protocol/vectors.json
}

QString gregorianText(const common::CivilDate& date) {
    return strings::weekdayName(common::weekday(date)) + QStringLiteral("، ") + text::arabicIndicNumber(date.d) + QStringLiteral(" ") +
           strings::gregorianMonthName(date.m) + QStringLiteral(" ") + text::arabicIndicNumber(date.y);
}

QString hijriDayMonth(const hijri::HijriDate& date) {
    return text::arabicIndicNumber(date.d) + QStringLiteral(" ") + hijri::monthNameAr(date.m);
}

QString hijriText(const hijri::HijriDate& date, bool night) {
    return (night ? strings::nightOf() + QStringLiteral(" ") : QString()) + hijriDayMonth(date) + QStringLiteral(" ") + text::arabicIndicNumber(date.y) + QStringLiteral(" ") + strings::hijriYearSuffix();
}

QPoint burnInDrift(common::UtcMs utc) {
    const std::int64_t minute = common::floorDiv(utc.ms, common::kMsPerMinute);
    const double t = static_cast<double>(minute) * 60.0;   // seconds, whole minutes
    const int x = static_cast<int>(std::lround(kDriftAmplitude * std::sin(2.0 * kPi * std::fmod(t, 300.0) / 300.0)));
    const int y = static_cast<int>(std::lround(kDriftAmplitude * std::sin(2.0 * kPi * std::fmod(t, 420.0) / 420.0)));
    return QPoint(x, y);
}

bool isDefaultLocation(const config::Config& config) {
    if (config.locationSource.has_value()) return false;
    const config::Location factory = config::defaultConfig().location;
    return config.location.lat == factory.lat && config.location.lng == factory.lng;
}

}  // namespace mithnah::wall
