#include "pairing/strings_ar.h"

#include "text/arabic_digits.h"

namespace mithnah::pairing {

namespace {

struct Entry {
    Str id;
    const char* utf8;
};

const Entry kTable[] = {
    {Str::Title, "إقران جوال جديد"},
    {Str::GateTitle, "إقران الجوال"},
    {Str::GateText, "أدخلوا الرقم السري لفتح شاشة الإقران"},
    {Str::GateHint, "الإقران يبدأ من الجهاز نفسه، لذلك يلزم الرقم السري"},
    {Str::StepScan, "١. وصّلوا الجوال بنفس شبكة الواي فاي ثم امسحوا الرمز بكاميرا الجوال"},
    {Str::StepType, "٢. أو افتحوا العنوان في متصفح الجوال واكتبوا الرمز المكوّن من ستة أرقام"},
    {Str::ScanCaption, "امسحوا الرمز"},
    {Str::AddressLabel, "العنوان"},
    {Str::CodeLabel, "الرمز"},
    {Str::CodeNote, "الرمز والصورة صالحان دقيقتين فقط، ويتجددان تلقائياً. تُغلق هذه الشاشة بعد عشر دقائق"},
    {Str::AttemptsLeft, "المحاولات المتبقية: %1"},
    {Str::CodeLocked, "تم قفل الرمز مؤقتاً بعد محاولات خاطئة. سيظهر رمز جديد بعد قليل"},
    {Str::Paired, "تم إقران «%1». يمكنكم إقران جوال آخر بالرمز الجديد"},
    {Str::OfflineTitle, "لا توجد شبكة محلية"},
    {Str::OfflineText, "الجهاز غير متصل بشبكة واي فاي أو شبكة محلية. فعّلوا «نقطة اتصال الجوال» من إعدادات ويندوز، ثم صِلوا الجوال بها وارجعوا إلى هذه الشاشة"},
    {Str::OfflineFirewall, "قد يسأل ويندوز مرة واحدة عن السماح للتطبيق بالشبكة: اختاروا «السماح»"},
    {Str::HotspotButton, "فتح إعدادات نقطة الاتصال"},
    {Str::HotspotNote, "بعد تشغيل نقطة الاتصال ستظهر الصورة والرمز هنا تلقائياً"},
    {Str::StoppedTitle, "خدمة الجوال متوقفة"},
    {Str::StoppedText, "لم تبدأ خدمة التحكم من الجوال. أعيدوا تشغيل التطبيق، وإن استمرت المشكلة اتصلوا بجهة الدعم"},
    {Str::OpenFailed, "تعذّر بدء الإقران. حاولوا مرة أخرى"},
    {Str::Close, "إغلاق"},
    {Str::Retry, "إعادة المحاولة"},
    {Str::KeyHotspot, "الزر الظاهر في الشاشة (نقطة الاتصال، أو السماح لويندوز)"},
    {Str::QrTooLong, "تعذّر رسم الصورة. اكتبوا العنوان والرمز في الجوال"},
    {Str::FirewallBlocked, "إن لم تفتح الصفحة، اسمحوا لمئذنة في جدار حماية ويندوز"},
    {Str::FirewallMissingTitle, "الجوالات لا تستطيع الاتصال بعد"},
    {Str::FirewallMissingText, "لن تتمكن الجوالات من الاتصال حتى يسمح ويندوز بذلك. اضغطوا الزر ثم اختاروا «نعم» في النافذة التي يعرضها ويندوز"},
    {Str::FirewallMissingNote, "تظهر هذه النافذة من ويندوز نفسه، ولا يتغير شيء آخر في الجهاز"},
    {Str::FirewallButton, "السماح للجوالات بالاتصال"},
    {Str::FirewallAskingTitle, "بانتظار إذن ويندوز"},
    {Str::FirewallAskingText, "اختاروا «نعم» في نافذة ويندوز. إن لم تظهر فانظروا إلى شريط المهام. سيظهر الرمز هنا بعد الموافقة"},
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
        out << s;
    }
    return out;
}

}  // namespace mithnah::pairing
