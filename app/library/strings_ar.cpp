#include "library/strings_ar.h"

#include "content/custom_store.h"
#include "text/arabic_digits.h"

namespace mithnah::library::strings {

namespace {
const char* const kTabs[3] = {"الأدعية", "الزيارات", "التعقيبات"};
}

QString title() { return QStringLiteral("مكتبة الأدعية"); }
QString favouritesTitle() { return QStringLiteral("الأدعية المفضّلة"); }
QString tabName(int tab) { return QString::fromUtf8(kTabs[tab < 0 ? 0 : tab > 2 ? 2 : tab]); }
QString searchPlaceholder() { return QStringLiteral("ابحث بالعنوان"); }
QString sectionFavourites() { return QStringLiteral("المفضّلة"); }
QString sectionRecents() { return QStringLiteral("الأخيرة"); }
QString sectionAll() { return QStringLiteral("كل العناصر"); }
QString sectionOwn() { return QStringLiteral("ما أضفته أنت"); }
QString pages(int n) { return text::arabicIndicNumber(n) + QStringLiteral(" صفحة"); }
QString close() { return QStringLiteral("إغلاق"); }
QString importLabel() { return QStringLiteral("استيراد"); }
QString exportLabel() { return QStringLiteral("تصدير"); }
QString addLabel(int tab) {
    static const char* const k[3] = {"إضافة دعاء", "إضافة زيارة", "إضافة تعقيب"};
    return QString::fromUtf8(k[tab < 0 ? 0 : tab > 2 ? 2 : tab]);
}
QString editLabel() { return QStringLiteral("تعديل"); }
QString deleteLabel() { return QStringLiteral("حذف"); }
QString favouriteLabel(bool on) { return on ? QStringLiteral("إزالة من المفضّلة") : QStringLiteral("إضافة إلى المفضّلة"); }
QString todayTitle() { return QStringLiteral("دعاء اليوم"); }
QString openLabel() { return QStringLiteral("فتح"); }
QString noResults() { return QStringLiteral("لا توجد نتائج"); }
QString noFavourites() { return QStringLiteral("لم تُضف شيئاً إلى المفضّلة بعد"); }
QString libraryUnavailable() { return QStringLiteral("تعذّر فتح مكتبة الأدعية"); }
QString deleteConfirmTitle() { return QStringLiteral("حذف نهائي"); }
QString deleteConfirmText(const QString& t) { return QStringLiteral("حذف «") + t + QStringLiteral("» نهائياً من هذا الجهاز؟"); }
QString deleteConfirmYes() { return QStringLiteral("نعم، احذف"); }
QString cancel() { return QStringLiteral("إلغاء"); }
QString editorTitleNew(int tab) { return addLabel(tab); }
QString editorTitleEdit(int tab) {
    static const char* const k[3] = {"تعديل الدعاء", "تعديل الزيارة", "تعديل التعقيب"};
    return QString::fromUtf8(k[tab < 0 ? 0 : tab > 2 ? 2 : tab]);
}
QString fieldTitle() { return QStringLiteral("العنوان"); }
QString fieldSource() { return QStringLiteral("المصدر (اختياري)"); }
QString fieldBody() { return QStringLiteral("النص"); }
QString save() { return QStringLiteral("حفظ"); }
QString bodyCounter(int used, int max) { return text::arabicIndicNumber(used) + QStringLiteral(" / ") + text::arabicIndicNumber(max); }
QString importDone(int added, int skipped, int rejected) {
    QString s = QStringLiteral("تمت إضافة ") + text::arabicIndicNumber(added);
    if (skipped > 0) s += QStringLiteral(" · موجود سابقاً ") + text::arabicIndicNumber(skipped);
    if (rejected > 0) s += QStringLiteral(" · مرفوض ") + text::arabicIndicNumber(rejected);
    return s;
}
QString exportDone() { return QStringLiteral("تم حفظ الملف"); }
QString welcome() { return QStringLiteral("اختر دعاءً ليظهر على الشاشة، واضغط النجمة لتحفظه في المفضّلة"); }

QStringList all() {
    QStringList l;
    for (int t = 0; t < 3; ++t) l << tabName(t) << addLabel(t) << editorTitleEdit(t);
    l << title() << favouritesTitle() << searchPlaceholder() << sectionFavourites() << sectionRecents() << sectionAll() << sectionOwn() << pages(34)
      << close() << importLabel() << exportLabel() << editLabel() << deleteLabel() << favouriteLabel(true) << favouriteLabel(false) << todayTitle()
      << openLabel() << noResults() << noFavourites() << libraryUnavailable() << deleteConfirmTitle() << deleteConfirmText(QStringLiteral("دعاء كميل"))
      << deleteConfirmYes() << cancel() << fieldTitle() << fieldSource() << fieldBody() << save()
      << bodyCounter(123, content::kBodyMax) << importDone(2, 1, 1) << exportDone() << welcome();
    return l;
}

}  // namespace mithnah::library::strings
