#include "wall/wall_strings.h"

#include "text/arabic_digits.h"

namespace mithnah::wall::strings {

QString prayerName(const QString& key) {
    if (key == QLatin1String("fajr")) return QStringLiteral("الفجر");
    if (key == QLatin1String("sunrise")) return QStringLiteral("الشروق");
    if (key == QLatin1String("dhuhr")) return QStringLiteral("الظهر");
    if (key == QLatin1String("asr")) return QStringLiteral("العصر");
    if (key == QLatin1String("maghrib")) return QStringLiteral("المغرب");
    if (key == QLatin1String("isha")) return QStringLiteral("العشاء");
    if (key == QLatin1String("midnight")) return QStringLiteral("الليل");
    return QString();
}

QString nextPrayerLabel() { return QStringLiteral("الصلاة القادمة"); }
QString countdownPrefix() { return QStringLiteral("بعد"); }
QString hoursWord() { return QStringLiteral("ساعة"); }
QString minutesWord() { return QStringLiteral("دقيقة"); }
QString secondsWord() { return QStringLiteral("ثانية"); }
QString andWord() { return QStringLiteral("و"); }
QString amSuffix() { return QStringLiteral("ص"); }
QString pmSuffix() { return QStringLiteral("م"); }
QString hijriYearSuffix() { return QStringLiteral("هـ"); }
QString nightOf() { return QStringLiteral("ليلة"); }
QString noTime() { return QStringLiteral("--:--"); }

QString eventKindShahadah() { return QStringLiteral("شهادة"); }
QString eventKindWiladah() { return QStringLiteral("ولادة"); }
QString eventKindEid() { return QStringLiteral("عيد"); }
QString eventKindOther() { return QStringLiteral("مناسبة"); }
QString upcomingEventLabel() { return QStringLiteral("المناسبة القادمة"); }
QString today() { return QStringLiteral("اليوم"); }
QString tomorrow() { return QStringLiteral("غداً"); }
QString afterDays(int days) { return QStringLiteral("بعد ") + text::arabicIndicNumber(days) + QStringLiteral(" يوم"); }

QString defaultLocationWarning() { return QStringLiteral("موقع افتراضي — لضبط موقع مسجدك افتح «القائمة» ثم «الإعدادات» أو اضغط F3"); }
QString timeTabName() { return QStringLiteral("الوقت"); }
QString restoreIncomplete() { return QStringLiteral("الاستعادة لم تكتمل. أعدها من الإعدادات (F3) وسيزول التنبيه بنجاحها"); }
QString restoreWarning() { return QStringLiteral("قد تكون إعدادات المسجد قديمة أو ناقصة. راجع المدينة وأوقات الصلاة — اضغط F3"); }
// UX-B6, ruling 817: the security file (the glossary's name) cannot be read. In every state in which the row shows, F3 opens the PIN prompt (a store that cannot be
// read keeps the gate shut, never open: PinGate::probe), and that prompt offers «نسيت الرقم السري؟» (strings_ar pinHelp), so the row names that button by its label.
QString securityFile() { return QStringLiteral("تعذّرت قراءة ملف الأمان. اضغط F3 ثم «نسيت الرقم السري؟»، أو اتصل بالدعم."); }
// The words of plan B as ruling 816 has them: no word here may need its vowel marks, the row has no room for them.
QString updateDone() { return QStringLiteral("تم تحديث التطبيق بنجاح. لا تحتاج إلى فعل شيء"); }
QString updateRolledBack() { return QStringLiteral("لم ينجح تحديث التطبيق، فرجع إلى الإصدار السابق وهو يعمل. لا تحتاج إلى فعل شيء"); }
QString timeZoneWarning() {
    return QStringLiteral("المنطقة الزمنية في ويندوز تختلف عن منطقة المسجد — راجعها من F3 ثم «") + timeTabName() + QStringLiteral("»");
}
QString clockDoubtWarning() {
    return QStringLiteral("لم يتأكد وقت الجهاز، وقد تكون أوقات الصلاة خاطئة — راجعه من F3 ثم «") + timeTabName() + QStringLiteral("»");
}
QString clockUnsetWarning() {
    return QStringLiteral("وقت الجهاز غير مضبوط — اضبطه من الجوال أو من F3 ثم «") + timeTabName() + QStringLiteral("»");
}
QString clockUnsetSentence() { return QStringLiteral("أوقات الصلاة تظهر بعد ضبط وقت الجهاز"); }
QString timeUnconfirmed() { return QStringLiteral("الوقت غير مؤكد"); }
QString noTimeSourceWarning() { return QStringLiteral("تعذّر تحميل بيانات الوقت — أعد تثبيت التطبيق أو اتصل بالدعم"); }
QString prayersUnavailable() { return QStringLiteral("أوقات الصلاة غير متاحة في هذا الموقع. غيّر الموقع من الإعدادات (F3)"); }
QString prayersNoData() { return QStringLiteral("تعذّر تحميل بيانات أوقات الصلاة. اتصل بالدعم"); }
QString salawat() { return QStringLiteral("اللّٰهُمَّ صَلِّ عَلَىٰ مُحَمَّدٍ وَآلِ مُحَمَّد"); }
QString dismissAnnouncement() { return QStringLiteral("إخفاء الإعلان"); }

QString weekdayName(int d) {
    static const char16_t* const names[] = {u"الأحد", u"الاثنين", u"الثلاثاء", u"الأربعاء", u"الخميس", u"الجمعة", u"السبت"};
    if (d < 0 || d > 6) return QString();
    return QString::fromUtf16(names[d]);
}

QString gregorianMonthName(int m) {
    static const char16_t* const names[] = {u"يناير", u"فبراير", u"مارس",   u"أبريل",  u"مايو",   u"يونيو",
                                            u"يوليو", u"أغسطس", u"سبتمبر", u"أكتوبر", u"نوفمبر", u"ديسمبر"};
    if (m < 1 || m > 12) return QString();
    return QString::fromUtf16(names[m - 1]);
}

QStringList all() {
    QStringList out;
    for (const char* k : {"fajr", "sunrise", "dhuhr", "asr", "maghrib", "isha", "midnight"}) out << prayerName(QLatin1String(k));
    out << nextPrayerLabel() << countdownPrefix() + QLatin1Char(' ') + hoursWord() + andWord() + minutesWord() + secondsWord()
        << amSuffix() + pmSuffix() + hijriYearSuffix() + nightOf() + noTime() << eventKindShahadah() << eventKindWiladah() << eventKindEid()
        << eventKindOther() << upcomingEventLabel() << today() << tomorrow() << afterDays(12) << defaultLocationWarning() << restoreWarning() << restoreIncomplete() << securityFile() << updateDone() << updateRolledBack()
        << timeZoneWarning() << clockDoubtWarning() << clockUnsetWarning() << clockUnsetSentence() << timeUnconfirmed() << noTimeSourceWarning() << prayersUnavailable() << prayersNoData() << salawat() << dismissAnnouncement();
    for (int d = 0; d < 7; ++d) out << weekdayName(d);
    for (int m = 1; m <= 12; ++m) out << gregorianMonthName(m);
    out << text::toArabicIndic(QStringLiteral("0123456789:"));
    return out;
}

}  // namespace mithnah::wall::strings
