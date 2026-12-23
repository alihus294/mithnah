// Pure formatting and small rules of the wall (work order 4-2): no widgets, no fonts, no clock. Everything takes its inputs as arguments
// so the unit tests need nothing but strings and numbers.
#pragma once

#include <QPoint>
#include <QString>

#include "common/civil_date.h"
#include "config/schema.h"
#include "hijri/hijri_calendar.h"

namespace mithnah::wall {

struct ClockText {
    QString time;     ///< "٠٧:٣٠" (hour padded to two digits, as the old formatClock)
    QString suffix;   ///< "ص" / "م" in 12 h, empty in 24 h
};
ClockText clockText(int hour, int minute, bool twelveHour);
/// "٠٧:٣٠ ص" / "١٩:٣٠": the time of a prayer cell.
QString timeOfDayText(int hour, int minute, bool twelveHour);

/// The countdown without its "بعد" prefix: hours > 0: "N ساعة و M دقيقة"; else minutes > 0: "M دقيقة و S ثانية"; else "S ثانية". Seconds
/// are floored, as the old formatCountdown; a time already passed shows "٠ ثانية".
QString countdownText(qint64 remainingMs);
/// Milliseconds (>= 1) until countdownText(remainingMs - delay) differs from countdownText(remainingMs): the next second while seconds are
/// shown, the next whole minute while only hours and minutes are.
qint64 countdownNextChangeMs(qint64 remainingMs);

/// What the wall shows of a time (ruling 887): no leading zero and no ص / م: "٧:٣٠", "١١:٥١"; in 24 h "١٩:٣٠".
QString wallTimeText(int hour, int minute, bool twelveHour);
/// wall_turns.h remainingUntil in words, with "بعد": "بعد ساعة و ٢٧ دقيقة", "بعد ٣٤ دقيقة", and in the last minute "بعد ٥٩ ثانية".
QString remainingText(common::UtcMs now, common::UtcMs at);
/// "الاثنين ٧ شوال"; with `night` "ليلة الثلاثاء ٨ شوال". `day` is the civil day the Hijri date belongs to (hijri::pivotedDay).
QString wallDateText(const common::CivilDate& day, const hijri::HijriDate& date, bool night);
/// "١٥ مارس".
QString wallGregorianText(const common::CivilDate& date);

/// The old HONORIFIC_RE: the title names an Imam, the Prophet or Fatima, so a circled "ع" follows it.
bool isHonorific(const QString& title);
/// "اليوم" / "غداً" / "بعد يومين" / "بعد ٣ أيام" / "بعد ١١ يوماً" (G48: common::dayCountText, the one formatter).
QString daysLabel(int days);
/// "الأحد، ١٢ ديسمبر ٢٠٢٦".
QString gregorianText(const common::CivilDate& date);
/// "٣ رجب ١٤٤٨ هـ"; with `night` (from maghrib the Islamic day is already the next one) "ليلة ٣ رجب ١٤٤٨ هـ".
QString hijriText(const hijri::HijriDate& date, bool night = false);
/// "٣ رجب": the meta line of the upcoming event.
QString hijriDayMonth(const hijri::HijriDate& date);

/// Announcement scroll: Arabic text moves leftwards (right-to-left), Latin text rightwards (spec-renderer-1). Dominance by letter count.
enum class MarqueeDirection { Leftwards, Rightwards };
MarqueeDirection marqueeDirection(const QString& text);
/// clamp(14, round(len / 3), 60) seconds for one pass.
int marqueeSeconds(int length);

/// Burn-in protection: the clock zone shifts by up to +-8 design px, a function of the minute (x: period 300 s, y: period 420 s), so the
/// same pixels do not carry the same ink all day. Pure in the instant.
inline constexpr int kDriftAmplitude = 8;
QPoint burnInDrift(common::UtcMs utc);

/// True while the wall still shows the factory location. Provenance, not a name: a location the operator chose or imported has a
/// locationSource (config), a factory location has none, and only then do the coordinates decide (a legacy config without a source but
/// with its own coordinates is a real location). The old test compared the name with one Arabic spelling and so warned every real mosque of that place forever.
bool isDefaultLocation(const config::Config& config);

}  // namespace mithnah::wall
