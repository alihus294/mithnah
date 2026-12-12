#include "slideshow/strings_ar.h"

#include <cmath>

#include "text/arabic_digits.h"

namespace mithnah::slideshow::strings {

QString pageBadge(int page0, int count) {
    return QStringLiteral("الصفحة %1 من %2").arg(text::arabicIndicNumber(page0 + 1), text::arabicIndicNumber(count));
}
QString sourceLine(const QString& source) { return QStringLiteral("المصدر: ") + source; }
// matches the key map in slideshow_overlay.cpp (RTL: the left arrow is "next")
QString hint() { return QStringLiteral("السهم الأيسر: التالي · السهم الأيمن: السابق · Esc: إغلاق"); }
QString close() { return QStringLiteral("إغلاق"); }
QString fontSmaller() { return QStringLiteral("تصغير الخط"); }
QString fontLarger() { return QStringLiteral("تكبير الخط"); }
QString fontScaleLabel(double scale) { return text::arabicIndicNumber(static_cast<int>(std::lround(scale * 100))) + QStringLiteral("٪"); }
QString prev() { return QStringLiteral("السابق"); }
QString next() { return QStringLiteral("التالي"); }
QString blankLabel() { return QStringLiteral("إخفاء الشاشة"); }

QStringList all() {
    return {pageBadge(2, 12), sourceLine(QStringLiteral("مفاتيح الجنان")), hint(),      close(),
            fontSmaller(),    fontLarger(),                                     fontScaleLabel(1.15), prev(),
            next(),           blankLabel()};
}

}  // namespace mithnah::slideshow::strings
