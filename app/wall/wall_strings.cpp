#include "wall/wall_strings.h"

#include "common/count_text.h"
#include "prayer/prayer_names.h"
#include "text/arabic_digits.h"

namespace mithnah::wall::strings {

QString prayerName(const QString& key) {
    namespace names = prayer::names;
    // the board's seven cells, by the one table; a cell takes the short form of a name that has one (the night, G11)
    for (const names::Name& n : {names::kFajr, names::kSunrise, names::kDhuhr, names::kAsr, names::kMaghrib, names::kIsha, names::kMidnight})
        if (key == QLatin1String(n.key)) return QString::fromUtf8(n.shortAr ? n.shortAr : n.ar);
    return QString();
}

QString nextPrayerLabel() { return QStringLiteral("الصلاة القادمة"); }
QString countdownPrefix() { return QStringLiteral("بعد"); }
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

// The one row of the wall (ruling 896): the half a worshipper needs is the same in all four, the other half sends the operator to the menu.
QString timeInDoubt() { return QStringLiteral("قد تكون أوقات الصلاة خاطئة. راجع وقت الجهاز من «القائمة»"); }
QString placeInDoubt() { return QStringLiteral("قد تكون أوقات الصلاة خاطئة. راجع الموقع من «القائمة»"); }
QString restoreIncomplete() { return QStringLiteral("قد تكون أوقات الصلاة خاطئة. أعد الاستعادة من «القائمة»"); }
QString noTimeData() { return QStringLiteral("قد تكون أوقات الصلاة خاطئة. اتصل بالدعم"); }
QString clockUnsetSentence() { return QStringLiteral("وقت الجهاز غير مضبوط. اضبطه من «القائمة» لتظهر أوقات الصلاة"); }
QString timeUnconfirmed() { return QStringLiteral("الوقت غير مؤكد"); }
QString prayersUnavailable() { return QStringLiteral("أوقات الصلاة غير متاحة في هذا الموقع. غيّر الموقع من «القائمة»"); }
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
    out << nextPrayerLabel() << countdownPrefix() + QLatin1Char(' ') + andWord()
        << amSuffix() + pmSuffix() + hijriYearSuffix() + nightOf() + noTime() << eventKindShahadah() << eventKindWiladah() << eventKindEid()
        << eventKindOther() << upcomingEventLabel() << common::dayCountText(0) << common::dayCountText(1) << common::dayCountText(2) << common::dayCountText(12) << timeInDoubt() << placeInDoubt() << restoreIncomplete() << noTimeData()
        << clockUnsetSentence() << timeUnconfirmed() << prayersUnavailable() << prayersNoData() << salawat() << dismissAnnouncement();
    for (int d = 0; d < 7; ++d) out << weekdayName(d);
    for (int m = 1; m <= 12; ++m) out << gregorianMonthName(m);
    for (const common::Unit u : {common::Unit::Hour, common::Unit::Minute, common::Unit::Second})   // the countdown's words, each form
        for (const int n : {1, 2, 3, 11}) out << common::countedUnit(u, n);
    out << text::toArabicIndic(QStringLiteral("0123456789:"));
    return out;
}

}  // namespace mithnah::wall::strings
