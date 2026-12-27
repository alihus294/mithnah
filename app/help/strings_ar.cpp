#include "help/strings_ar.h"

#include "text/arabic_digits.h"

namespace mithnah::help {

namespace {

struct Entry {
    Str id;
    const char* utf8;
};

const Entry kTable[] = {
    {Str::Title, "المساعدة"},
    {Str::Subtitle, "هذه الأزرار تعمل الآن. اضغط زر الخروج (\u2066Esc\u2069) للإغلاق"},
    {Str::SectionGlobal, "في كل وقت"},
    {Str::SectionConfig, "إعدادات المسجد الحالية"},
    {Str::SectionHelp, "في هذه الشاشة"},
    {Str::SectionOthers, "شاشات أخرى"},
    {Str::CollapsedHint, "افتحها ثم اضغط F1"},
    {Str::CfgMosque, "اسم المسجد"},
    {Str::CfgImam, "اسم الإمام"},
    {Str::CfgMethod, "طريقة الحساب"},
    {Str::CfgPlace, "اسم الموقع"},
    {Str::CfgSource, "مصدر الموقع"},
    {Str::CfgAccuracy, "دقة الموقع"},
    {Str::CfgCalendar, "التقويم الهجري"},
    {Str::CfgHijri, "تصحيح الشهر الهجري الحالي"},
    {Str::CfgClock, "شكل الساعة"},
    {Str::CfgNone, "غير محدد"},
    {Str::Clock12, "١٢ ساعة (ص / م)"},
    {Str::Clock24, "٢٤ ساعة"},
    {Str::SrcGps, "تحديد الموقع تلقائياً"},
    {Str::SrcPhoneGps, "من موقع الجوال"},
    {Str::SrcManual, "إحداثيات مكتوبة"},
    {Str::SrcTimezone, "من المنطقة الزمنية"},
    {Str::SrcCity, "من قائمة المدن"},
    {Str::SrcPhone, "اختيار من الجوال"},
    {Str::SrcImport, "من إعدادات سابقة"},
    {Str::SrcUnknown, "افتراضي (لم يُختر بعد)"},
    {Str::AccExcellent, "ممتازة"},
    {Str::AccGood, "جيدة"},
    {Str::AccFair, "متوسطة"},
    {Str::AccWeak, "ضعيفة"},
    {Str::CalJafari, "الجعفري"},
    {Str::CalUmmAlQura, "أم القرى"},
    {Str::CalCivil, "المدني (الحسابي)"},
    {Str::HijriNone, "بدون تصحيح"},
    {Str::HijriLater, "اليوم الهجري أكثر بيوم"},
    {Str::HijriEarlier, "اليوم الهجري أقل بيوم"},
    {Str::SupportTitle, "للمساعدة اتصل بالدعم:"},
    {Str::SupportNone, "لم يُكتب رقم أو اسم للدعم بعد. اكتبه من «الإعدادات» ثم «النسخ والدعم»."},
    {Str::SupportAsk, "اتصل بمن ثبّت الجهاز."},
    {Str::KeyScroll, "تمرير سطراً سطراً"},
    {Str::KeyPage, "تمرير صفحة"},
    {Str::KeyEnds, "أول القائمة أو آخرها"},
    {Str::TitleSettings, "الإعدادات"},
    {Str::TitleLibrary, "المكتبة"},
    {Str::TitleFavourites, "المفضّلة"},
    {Str::TitleTracker, "متابعة الصلاة"},
    {Str::TitlePairing, "إقران الجوال"},
    {Str::TitleSlideshow, "عرض الأدعية"},
    {Str::TitleOnboarding, "الإعداد الأول"},
    {Str::TitleMenu, "القائمة"},
    {Str::TitleQuit, "إيقاف التطبيق"},
    {Str::TitlePicker, "اختيار الموقع"},
    {Str::TitleConfirm, "تأكيد"},
};

constexpr int kEntries = static_cast<int>(sizeof(kTable) / sizeof(kTable[0]));
static_assert(kEntries == static_cast<int>(Str::kCount), "every Str has exactly one table row");

}  // namespace

QString str(Str id) {
    const int i = static_cast<int>(id);
    if (i < 0 || i >= kEntries || kTable[i].id != id) return QString();
    return QString::fromUtf8(kTable[i].utf8);
}

int stringCount() { return kEntries; }
Str stringIdAt(int index) { return kTable[index].id; }

QStringList allStrings() {
    QStringList out;
    for (int i = 0; i < kEntries; ++i) out << QString::fromUtf8(kTable[i].utf8);
    return out;
}

}  // namespace mithnah::help
