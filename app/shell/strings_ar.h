// UI strings of the shell, in ONE table (CONVENTIONS section 7). Arabic only; numbers are Arabic-Indic (text::toArabicIndic), the support
// code is the one Latin-digit item (errors/catalogue.h). Wording follows the old app (spec-renderer-1: kiosk unlock, FloatingMenu, ErrorToast).
// `all()` lists every string (with sample numbers) so a test can prove the UI font has a glyph for each.
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::shell::strings {

QString menuTrigger();               // القائمة
QString menuHint();
QString menuSettings();
QString menuLibrary();
QString menuFavourites();
QString menuTracker();
QString menuPairing();
QString menuHelp();
QString menuKeyOpen();               // F2: the menu
QString menuKeyPrev();
QString menuKeyNext();
QString menuKeyChoose();
QString menuQuit();

QString quitConfirmTitle();          // إغلاق التطبيق
QString quitConfirmText();           // هل تريد إيقاف التطبيق؟
QString quitConfirmYes();            // نعم، إيقاف
QString quitPinTitle();              // قفل التطبيق
QString quitPinText();               // أدخل رمز PIN لإيقاف التطبيق
QString quitPinHint();               // ٤ إلى ٨ أرقام
QString quitPinStop();               // إيقاف
QString pinHelp();                   // نسيت الرقم السري؟ (the button of every PIN prompt and the title of its card; UX-D10)
QString cancel();                    // إلغاء
QString tryAgain();
QString wrongPinAttemptsLeft(int attemptsLeft);
QString lockedForMinutes(int minutes);
QString pinCheckAgain();            // لم يكتمل التحقق، أدخل الرمز مرة أخرى (the check was overtaken: nothing counted)
QString pinCheckBusy();             // هناك تحقق آخر جارٍ، انتظر لحظة
QString pinChecking();               // جارٍ التحقق من الرمز (shown while the PIN is being checked)
QString backspaceLabel();
QString supportCodeLabel();          // رمز الدعم
QString supportContactLine(const QString& contact);   // للمساعدة اتصل بالدعم: <contact> (D3; glossary G04, G45)
QString supportContactAskInstaller(); // اتصل بمن ثبّت الجهاز. (ruling 559; the toast's none-case, ruling 631)
QString toastDismiss();
QString placeholderTitle();
QString worshippersScreen();          // شاشة المصلين (ruling 902: over what the operator's window says of it)
// the one button of the projector (shell/projector.h)
QString projectorSetUp();
QString projectorSwap();
QString projectorWorking();
QString projectorDone();       // the laptop's own panel is known: true wherever it is shown
QString projectorDoneLook();   // two outside screens: which is the worshippers' is Windows' guess
QString projectorSwapped();
QString projectorMissing();
QString projectorFailed();
QString projectorByHand();

QStringList all();

}  // namespace mithnah::shell::strings
