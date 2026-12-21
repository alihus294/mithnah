#include "slideshow/strings_ar.h"

#include <cmath>

#include "common/civil_date.h"
#include "slideshow/resumed_deck.h"
#include "text/arabic_digits.h"

namespace mithnah::slideshow::strings {

QString pageBadge(int page0, int count) {
    return QStringLiteral("الصفحة %1 من %2").arg(text::arabicIndicNumber(page0 + 1), text::arabicIndicNumber(count));
}
QString sourceLine(const QString& source) { return QStringLiteral("المصدر: ") + source; }
// matches the key map in slideshow_overlay.cpp (RTL: the left arrow is "next")
QString hint() { return QStringLiteral("السهم الأيسر: التالي · السهم الأيمن: السابق · زر الخروج (\u2066Esc\u2069): إغلاق"); }
QString close() { return QStringLiteral("إغلاق"); }
QString fontSmaller() { return QStringLiteral("تصغير الخط"); }
QString fontLarger() { return QStringLiteral("تكبير الخط"); }
QString fontScaleLabel(double scale) { return text::arabicIndicNumber(static_cast<int>(std::lround(scale * 100))) + QStringLiteral("٪"); }
QString prev() { return QStringLiteral("السابق"); }
QString next() { return QStringLiteral("التالي"); }
QString blankLabel() { return QStringLiteral("إخفاء الشاشة"); }

QString resumedLine() {
    // «N دقائق»: the plural of three to ten (resumed_deck.h pins that range); the number is the one the wall really waits
    return QStringLiteral("عاد التطبيق إلى هذه الصفحة بعد إعادة التشغيل. اضغط أي زر للبقاء فيها، وإلا ظهرت أوقات الصلاة بعد %1 دقائق.")
        .arg(text::arabicIndicNumber(kResumedGiveBackMs / common::kMsPerMinute));
}

QString helpTitle() { return QStringLiteral("عرض الأدعية"); }
QString keyNext() { return QStringLiteral("الصفحة التالية"); }
QString keyPrev() { return QStringLiteral("الصفحة السابقة"); }
QString keyFirst() { return QStringLiteral("أول صفحة"); }
QString keyLast() { return QStringLiteral("آخر صفحة"); }
QString keyBlank() { return QStringLiteral("إخفاء الشاشة أو إظهارها"); }
QString keyFontUp() { return QStringLiteral("تكبير الخط"); }
QString keyFontDown() { return QStringLiteral("تصغير الخط"); }
QString keyFontReset() { return QStringLiteral("حجم الخط الأصلي"); }
QString keyClose() { return QStringLiteral("إغلاق"); }

QStringList all() {
    return {pageBadge(2, 12), sourceLine(QStringLiteral("مفاتيح الجنان")), hint(),      close(),
            fontSmaller(),    fontLarger(),                                     fontScaleLabel(1.15), prev(),
            next(),           blankLabel(),     helpTitle(),          keyNext(),            keyPrev(),
            keyFirst(),       keyLast(),        keyBlank(),           keyFontUp(),          keyFontDown(),
            keyFontReset(),   keyClose(),       resumedLine()};
}

}  // namespace mithnah::slideshow::strings
