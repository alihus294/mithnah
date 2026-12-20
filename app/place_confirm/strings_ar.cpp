#include "place_confirm/strings_ar.h"

namespace mithnah::place_confirm {

namespace {

struct Entry {
    Str id;
    const char* utf8;
};

// In enum order (the test checks stringIdAt(i) == i).
const Entry kTable[] = {
    {Str::Title, "هل هذا موقع المسجد؟"},
    {Str::Coords, "الإحداثيات"},
    {Str::Yes, "نعم، احفظ"},
    {Str::No, "لا، رجوع"},
    {Str::NearLine, "قرب: %1، %2 كم"},
    {Str::TimesToday, "أوقات الصلاة اليوم"},
    {Str::ClockUnset, "أوقات الصلاة تظهر بعد ضبط ساعة الجهاز"},   // the wall's own sentence (wall::strings::clockUnsetSentence)
    {Str::Fajr, "الفجر"},
    {Str::Dhuhr, "الظهر"},
    {Str::Asr, "العصر"},
    {Str::Maghrib, "المغرب"},
    {Str::Isha, "العشاء"},
    {Str::Am, "ص"},
    {Str::Pm, "م"},
    {Str::KeySwitch, "التبديل بين الزرين"},
    {Str::KeyChoose, "تنفيذ الزر المحدد"},
};

}  // namespace

QString str(Str id) { return QString::fromUtf8(kTable[static_cast<int>(id)].utf8); }
int stringCount() { return static_cast<int>(sizeof(kTable) / sizeof(kTable[0])); }
Str stringIdAt(int index) { return kTable[index].id; }
QStringList allStrings() {
    QStringList all;
    for (const Entry& e : kTable) all << QString::fromUtf8(e.utf8);
    return all;
}

}  // namespace mithnah::place_confirm
