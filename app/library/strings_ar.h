// UI strings of the library screens, in one table (CONVENTIONS 7). Wording follows the old DuaPicker; numbers are Arabic-Indic. Icons (star,
// pencil, bin, plus) are drawn with QPainter, not typed: the UI font has none of those glyphs and fonts are not merged.
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::library::strings {

QString title();                       // مكتبة الأدعية
QString favouritesTitle();             // الأدعية المفضّلة
QString tabName(int tab);              // الأدعية / الزيارات / التعقيبات
QString searchPlaceholder();           // ابحث بالعنوان
QString sectionFavourites();           // المفضّلة
QString sectionRecents();              // الأخيرة
QString sectionAll();                  // كل العناصر
QString sectionOwn();                  // ما أضفته أنت
QString pages(int n);                  // صفحة واحدة، صفحتان، ٥ صفحات، ٣٤ صفحة (decision 7)
QString close();
QString importLabel();                 // استيراد
QString exportLabel();                 // تصدير
QString addLabel(int tab);             // إضافة دعاء / زيارة / تعقيب
QString editLabel();                   // تعديل
QString deleteLabel();                 // حذف
QString favouriteLabel(bool on);       // إضافة إلى المفضّلة / إزالة من المفضّلة
QString todayTitle();                  // دعاء اليوم
QString openLabel();                   // فتح
QString noResults();                   // لا توجد نتائج
QString noFavourites();
QString libraryUnavailable();          // تعذّر فتح مكتبة الأدعية. أعيدوا تشغيل التطبيق ثم افتحوها
QString deleteConfirmTitle();          // حذف نهائي
QString deleteConfirmText(const QString& title);
QString deleteConfirmYes();            // نعم، احذف
QString cancel();
QString editorTitleNew(int tab);
QString editorTitleEdit(int tab);
QString fieldTitle();                  // العنوان
QString fieldSource();                 // المصدر (اختياري)
QString fieldBody();                   // النص
QString save();
QString bodyCounter(int used, int max);// ١٢٣ / ٢٠٬٠٠٠
QString discardTitle();                // تجاهل النص؟
QString discardText();
QString discardYes();                  // نعم، تجاهله
QString editorBadCharTitle();           // the editor's own words (UX-D1): the text holds a character that cannot be saved
QString editorBadCharHint();
QString editorGoneTitle();              // the item being edited is no longer in the library
QString editorGoneHint();
QString notSavedYet();                 // لم يُحفظ بعد (the editor holds typed text that is not saved; ruling 146)
QString importDone(int added, int skipped, int rejected);
QString exportDone();
// the key table (help screen and the live key map; one source for both)
QString keyUp();          // السابق في القائمة
QString keyDown();
QString keyPageUp();
QString keyPageDown();
QString keyFirst();
QString keyLast();
QString keyOpen();
QString keyTabNext();
QString keyTabPrev();
QString keyFavourite();
QString keyNew();
QString keyEdit();
QString keyDelete();
QString keySearch();
QStringList all();

}  // namespace mithnah::library::strings
