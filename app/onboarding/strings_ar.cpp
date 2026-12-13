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
    {Str::Title, "مرحباً بكم في مئذنة"},
    {Str::Subtitle, "اختاروا موقع المسجد ليحسب التطبيق أوقات الصلاة بدقة"},
    {Str::SettingsTitle, "اختيار موقع المسجد"},
    {Str::SettingsSubtitle, "ابحثوا عن المدينة أو أدخلوا الإحداثيات"},
    {Str::SearchLabel, "اسم المدينة"},
    {Str::SearchHint, "اكتبوا اسم المدينة هنا، بالعربية أو بالإنجليزية"},
    {Str::PresetsTitle, "مدن شائعة"},
    {Str::ResultsTitle, "نتائج البحث"},
    {Str::NoResults, "لا توجد مدينة بهذا الاسم. جرّبوا كتابة أخرى أو أدخلوا الإحداثيات يدوياً"},
    {Str::Loading, "جارٍ تحميل قائمة المدن…"},
    {Str::LoadFailed, "تعذّر تحميل قائمة المدن. يمكنكم إدخال الإحداثيات يدوياً"},
    {Str::OfflineNote, "قائمة المدن داخل التطبيق: لا حاجة إلى الإنترنت"},
    {Str::CoordsButton, "إدخال الإحداثيات يدوياً"},
    {Str::Skip, "تخطّي واستخدام الموقع الافتراضي (%1)"},
    {Str::SkipTitle, "تخطّي اختيار الموقع؟"},
    {Str::SkipText, "سيعمل التطبيق بموقع %1 حتى تختاروا موقع المسجد. يمكنكم تغييره في أي وقت من الإعدادات"},
    {Str::SkipYes, "نعم، تخطّي"},
    {Str::SkipNo, "لا، متابعة الاختيار"},
    {Str::ConfirmTitle, "هل هذا موقع المسجد؟"},
    {Str::ConfirmCoords, "الإحداثيات"},
    {Str::ConfirmZone, "التوقيت"},
    {Str::ConfirmCountry, "الدولة"},
    {Str::ConfirmYes, "نعم، احفظ"},
    {Str::ConfirmNo, "لا، رجوع"},
    {Str::CoordsTitle, "إدخال الإحداثيات"},
    {Str::CoordsHint, "العرض بين ٩٠ وسالب ٩٠، والطول بين ١٨٠ وسالب ١٨٠، أو الصقوا في خانة العرض موقعاً من خرائط الجوال"},
    {Str::Lat, "خط العرض"},
    {Str::Lng, "خط الطول"},
    {Str::Name, "اسم الموقع"},
    {Str::DefaultName, "موقع مخصص"},
    {Str::ErrLat, "خط العرض غير صحيح: اكتبوا رقماً بين ٩٠ وسالب ٩٠"},
    {Str::ErrLng, "خط الطول غير صحيح: اكتبوا رقماً بين ١٨٠ وسالب ١٨٠"},
    {Str::ErrName, "اسم الموقع أطول من المسموح"},
    {Str::Save, "حفظ"},
    {Str::Back, "رجوع"},
    {Str::Close, "إغلاق"},
    {Str::SaveFailed, "تعذّر حفظ الموقع"},
    {Str::ChooseHint, "اختاروا بالأسهم ثم زر الإدخال (\u2066Enter\u2069)، أو انقروا على المدينة"},
    {Str::KeyUp, "المدينة السابقة"},
    {Str::KeyDown, "المدينة التالية"},
    {Str::KeyChoose, "اختيار المدينة أو تنفيذ الزر"},
    {Str::KeySwitch, "التبديل بين الزرين"},
    {Str::RegionTitle, "هل المسجد في %1؟"},
    {Str::RegionText, "نعم تعني أن أوقات الصلاة تُحسب لهذا المكان"},
    {Str::RegionYes, "نعم، المسجد هنا"},
    {Str::RegionNo, "لا، اختيار مكان آخر"},
    {Str::PlacesSubtitle, "اختاروا قريتكم، أو اكتبوا أول حروف اسمها"},
    {Str::PlacesHint, "اكتبوا اسم القرية هنا"},
    {Str::OtherCities, "مدينة أخرى أو إحداثيات"},
    {Str::NoPlaceMatch, "لا توجد قرية بهذا الاسم. اضغطوا «مدينة أخرى» للبحث في كل المدن"},
    {Str::NearLine, "قرب: %1، %2 كم"},
    {Str::TimesToday, "أوقات الصلاة اليوم"},
    {Str::Fajr, "الفجر"},
    {Str::Dhuhr, "الظهر"},
    {Str::Asr, "العصر"},
    {Str::Maghrib, "المغرب"},
    {Str::Isha, "العشاء"},
    {Str::Am, "ص"},
    {Str::Pm, "م"},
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
