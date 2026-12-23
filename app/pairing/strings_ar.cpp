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
    {Str::GateText, "أدخل الرقم السري لفتح شاشة الإقران"},
    {Str::GateHint, "الإقران يبدأ من الجهاز نفسه، لذلك يلزم الرقم السري"},
    {Str::StepScan, "١. وصّل الجوال بنفس الواي فاي ثم امسح الصورة المربعة بكاميرا الجوال"},
    {Str::StepType, "٢. أو افتح العنوان في متصفح الجوال واكتب الرمز المكوّن من ستة أرقام"},
    {Str::ScanCaption, "امسح الصورة المربعة"},
    {Str::AddressLabel, "العنوان"},
    {Str::CodeLabel, "الرمز"},
    {Str::CodeNote, "يتغير الرمز والصورة كل دقيقتين. تُغلق هذه الشاشة بعد عشر دقائق"},
    {Str::AttemptsLeft, "المحاولات المتبقية: %1"},
    {Str::CodeLocked, "تم قفل الرمز مؤقتاً بعد محاولات خاطئة. سيظهر رمز جديد بعد قليل"},
    {Str::Paired, "تم إقران «%1». يمكنك إقران جوال آخر بالرمز الجديد، أو اضغط «إغلاق» إن انتهيت"},
    {Str::OfflineTitle, "لا توجد شبكة محلية"},
    {Str::OfflineText, "الجهاز غير متصل بأي شبكة. صِله بالواي فاي أو بسلك الشبكة، ثم صِل الجوال بنفس الواي فاي."},
    {Str::OfflineHotspot, "أو فعّل «نقطة اتصال الجوال» من إعدادات ويندوز، ثم صِل الجوال بها وارجع إلى هذه الشاشة"},
    {Str::OfflineFirewall, "قد يسأل ويندوز مرة واحدة عن السماح للتطبيق بالشبكة: اختر «السماح»"},
    {Str::HotspotButton, "فتح إعدادات نقطة الاتصال"},
    {Str::HotspotNote, "بعد تشغيل نقطة الاتصال ستظهر الصورة والرمز هنا تلقائياً"},
    {Str::StoppedTitle, "خدمة الجوال متوقفة"},
    {Str::StoppedText, "لم تبدأ خدمة التحكم من الجوال. أعد تشغيل التطبيق، وإن استمرت المشكلة فاتصل بالدعم"},
    {Str::OpenFailed, "تعذّر بدء الإقران. حاول مرة أخرى"},
    {Str::Close, "إغلاق"},
    {Str::KeyHotspot, "الزر الظاهر في الشاشة (نقطة الاتصال، أو السماح لويندوز)"},
    {Str::QrTooLong, "تعذّر رسم الصورة. اكتب العنوان والرمز في الجوال"},
    {Str::FirewallBlocked, "إن لم تفتح الصفحة، اسمح لمئذنة في جدار حماية ويندوز"},
    {Str::FirewallMissingTitle, "الجوالات لا تستطيع الاتصال بعد"},
    {Str::FirewallMissingText, "لن تتمكن الجوالات من الاتصال حتى يسمح ويندوز بذلك. اضغط الزر ثم اختر «نعم» في النافذة التي يعرضها ويندوز"},
    {Str::FirewallMissingNote, "تظهر هذه النافذة من ويندوز نفسه، ولا يتغير شيء آخر في الجهاز"},
    {Str::FirewallButton, "السماح للجوالات بالاتصال"},
    {Str::FirewallAskingTitle, "بانتظار إذن ويندوز"},
    {Str::FirewallAskingText, "اختر «نعم» في نافذة ويندوز. إن لم تظهر فانظر إلى شريط المهام. سيظهر الرمز هنا بعد الموافقة"},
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
