#include "tracker/strings_ar.h"

#include "prayer/prayer_names.h"
#include "text/arabic_digits.h"

namespace mithnah::tracker::strings {

QString prayerName(Prayer p) {
    switch (p) {
        case Prayer::Fajr: return QString::fromUtf8(prayer::names::kFajr.ar);
        case Prayer::Dhuhr: return QString::fromUtf8(prayer::names::kDhuhr.ar);
        case Prayer::Jumuah: return QString::fromUtf8(prayer::names::kJumuah.ar);
        case Prayer::Asr: return QString::fromUtf8(prayer::names::kAsr.ar);
        case Prayer::Maghrib: return QString::fromUtf8(prayer::names::kMaghrib.ar);
        case Prayer::Isha: return QString::fromUtf8(prayer::names::kIsha.ar);
    }
    return QString();
}
QString rakahCount(int rakahs) {
    switch (rakahs) {
        case 2: return QStringLiteral("ركعتان");
        case 3: return QStringLiteral("ثلاث ركعات");
        default: return QStringLiteral("أربع ركعات");
    }
}
QString prayerTitle(const TrackerSnapshot& s) {
    return s.prayer ? QStringLiteral("صلاة ") + prayerName(*s.prayer) : rakahCount(s.rakahs);
}
QString presetLabel(Prayer p) { return prayerName(p) + QStringLiteral(" · ") + rakahCount(defaultRakahs(p)); }
QString ordinal(int rakah) {
    static const char* const k[4] = {"الركعة الأولى", "الركعة الثانية", "الركعة الثالثة", "الركعة الرابعة"};
    return QString::fromUtf8(k[rakah < 1 ? 0 : rakah > 4 ? 3 : rakah - 1]);
}
QString progress(int rakah, int rakahs) { return text::arabicIndicNumber(rakah) + QStringLiteral(" من ") + text::arabicIndicNumber(rakahs); }
QString modeTrack() { return QStringLiteral("تتبّع الركعات"); }
QString modeDisplay() { return QStringLiteral("عرض فقط"); }
QString imamLabel() { return QStringLiteral("الإمام:"); }
QString imamPlaceholder() { return QStringLiteral("— اختر الإمام —"); }
QString imamEmptyHint() { return QStringLiteral("أضف الأئمة من F3 (المسجد) لتظهر القائمة هنا"); }
QString imamLine(const QString& name) { return imamLabel() + QLatin1Char(' ') + name; }
QString prev() { return QStringLiteral("السابق"); }
QString next() { return QStringLiteral("التالي"); }
QString reset() { return QStringLiteral("إعادة"); }
QString resetArmed() { return QStringLiteral("اضغط مرة أخرى للإعادة"); }
QString close() { return QStringLiteral("إغلاق"); }
QString tasbihTitleFallback() { return QStringLiteral("تسبيح السيدة الزهراء عليها السلام"); }
QString times(int count) { return QStringLiteral("×") + text::arabicIndicNumber(count); }
QString tasbihPhraseFallback(int order) {
    static const char* const k[3] = {"الله أكبر", "الحمد لله", "سبحان الله"};
    return QString::fromUtf8(k[order < 1 ? 0 : order > 3 ? 2 : order - 1]);
}
QString tasbihProgress() { return QStringLiteral("ثم التسبيح"); }

QString helpTitle() { return QStringLiteral("متابعة الصلاة"); }
QString keyNext() { return QStringLiteral("الركعة التالية"); }
QString keyPrev() { return QStringLiteral("الركعة السابقة"); }
QString keyReset() { return QStringLiteral("العودة إلى الركعة الأولى"); }
QString keyLast() { return QStringLiteral("الانتقال إلى التسبيح"); }

QStringList all() {
    QStringList l;
    for (Prayer p : {Prayer::Fajr, Prayer::Dhuhr, Prayer::Jumuah, Prayer::Asr, Prayer::Maghrib, Prayer::Isha}) l << prayerName(p) << presetLabel(p) << QStringLiteral("صلاة ") + prayerName(p);
    for (int r = 1; r <= 4; ++r) l << ordinal(r) << progress(r, 4) << rakahCount(r);
    l << modeTrack() << modeDisplay() << imamLabel() << imamPlaceholder() << imamEmptyHint() << imamLine(QStringLiteral("الشيخ محمد"))
      << prev() << next() << reset() << resetArmed() << close() << tasbihTitleFallback() << times(34) << times(33) << tasbihProgress() << helpTitle() << keyNext() << keyPrev() << keyReset() << keyLast();
    for (int i = 1; i <= 3; ++i) l << tasbihPhraseFallback(i);
    return l;
}

}  // namespace mithnah::tracker::strings
