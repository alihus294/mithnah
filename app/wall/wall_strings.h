// UI strings of the wall (work order 4-2), in ONE table (CONVENTIONS section 7). Arabic only; numbers are Arabic-Indic. Wording follows
// the old dashboard (spec-renderer-1: Dashboard, EventStrip, format.js). `all()` lists every string (with sample numbers) so a test can
// prove the bundled UI font has a glyph for each (no emoji: the old "pin" in the default-location warning is drawn, not typed).
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::wall::strings {

QString prayerName(const QString& key);   // fajr sunrise dhuhr asr maghrib isha midnight (midnight is shown as الليل, as the old app)
QString nextPrayerLabel();                // الصلاة القادمة
QString countdownPrefix();                // بعد
QString andWord();                        // و
QString amSuffix();                       // ص
QString pmSuffix();                       // م
QString hijriYearSuffix();                // هـ
QString nightOf();                        // ليلة (before the Hijri date from maghrib until midnight: the new Islamic day has begun)
QString noTime();                         // shown where a time is unknown

QString eventKindShahadah();              // شهادة
QString eventKindWiladah();               // ولادة
QString eventKindEid();                   // عيد
QString eventKindOther();                 // مناسبة
QString upcomingEventLabel();             // المناسبة القادمة

QString timeInDoubt();                    // the warning row: the time may be wrong, or it is another zone's
QString placeInDoubt();                   // the warning row: the default place, or settings of an older backup
QString restoreIncomplete();              // the warning row: a backup restore was cut off, run it again
QString noTimeData();                     // the warning row: the zone data did not load (nothing in the settings can fix it; ruling 105)
QString clockUnsetSentence();             // in the place of the prayer times while the clock is not set
QString timeUnconfirmed();                // in the place of the countdown while the time is not confirmed
QString prayersUnavailable();             // no prayer times at this latitude
QString prayersNoData();                  // the zone / region data could not be read
QString salawat();
QString dismissAnnouncement();            // إخفاء الإعلان (accessible name; the button itself is a drawn cross)
QString weekdayName(int weekdaySunday0);
QString gregorianMonthName(int month);

QStringList all();

}  // namespace mithnah::wall::strings
