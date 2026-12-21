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
QString hoursWord();                      // ساعة
QString minutesWord();                    // دقيقة
QString secondsWord();                    // ثانية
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
QString today();                          // اليوم
QString tomorrow();                       // غداً
QString afterDays(int days);              // بعد N يوم

QString defaultLocationWarning();         // موقع افتراضي — لضبط موقع مسجدك افتح «القائمة» ثم «الإعدادات» أو اضغط F3 (UX-A13, ruling 858 point 1: the route for a mouse, and the key)
QString timeTabName();                   // the name of the settings tab where the clock is confirmed (F3, then this tab; ruling 85)
QString restoreIncomplete();             // a backup restore was cut off: open the settings and run it again (same wording as settings::restoreIncompleteNotice())
QString restoreWarning();                // the settings are an older backup or the defaults: check the city and the prayer times
QString securityFile();                  // UX-B6 (ruling 817): the security file cannot be read; F3 then «نسيت الرقم السري؟» leads to the help, or the support
QString updateDone();                    // D8: the app was updated; nothing to do. No version number: settings say which
QString updateRolledBack();              // D8: the new version did not work and the old one runs again; nothing to do
QString timeZoneWarning();                // Windows' zone is not the mosque's: says F3, then the time tab (ruling 625; it does not say the prayer times are wrong)
QString noTimeSourceWarning();            // the zone data did not load: reinstall or call support (nothing in the settings can fix it; ruling 105)
QString clockDoubtWarning();              // nobody confirmed the time, and it may be wrong: says F3, then the time tab. Never "the date is old" (UX-D26)
QString clockUnsetWarning();              // the PC's date is older than this program: set it from the phone, or F3, then the time tab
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
