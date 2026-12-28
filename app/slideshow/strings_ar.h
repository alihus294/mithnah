// UI strings of the slideshow (one table; CONVENTIONS 7). Numbers are Arabic-Indic. Arrows and the close mark are drawn with QPainter, never
// typed (the UI font has no arrow glyphs and fonts are not merged). `all()` feeds the glyph test.
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::slideshow::strings {

QString pageBadge(int page0, int count);    // الصفحة ٣ من ١٢
QString sourceLine(const QString& source);  // المصدر: ...
QString close();                             // إغلاق
QString fontSmaller();                       // تصغير
QString fontLarger();                        // تكبير
QString fontScaleLabel(double scale);        // ١٠٠٪
QString prev();                              // السابق
QString next();                              // التالي
QString blankLabel();                        // إخفاء الشاشة
QString resumedLine();                       // the line on a deck that came back after a restart, until the first key
QString screenHidden();                      // الشاشة مخفية (the phone's words; on the operator's window, ruling 902)
QString showScreen();                        // إظهار الشاشة (the phone's words)
QString keyNext();
QString keyPrev();
QString keyFirst();
QString keyLast();
QString keyBlank();
QString keyFontUp();
QString keyFontDown();
QString keyFontReset();
QString keyClose();
QStringList all();

}  // namespace mithnah::slideshow::strings
