#include "text/arabic_digits.h"

#include <algorithm>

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

namespace {

// D of the run rule: Arabic-Indic digits, and the Persian ones when they are typed as such (they reverse in the same way; they are not converted).
bool isRunDigit(QChar c) { return (c.unicode() >= 0x0660 && c.unicode() <= 0x0669) || (c.unicode() >= 0x06F0 && c.unicode() <= 0x06F9); }

// The characters that may stand between two digits of one run. "Space" is U+0020 only.
bool isRunMiddle(QChar c) {
    switch (c.unicode()) {
        case ' ': case '+': case '(': case ')': case '-': case '.': case '/': return true;
        default: return isRunDigit(c);
    }
}

bool isNestingControl(ushort u) { return (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069); }

}  // namespace

QString typedNumberIsolate(const QString& typed) {
    QString in;
    in.reserve(typed.size());
    for (const QChar c : typed)
        if (!isNestingControl(c.unicode())) in += c;
    in = toArabicIndic(in.trimmed());
    if (in.isEmpty()) return QString();

    // The run rule, shared with the phone page: [+(]*D(?:[D+()\-./ ]*D)?  (greedy, so a run ends at its last digit).
    const QChar lro(0x202D), pdf(0x202C);
    QString out;
    out.reserve(in.size() + 16);
    const int n = static_cast<int>(in.size());
    int copied = 0, i = 0;
    while (i < n) {
        int start = i;
        while (start < n && (in.at(start) == QLatin1Char('+') || in.at(start) == QLatin1Char('('))) ++start;
        if (start >= n || !isRunDigit(in.at(start))) {
            i = std::max(start, i + 1);
            continue;
        }
        int end = start + 1;   // one past the last digit seen
        for (int k = start + 1; k < n && isRunMiddle(in.at(k)); ++k)
            if (isRunDigit(in.at(k))) end = k + 1;
        bool onlyDigits = true;
        for (int k = i; k < end && onlyDigits; ++k) onlyDigits = isRunDigit(in.at(k));
        out += in.mid(copied, i - copied);
        if (onlyDigits) {
            out += in.mid(i, end - i);   // one unbroken group needs no override, and wrapping it would move the words around it
        } else {
            out += lro;
            out += in.mid(i, end - i);
            out += pdf;
        }
        copied = end;
        i = end;
    }
    out += in.mid(copied);
    return ltrIsolate(out);
}

}  // namespace mithnah::text
