#include "integration/strings_ar.h"

#include "text/arabic_digits.h"

namespace mithnah::integration::strings {

QString importedTitle() { return QStringLiteral("نُقلت إعداداتك من النسخة السابقة"); }
QString importedHintAllFine() { return QStringLiteral("يمكنك مراجعتها من الإعدادات."); }
QString evictedTitle(const QString& deviceName) { return QStringLiteral("أُلغي اقتران الجوال «%1»").arg(deviceName); }
QString evictedHint() { return QStringLiteral("بلغ عدد الجوالات المقترنة حدّه، فحلّ الجوال الجديد محلّ الأقل استخدامًا. يمكن إقرانه من جديد."); }

QString usbYes() { return QStringLiteral("نعم"); }
QString usbNo() { return QStringLiteral("لا"); }
QString usbArrowThen(const QString& arrow, const QString& key) { return QStringLiteral("%1 ثم %2").arg(arrow, key); }
QString usbClosesBy(int minutes) {
    QString span;
    if (minutes == 1) span = QStringLiteral("دقيقة واحدة");
    else if (minutes == 2) span = QStringLiteral("دقيقتين");
    else if (minutes >= 3 && minutes <= 10) span = QStringLiteral("%1 دقائق").arg(text::arabicIndicNumber(minutes));
    else span = QStringLiteral("%1 دقيقة").arg(text::arabicIndicNumber(minutes));
    return QStringLiteral("إن لم يُضغط أي زر ولم تتحرك الفأرة خلال %1، يُغلق هذا السؤال وحده ويكون الجواب «لا». ويُسأل من جديد عند إعادة تركيب الفلاش أو عند التشغيل التالي.").arg(span);
}
QString usbUpdateTitle(const QString& version) { return QStringLiteral("على الفلاش تحديث جديد: الإصدار %1").arg(version); }
QString usbUpdateBody(bool insidePrayerWindow, update::ClockHold clock, bool installsHere) {
    if (!installsHere)   // ruling 855 Q8: the promise clause only; the rest of the body stands
        return QStringLiteral("يُجهَّز التحديث الآن، ولا يُثبَّت حتى يُفتح التطبيق من اختصاره.") +
               (insidePrayerWindow ? QStringLiteral(" تبقى الشاشة تعمل كالمعتاد إلى ذلك الحين، ثم تتوقف نحو دقيقة أثناء التثبيت.") : QStringLiteral(" تعود الشاشة بعد دقيقة تقريباً."));
    if (clock == update::ClockHold::Unset)
        return QStringLiteral("وقت الجهاز غير مضبوط، فلا يعرف التطبيق وقت الصلاة. إن كانت الصلاة قريبة فاضغط «لا». وإن ضغطت «نعم» يُثبَّت التحديث الآن، وتتوقف الشاشة نحو دقيقة.");
    if (clock == update::ClockHold::LostAtRestart) return usbUpdateBody(insidePrayerWindow) + QStringLiteral(" بعد التثبيت اضبط الوقت من جديد.");
    // ruling 434: what happens and when, true from 10 minutes before the adhan to 30 after it
    if (insidePrayerWindow) return QStringLiteral("يُجهَّز التحديث الآن، ويُثبَّت بعد الصلاة. تبقى الشاشة تعمل كالمعتاد إلى ذلك الحين، ثم تتوقف نحو دقيقة أثناء التثبيت.");
    return QStringLiteral("يُجهَّز التحديث الآن، ثم يُثبَّت في وقت هادئ بعيدًا عن أوقات الصلاة. تعود الشاشة بعد دقيقة تقريبًا.");   // the operator guide quotes it
}
QString usbResetTitle() { return QStringLiteral("إزالة الرقم السري"); }
QString usbResetBody(bool storeUsable) {
    if (storeUsable) return QStringLiteral("على الفلاش طلب إزالة الرقم السري. إن اخترت «نعم» يُزال الرقم السري، وتبقى الإعدادات والجوالات المقترنة.");
    return QStringLiteral("على الفلاش طلب إزالة الرقم السري، وتعذّرت قراءة ملف الأمان. إن اخترت «نعم» يُزال الرقم السري وإقران كل الجوالات، وتبقى الإعدادات.");
}
QString resetDoneTitle() { return QStringLiteral("أُزيل الرقم السري"); }
QString resetDoneHint(bool phonesKept) {
    if (phonesKept) return QStringLiteral("أخرج الفلاش. لتعيين رقم جديد افتح «الإعدادات» ثم «متقدّم» ثم «تعيين الرقم السري».");
    return QStringLiteral("أخرج الفلاش. عيّن رقماً جديداً من «الإعدادات» ثم «متقدّم»، وأقرن الجوالات من جديد.");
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
    return {importedTitle(), importedHintAllFine(), evictedTitle(QString()), evictedHint(), usbYes(), usbNo(), usbArrowThen(QStringLiteral("السهم الأيمن"), QStringLiteral("زر الإدخال")), usbClosesBy(5), usbUpdateTitle(QStringLiteral("1.2.3")), usbUpdateBody(false),
            usbUpdateBody(true), usbUpdateBody(false, update::ClockHold::Unset), usbUpdateBody(true, update::ClockHold::LostAtRestart), usbStagedHint(UsbStaged::AtOnce), usbStagedHint(UsbStaged::ClockLost), usbStagedHint(UsbStaged::TimeNotKept),
            usbResetTitle(), usbResetBody(true), usbResetBody(false), resetDoneTitle(), resetDoneHint(true), resetDoneHint(false), usbStagedTitle(), usbStagedHint(), phoneLocationName(), phoneLocationSaved(),
            usbUpdateBody(false, update::ClockHold::None, false), usbUpdateBody(true, update::ClockHold::None, false), usbStagedHint(UsbStaged::NotHere)};
}

}  // namespace mithnah::integration::strings
