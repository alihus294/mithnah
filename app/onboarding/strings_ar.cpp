#include "onboarding/strings_ar.h"

#include "text/arabic_digits.h"

namespace mithnah::onboarding {

namespace {

struct Entry {
    Str id;
    const char* utf8;
};

// In enum order (the test checks stringIdAt(i) == i).
const Entry kTable[] = {
    {Str::Title, "مرحباً بك في مئذنة"},
    {Str::Subtitle, "اختر موقع المسجد ليحسب التطبيق أوقات الصلاة بدقة"},
    {Str::SettingsTitle, "اختيار موقع المسجد"},
    {Str::SettingsSubtitle, "ابحث عن المدينة أو أدخل الإحداثيات"},
    {Str::SearchLabel, "اسم المدينة"},
    {Str::SearchHint, "اكتب اسم المدينة هنا، بالعربية أو بالإنجليزية"},
    {Str::PresetsTitle, "مدن شائعة"},
    {Str::ResultsTitle, "نتائج البحث"},
    {Str::NoResults, "لا توجد مدينة بهذا الاسم. جرّب كتابة أخرى أو أدخل الإحداثيات يدوياً"},
    {Str::Loading, "جارٍ تحميل قائمة المدن…"},
    {Str::LoadFailed, "تعذّر تحميل قائمة المدن. يمكنك إدخال الإحداثيات يدوياً"},
    {Str::OfflineNote, "قائمة المدن داخل التطبيق: لا حاجة إلى الإنترنت"},
    {Str::CoordsButton, "إدخال الإحداثيات يدوياً"},
    {Str::Skip, "تخطّي واستخدام الموقع الافتراضي (%1)"},
    {Str::SkipTitle, "تخطّي اختيار الموقع؟"},
    {Str::SkipText, "سيعمل التطبيق بموقع %1 حتى تختار موقع المسجد. يمكنك تغييره في أي وقت من الإعدادات"},
    {Str::SkipYes, "نعم، تخطّي"},
    {Str::SkipNo, "لا، متابعة الاختيار"},
    {Str::CoordsTitle, "إدخال الإحداثيات"},
    {Str::CoordsHint, "اكتب خط العرض (بين ٩٠ وسالب ٩٠) وخط الطول (بين ١٨٠ وسالب ١٨٠)، أو الصق في خانة العرض موقعاً من خرائط الجوال"},
    {Str::Lat, "خط العرض"},
    {Str::Lng, "خط الطول"},
    {Str::Name, "اسم الموقع"},
    {Str::DefaultName, "موقع مخصص"},
    {Str::ErrLat, "خط العرض غير صحيح: اكتب رقماً بين ٩٠ وسالب ٩٠"},
    {Str::ErrLng, "خط الطول غير صحيح: اكتب رقماً بين ١٨٠ وسالب ١٨٠"},
    {Str::ErrName, "اسم الموقع أطول من المسموح"},
    {Str::Save, "حفظ"},
    {Str::Back, "رجوع"},
    {Str::Close, "إغلاق"},
    {Str::SaveFailed, "تعذّر حفظ الموقع. حاول مرة أخرى"},
    {Str::ChooseHint, "اختر بالأسهم ثم زر الإدخال (\u2066Enter\u2069)، أو انقر على المدينة"},
    {Str::KeyUp, "المدينة السابقة"},
    {Str::KeyDown, "المدينة التالية"},
    {Str::KeyChoose, "اختيار المدينة أو تنفيذ الزر"},
    {Str::KeySwitch, "التبديل بين الزرين"},
    {Str::RegionTitle, "هل المسجد في مدينة %1؟"},
    {Str::RegionText, "نعم تعني أن أوقات الصلاة تُحسب لهذا الموقع"},
    {Str::RegionYes, "نعم، في %1"},
    {Str::RegionNo, "لا، في مدينة أو قرية أخرى"},
    {Str::PlacesSubtitle, "اختر قريتك، أو اكتب أول حروف اسمها"},
    {Str::PlacesHint, "اكتب اسم القرية هنا"},
    {Str::OtherCities, "مدينة أخرى أو إحداثيات"},
    {Str::NoPlaceMatch, "لا توجد قرية بهذا الاسم. اضغط «مدينة أخرى» للبحث في كل المدن"},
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
    for (int i = 0; i < kEntries; ++i) {
        QString s = QString::fromUtf8(kTable[i].utf8);
        s.replace(QStringLiteral("%1"), mithnah::text::toArabicIndic(QStringLiteral("10")));
        s.replace(QStringLiteral("%2"), mithnah::text::toArabicIndic(QStringLiteral("20")));
        out << s;
    }
    return out;
}

}  // namespace mithnah::onboarding
