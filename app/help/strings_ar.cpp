#include "help/strings_ar.h"

namespace mithnah::help {

namespace {

struct Entry {
    Str id;
    const char* utf8;
};

const Entry kTable[] = {
    {Str::Title, "المساعدة"},
    {Str::Heading, "ماذا تريد؟"},
    {Str::TaskAnnounce, "لكتابة إعلان: «القائمة» ثم «الإعدادات» ثم «نص الإعلان»"},
    {Str::TaskTime, "لتصحيح الوقت: «القائمة» ثم «الإعدادات» ثم «الوقت»"},
    {Str::TaskDua, "لعرض دعاء: «القائمة» ثم «مكتبة الأدعية»"},
    {Str::TaskTracker, "لمتابعة الصلاة: «القائمة» ثم «متابعة الصلاة»"},
    {Str::TaskPhone, "للتحكم من الجوال: «القائمة» ثم «إقران الجوال»"},
    {Str::KeysLine, "زر الخروج (\u2066Esc\u2069): إغلاق · F1: المساعدة"},
    {Str::Close, "إغلاق"},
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
