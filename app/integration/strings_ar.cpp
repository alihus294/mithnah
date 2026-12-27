#include "integration/strings_ar.h"

#include "text/arabic_digits.h"

namespace mithnah::integration::strings {

QString evictedTitle(const QString& deviceName) { return QStringLiteral("أُلغي إقران الجوال «%1»").arg(deviceName); }
QString evictedHint() { return QStringLiteral("بلغ عدد الجوالات المقترنة حدّه، فحلّ الجوال الجديد محلّ الأقل استخداماً. يمكن إقرانه من جديد."); }

QString usbYes() { return QStringLiteral("نعم"); }
QString usbNo() { return QStringLiteral("لا"); }
QString usbArrowThen(const QString& arrow, const QString& key) { return QStringLiteral("%1 ثم %2").arg(arrow, key); }
QString usbClosesBy() { return QStringLiteral("إن لم تُجب يُغلق السؤال ولا يتغير شيء."); }   // the operator guide quotes it
QString usbUpdateTitle(const QString& version) { return QStringLiteral("هل تريد تثبيت الإصدار %1؟").arg(version); }
QString usbUpdateBody(update::ClockHold clock, bool installsHere) {
    if (!installsHere)   // ruling 855 Q8: the promise clause only; the rest of the body stands
        return QStringLiteral("يُجهَّز التحديث الآن، ولا يُثبَّت حتى يُفتح التطبيق من اختصاره. تتوقف الشاشة نحو دقيقة أثناء التثبيت.");
    if (clock == update::ClockHold::Unset)
        return QStringLiteral("وقت الجهاز غير مضبوط، فلا يعرف التطبيق وقت الصلاة. إن كانت الصلاة قريبة فاضغط «لا». وإن ضغطت «نعم» يُثبَّت التحديث الآن، وتتوقف الشاشة نحو دقيقة.");
    if (clock == update::ClockHold::LostAtRestart)
        return QStringLiteral("يُجهَّز التحديث الآن، ثم يُثبَّت في وقت هادئ بعيداً عن أوقات الصلاة. تتوقف الشاشة نحو دقيقة أثناء التثبيت. بعد التثبيت اضبط الوقت من جديد.");
    return QStringLiteral("يُثبَّت بعيداً عن أوقات الصلاة، وتتوقف الشاشة نحو دقيقة.");   // the operator guide quotes it
}
QString usbResetTitle() { return QStringLiteral("هل تريد إزالة الرقم السري؟"); }
QString usbResetBody(bool storeUsable) {
    if (storeUsable) return QStringLiteral("تبقى الإعدادات والجوالات المقترنة كما هي.");   // the operator guide quotes it
    return QStringLiteral("يُزال معه إقران كل الجوالات. تبقى الإعدادات كما هي.");
}
QString resetDoneTitle() { return QStringLiteral("أُزيل الرقم السري"); }
QString resetDoneHint(bool phonesKept) {
    if (phonesKept) return QStringLiteral("أخرج الفلاش. لتعيين رقم جديد افتح «الإعدادات» ثم «الجوالات والرقم السري» ثم «تعيين الرقم السري».");
    return QStringLiteral("أخرج الفلاش. عيّن رقماً جديداً من «الإعدادات» ثم «الجوالات والرقم السري»، وأقرن الجوالات من جديد.");
}
QString usbStagedTitle() { return QStringLiteral("جُهِّز التحديث"); }
QString usbStagedHint(UsbStaged then) {
    if (then == UsbStaged::NotHere) return QStringLiteral("لا يُثبَّت التحديث حتى يُفتح التطبيق من اختصاره. يمكن إخراج الفلاش الآن.");   // ruling 855 Q8
    if (then == UsbStaged::ClockLost) return QStringLiteral("وقت الجهاز غير مضبوط، فلن يُثبَّت التحديث وحده. افتح الإعدادات لتثبيته. يمكن إخراج الفلاش الآن.");
    if (then == UsbStaged::TimeNotKept) return QStringLiteral("الوقت المعروض الآن لا يبقى بعد إعادة التشغيل، فلن يُثبَّت التحديث وحده. افتح الإعدادات لتثبيته. يمكن إخراج الفلاش الآن.");
    if (then == UsbStaged::AtOnce) return QStringLiteral("تتوقف الشاشة خلال دقيقة للتثبيت. يمكن إخراج الفلاش الآن.");
    return QStringLiteral("سيُثبَّت في أول وقت هادئ. يمكن إخراج الفلاش الآن.");
}

QString phoneLocationName() { return QStringLiteral("موقع من الجوال"); }
QString phoneLocationSaved() { return QStringLiteral("حُفظ موقع المسجد"); }

QStringList all() {
    return {evictedTitle(QString()), evictedHint(), usbYes(), usbNo(), usbArrowThen(QStringLiteral("السهم الأيمن"), QStringLiteral("زر الإدخال")), usbClosesBy(), usbUpdateTitle(QStringLiteral("1.2.3")), usbUpdateBody(),
            usbUpdateBody(update::ClockHold::Unset), usbUpdateBody(update::ClockHold::LostAtRestart), usbStagedHint(UsbStaged::AtOnce), usbStagedHint(UsbStaged::ClockLost), usbStagedHint(UsbStaged::TimeNotKept),
            usbResetTitle(), usbResetBody(true), usbResetBody(false), resetDoneTitle(), resetDoneHint(true), resetDoneHint(false), usbStagedTitle(), usbStagedHint(), phoneLocationName(), phoneLocationSaved(),
            usbUpdateBody(update::ClockHold::None, false), usbStagedHint(UsbStaged::NotHere)};
}

}  // namespace mithnah::integration::strings
