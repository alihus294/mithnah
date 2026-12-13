#include "shell/strings_ar.h"

#include "text/arabic_digits.h"

namespace mithnah::shell::strings {

QString menuTrigger() { return QStringLiteral("القائمة"); }
QString menuHint() { return QStringLiteral("لا حاجة لحفظ الاختصارات — هذه القائمة متاحة دائماً في زاوية الشاشة"); }
QString menuSettings() { return QStringLiteral("الإعدادات"); }
QString menuLibrary() { return QStringLiteral("مكتبة الأدعية"); }
QString menuFavourites() { return QStringLiteral("الأدعية المفضّلة"); }
QString menuTracker() { return QStringLiteral("متابعة الصلاة"); }
QString menuPairing() { return QStringLiteral("إقران الجوال"); }
QString menuHelp() { return QStringLiteral("المساعدة"); }
QString menuQuit() { return QStringLiteral("إغلاق التطبيق"); }

QString quitConfirmTitle() { return QStringLiteral("إغلاق التطبيق"); }
QString quitConfirmText() { return QStringLiteral("هل تريد إيقاف التطبيق؟"); }
QString quitConfirmYes() { return QStringLiteral("نعم، إيقاف"); }
QString quitPinTitle() { return QStringLiteral("قفل التطبيق"); }
QString quitPinText() { return QStringLiteral("أدخل الرقم السري لإيقاف التطبيق"); }
QString quitPinHint() { return QStringLiteral("٤ إلى ٨ أرقام"); }
QString quitPinStop() { return QStringLiteral("إيقاف"); }
QString cancel() { return QStringLiteral("إلغاء"); }
QString tryAgain() { return QStringLiteral("حاول مرة أخرى"); }
QString wrongPinAttemptsLeft(int attemptsLeft) {
    return QStringLiteral("المحاولات المتبقية: ") + text::arabicIndicNumber(attemptsLeft);
}
QString lockedForMinutes(int minutes) {
    return QStringLiteral("انتظر ") + text::arabicIndicNumber(minutes) + QStringLiteral(" دقيقة ثم حاول من جديد");
}
QString pinCheckAgain() { return QStringLiteral("لم يكتمل التحقق، أدخل الرمز مرة أخرى"); }
QString pinCheckBusy() { return QStringLiteral("هناك تحقق آخر جارٍ، انتظر لحظة"); }
QString pinChecking() { return QStringLiteral("جارٍ التحقق من الرمز، انتظر قليلاً"); }
QString backspaceLabel() { return QStringLiteral("مسح"); }
QString supportCodeLabel() { return QStringLiteral("رمز الدعم"); }
QString toastDismiss() { return QStringLiteral("إخفاء"); }
QString placeholderTitle() { return QStringLiteral("مئذنة"); }

QStringList all() {
    return {menuTrigger(), menuHint(), menuSettings(), menuLibrary(), menuFavourites(), menuTracker(), menuPairing(), menuHelp(),
            menuQuit(), quitConfirmTitle(), quitConfirmText(), quitConfirmYes(), quitPinTitle(), quitPinText(), quitPinHint(),
            quitPinStop(), cancel(), tryAgain(), wrongPinAttemptsLeft(3), lockedForMinutes(15), pinCheckAgain(), pinCheckBusy(), pinChecking(), backspaceLabel(), supportCodeLabel(),
            toastDismiss(), placeholderTitle(), text::toArabicIndic(QStringLiteral("0123456789"))};
}

}  // namespace mithnah::shell::strings
