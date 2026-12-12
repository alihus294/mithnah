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
QString pages(int n);                  // ٣٤ صفحة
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
QString libraryUnavailable();          // تعذّر فتح مكتبة الأدعية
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
QString importDone(int added, int skipped, int rejected);
QString exportDone();
QString welcome();                     // the one-time hint line
QStringList all();

}  // namespace mithnah::library::strings
