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

namespace {

bool isDigitChar(ushort u) { return (u >= '0' && u <= '9') || (u >= 0x0660 && u <= 0x0669) || (u >= 0x06F0 && u <= 0x06F9); }

// The separators that can sit between the groups of one typed number. U+066B and U+066C are the Arabic decimal and thousands marks.
bool isNumberSeparator(ushort u) {
    switch (u) {
        case ' ': case '+': case '(': case ')': case '-': case '.': case '/': case ':': case 0x066B: case 0x066C: return true;
        default: return false;
    }
}

bool isNestingControl(ushort u) { return (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069); }

}  // namespace

QString typedNumberIsolate(const QString& typed) {
    QString in;
    in.reserve(typed.size());
    for (const QChar c : typed)
        if (!isNestingControl(c.unicode())) in += c;
    if (in.isEmpty()) return QString();
    in = toArabicIndic(in);

    const QChar lro(0x202D), pdf(0x202C);
    QString out;
    out.reserve(in.size() + 16);
    int copied = 0;
    const int n = static_cast<int>(in.size());
    int i = 0;
    while (i < n) {
        if (!isDigitChar(in.at(i).unicode()) && !isNumberSeparator(in.at(i).unicode())) {
            ++i;
            continue;
        }
        int j = i;
        while (j < n && (isDigitChar(in.at(j).unicode()) || isNumberSeparator(in.at(j).unicode()))) ++j;
        int first = -1, last = -1;
        for (int k = i; k < j; ++k)
            if (isDigitChar(in.at(k).unicode())) {
                if (first < 0) first = k;
                last = k;
            }
        if (first >= 0) {
            int begin = first;
            while (begin > i && (in.at(begin - 1) == QLatin1Char('+') || in.at(begin - 1) == QLatin1Char('('))) --begin;
            int end = last + 1;
            int open = 0;
            for (int k = begin; k < end; ++k) {
                if (in.at(k) == QLatin1Char('(')) ++open;
                if (in.at(k) == QLatin1Char(')')) --open;
            }
            while (end < j && in.at(end) == QLatin1Char(')') && open > 0) {
                ++end;
                --open;
            }
            out += in.mid(copied, begin - copied);
            out += lro;
            out += in.mid(begin, end - begin);
            out += pdf;
            copied = end;
        }
        i = j;
    }
    out += in.mid(copied);
    return ltrIsolate(out);
}

}  // namespace mithnah::text
