#include "text/arabic_digits.h"

#include <QVector>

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

namespace {

bool isAnyDigit(QChar c) {
    const ushort u = c.unicode();
    return (u >= '0' && u <= '9') || (u >= 0x0660 && u <= 0x0669) || (u >= 0x06F0 && u <= 0x06F9);
}

int digitValue(QChar c) {
    const ushort u = c.unicode();
    if (u <= '9') return u - '0';
    return u <= 0x0669 ? u - 0x0660 : u - 0x06F0;
}

// Punctuation that joins two numbers into ONE thing (a time, a decimal, a date with slashes): a match next to it is not a number of its own.
bool joinsDigits(QChar c) {
    switch (c.unicode()) {
        case ':': case '/': case '.': case ',': case 0x066B: case 0x066C: return true;
        default: return false;
    }
}

struct DigitGroup {
    int end = 0;      // one past the group (past the closing bracket of a bracketed group)
    int digits = 0;
    int value = 0;    // meaningful for four digits
};

bool digitGroupAt(const QString& s, int at, DigitGroup* g) {
    const int n = static_cast<int>(s.size());
    int k = at;
    const bool bracket = at < n && s.at(at) == QLatin1Char('(');
    if (bracket) ++k;
    const int first = k;
    int value = 0;
    while (k < n && isAnyDigit(s.at(k))) {
        value = value * 10 + digitValue(s.at(k));
        if (k - first >= 6) value = 0;   // only four-digit values are used; keep the arithmetic far from overflow
        ++k;
    }
    if (k == first) return false;
    if (bracket) {
        if (k >= n || s.at(k) != QLatin1Char(')')) return false;
        ++k;
    }
    g->end = k;
    g->digits = k - first - (bracket ? 1 : 0);
    g->value = value;
    return true;
}

bool isYear(const DigitGroup& g) { return g.digits == 4 && ((g.value >= 1300 && g.value <= 1500) || (g.value >= 1900 && g.value <= 2100)); }

bool looksLikeAPhoneNumber(const QVector<DigitGroup>& groups, bool plus) {
    int digits = 0;
    for (const DigitGroup& g : groups) digits += g.digits;
    if (digits < 7 || digits > 15) return false;
    if (plus) return true;
    if (groups.size() < 2) return false;
    bool anyLong = false, allYears = true;
    for (const DigitGroup& g : groups) {
        anyLong = anyLong || g.digits > 2;
        allYears = allYears && isYear(g);
    }
    if (!anyLong || allYears) return false;                      // a list of small numbers; a list or range of years
    if (groups.size() == 3) {                                    // a date: year first or year last
        const int a = groups[0].digits, b = groups[1].digits, c = groups[2].digits;
        if ((a == 4 && b <= 2 && c <= 2) || (a <= 2 && b <= 2 && c == 4)) return false;
    }
    return true;
}

}  // namespace

QString keepPhoneNumbers(const QString& text) {
    const int n = static_cast<int>(text.size());
    QString out;
    int copied = 0, i = 0;
    while (i < n) {
        const QChar c = text.at(i);
        if (!isAnyDigit(c) && c != QLatin1Char('+') && c != QLatin1Char('(')) {
            ++i;
            continue;
        }
        int j = i;
        const bool plus = c == QLatin1Char('+');
        if (plus) ++j;
        QVector<DigitGroup> groups;
        DigitGroup g;
        if (!digitGroupAt(text, j, &g)) {
            ++i;
            continue;
        }
        groups.push_back(g);
        j = g.end;
        while (j + 1 < n && (text.at(j) == QLatin1Char(' ') || text.at(j) == QLatin1Char('-')) && digitGroupAt(text, j + 1, &g)) {
            groups.push_back(g);
            j = g.end;
        }
        const bool joinedBefore = (i > 0 && isAnyDigit(text.at(i - 1))) || (i > 1 && joinsDigits(text.at(i - 1)) && isAnyDigit(text.at(i - 2)));
        const bool joinedAfter = j + 1 < n && joinsDigits(text.at(j)) && isAnyDigit(text.at(j + 1));
        if (!joinedBefore && !joinedAfter && looksLikeAPhoneNumber(groups, plus)) {
            out += text.mid(copied, i - copied);
            out += QChar(0x202D);
            out += text.mid(i, j - i);
            out += QChar(0x202C);
            copied = j;
        }
        i = j;
    }
    if (copied == 0) return text;
    out += text.mid(copied);
    return out;
}

}  // namespace mithnah::text
