#include "text/arabic_digits.h"

namespace mithnah::text {

QString toArabicIndic(const QString& text) {
    QString out = text;
    for (QChar& c : out)
        if (c.unicode() >= '0' && c.unicode() <= '9') c = QChar(0x0660 + (c.unicode() - '0'));
    return out;
}

QString arabicIndicNumber(std::int64_t value) {
    return toArabicIndic(QString::number(static_cast<qlonglong>(value)));
}

QString arabicIndicPadded(std::int64_t value, int width) {
    const bool neg = value < 0;
    QString digits = QString::number(static_cast<qlonglong>(neg ? -value : value));
    while (digits.size() < width) digits.prepend(QLatin1Char('0'));
    if (neg) digits.prepend(QLatin1Char('-'));
    return toArabicIndic(digits);
}

QString ltrIsolate(const QString& text) {
    return QString(QChar(0x2066)) + text + QString(QChar(0x2069));
}

}  // namespace mithnah::text
