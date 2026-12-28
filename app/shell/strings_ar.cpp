#include "shell/strings_ar.h"
#include "common/count_text.h"   // (no blank line: the glossary lint's exemption of G31 is keyed on line 23 of this file)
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
QString menuKeyOpen() { return QStringLiteral("القائمة (إقران الجوال، إيقاف التطبيق وغيرهما)"); }
QString menuKeyPrev() { return QStringLiteral("الخيار السابق في القائمة"); }
QString menuKeyNext() { return QStringLiteral("الخيار التالي في القائمة"); }
QString menuKeyChoose() { return QStringLiteral("فتح الخيار المحدّد"); }
QString menuQuit() { return QStringLiteral("إيقاف التطبيق"); }

QString quitConfirmTitle() { return QStringLiteral("إيقاف التطبيق"); }
QString quitConfirmText() { return QStringLiteral("هل تريد إيقاف التطبيق؟"); }
QString quitConfirmYes() { return QStringLiteral("نعم، إيقاف"); }
QString quitPinTitle() { return QStringLiteral("قفل التطبيق"); }
QString quitPinText() { return QStringLiteral("أدخل الرقم السري لإيقاف التطبيق"); }
QString quitPinHint() { return QStringLiteral("٤ إلى ٨ أرقام"); }
QString quitPinStop() { return QStringLiteral("إيقاف التطبيق"); }
QString pinHelp() { return QStringLiteral("نسيت الرقم السري؟"); }
QString cancel() { return QStringLiteral("إلغاء"); }
QString tryAgain() { return QStringLiteral("حاول مرة أخرى"); }
QString wrongPinAttemptsLeft(int attemptsLeft) {
    return QStringLiteral("المحاولات المتبقية: ") + text::arabicIndicNumber(attemptsLeft);
}
QString lockedForMinutes(int minutes) {
    return QStringLiteral("انتظر ") + common::minutesText(minutes) + QStringLiteral(" ثم حاول مرة أخرى");   // G39, and the number agrees with its noun (row 6.8; G48's helper)
}
QString pinCheckAgain() { return QStringLiteral("لم يكتمل التحقق، أدخل الرقم السري مرة أخرى"); }
QString pinCheckBusy() { return QStringLiteral("هناك تحقق آخر جارٍ، انتظر لحظة"); }
QString pinChecking() { return QStringLiteral("جارٍ التحقق من الرقم السري، انتظر قليلاً"); }
QString backspaceLabel() { return QStringLiteral("مسح"); }
QString supportCodeLabel() { return QStringLiteral("رمز الدعم"); }
// D3: the toast says who to call. Glossary G04 (the party is «الدعم») and G45 (the singular address of the app). The contact is typed by the
// operator; text::contactText keeps its digits in the wall's script and a telephone number whole in the typed order (ruling 630: a right-to-left
// paragraph, the name first, then the number; a space or a hyphen between two groups of Arabic-Indic digits would otherwise swap them).
QString supportContactLine(const QString& contact) {
    return QStringLiteral("للمساعدة اتصل بالدعم: ") + text::contactText(contact);
}
// Ruling 559: with no contact written the toast says whom to call (the card's sentence, glossary G30: «الجهاز» on a screen; singular, G45).
// Ruling 631: it is the only sentence of the none-case; the old quieter one («لم يُكتب رقم ... اكتبه في الإعدادات») is gone from the toast.
QString supportContactAskInstaller() { return QStringLiteral("اتصل بمن ثبّت الجهاز."); }
QString toastDismiss() { return QStringLiteral("إخفاء"); }
QString placeholderTitle() { return QStringLiteral("مئذنة"); }
QString worshippersScreen() { return QStringLiteral("شاشة المصلين"); }
QString projectorSetUp() { return QStringLiteral("تجهيز شاشة المصلين"); }
QString projectorSwap() { return QStringLiteral("تبديل الشاشتين"); }
QString projectorWorking() { return QStringLiteral("جارٍ تجهيز شاشة المصلين… قد تومض الشاشة لحظات."); }
QString projectorDone() { return QStringLiteral("تم. المصلون يرون العرض وحده، والأزرار على شاشة الجهاز."); }
QString projectorDoneLook() { return QStringLiteral("تم تجهيز شاشة المصلين. إن ظهرت الأزرار أمامهم فافتح «القائمة» واضغط «تبديل الشاشتين»."); }
QString projectorSwapped() { return QStringLiteral("تم تبديل الشاشتين. إن ظهرت الأزرار أمام المصلين فاضغط «تبديل الشاشتين» مرة أخرى."); }
QString projectorMissing() { return QStringLiteral("لم يُعثر على شاشة ثانية. تأكّد من سلك شاشة العرض ومن تشغيلها، ثم اضغط مرة أخرى. وإن كانت تعمل فاضغط مفتاح ويندوز مع الحرف P واختر «توسيع»."); }
QString projectorFailed() { return QStringLiteral("تعذّر تجهيز شاشة المصلين تلقائياً. اختر «توسيع» من قائمة ويندوز التي ظهرت."); }
QString projectorByHand() { return QStringLiteral("تعذّر تجهيز شاشة المصلين تلقائياً. اضغط مفتاح ويندوز مع الحرف P ثم اختر «توسيع»."); }

QStringList all() {
    return {menuTrigger(), menuHint(), menuSettings(), menuLibrary(), menuFavourites(), menuTracker(), menuPairing(), menuHelp(),
            menuKeyOpen(), menuKeyPrev(), menuKeyNext(), menuKeyChoose(), menuQuit(), quitConfirmTitle(), quitConfirmText(), quitConfirmYes(), quitPinTitle(), quitPinText(), quitPinHint(),
            quitPinStop(), pinHelp(), cancel(), tryAgain(), wrongPinAttemptsLeft(3), lockedForMinutes(1), lockedForMinutes(2), lockedForMinutes(5), lockedForMinutes(15), pinCheckAgain(), pinCheckBusy(), pinChecking(), backspaceLabel(), supportCodeLabel(),
            supportContactLine(QStringLiteral("0123456789")), supportContactAskInstaller(), toastDismiss(), placeholderTitle(), worshippersScreen(), projectorSetUp(), projectorSwap(), projectorWorking(), projectorDone(), projectorDoneLook(), projectorSwapped(), projectorMissing(), projectorFailed(), projectorByHand(), text::toArabicIndic(QStringLiteral("0123456789"))};
}

}  // namespace mithnah::shell::strings
