#include "integration/strings_ar.h"

namespace mithnah::integration::strings {

QString importedTitle() { return QStringLiteral("نُقلت إعداداتك من النسخة السابقة"); }
QString importedHintAllFine() { return QStringLiteral("يمكنك مراجعتها من الإعدادات."); }
QString evictedTitle(const QString& deviceName) { return QStringLiteral("أُلغي اقتران الجوال «%1»").arg(deviceName); }
QString evictedHint() { return QStringLiteral("بلغ عدد الجوالات المقترنة حدّه، فحلّ الجوال الجديد محلّ الأقل استخدامًا. يمكن إقرانه من جديد."); }

QString usbKeys() { return QStringLiteral("اضغط Enter للموافقة، أو Esc للإلغاء"); }
QString usbUpdateTitle(const QString& version) { return QStringLiteral("على الفلاش تحديث جديد: الإصدار %1").arg(version); }
QString usbUpdateBody() { return QStringLiteral("يُجهَّز التحديث الآن، ثم يُثبَّت في وقت هادئ بعيدًا عن أوقات الصلاة. تعود الشاشة بعد دقيقة تقريبًا."); }
QString usbResetTitle() { return QStringLiteral("إعادة تعيين الرقم السري"); }
QString usbResetBody() { return QStringLiteral("على الفلاش ملف إعادة تعيين الرقم السري. سيُلغى الرقم السري وتبقى الجوالات المقترنة."); }
QString resetDoneTitle() { return QStringLiteral("أُلغي الرقم السري"); }
QString resetDoneHint() { return QStringLiteral("تُفتح الإعدادات الآن بلا رقم سري، ويمكن تعيين رقم سري جديد منها. أخرج الفلاش."); }
QString usbStagedTitle() { return QStringLiteral("جُهِّز التحديث"); }
QString usbStagedHint() { return QStringLiteral("سيُثبَّت في أول وقت هادئ. يمكن إخراج الفلاش الآن."); }

QString phoneLocationName() { return QStringLiteral("موقع من الجوال"); }
QString phoneLocationSaved() { return QStringLiteral("حُفظ موقع المسجد"); }

QStringList all() {
    return {importedTitle(), importedHintAllFine(), evictedTitle(QString()), evictedHint(), usbKeys(), usbUpdateTitle(QStringLiteral("1.2.3")), usbUpdateBody(),
            usbResetTitle(), usbResetBody(), resetDoneTitle(), resetDoneHint(), usbStagedTitle(), usbStagedHint(), phoneLocationName(), phoneLocationSaved()};
}

}  // namespace mithnah::integration::strings
