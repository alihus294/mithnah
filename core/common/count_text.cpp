#include "common/count_text.h"

namespace mithnah::common {

namespace {

/// The agreement class of a count above 2 (ruling 466): r = n mod 100 from 100 up, else n.
enum class Noun { Singular, Plural, Accusative };

Noun nounFor(int n) {
    const int r = n >= 100 ? n % 100 : n;
    if (r <= 2) return Noun::Singular;
    if (r <= 10) return Noun::Plural;
    return Noun::Accusative;
}

/// One, two, 3 to 10, 11 and over (one is the noun itself, two the dual, 3 to 10 the plural, 11 to 99 the singular, in the accusative where it shows).
struct UnitForms {
    const char* one;
    const char* two;
    const char* few;
    const char* many;
};
constexpr UnitForms kUnits[4] = {
    {"يوم", "يومين", "أيام", "يوماً"},
    {"ساعة", "ساعتين", "ساعات", "ساعة"},
    {"دقيقة", "دقيقتين", "دقائق", "دقيقة"},
    {"ثانية", "ثانيتين", "ثوانٍ", "ثانية"},
};

QString easternDigits(std::int64_t n) {
    QString s = QString::number(n);
    for (QChar& c : s)
        if (c.unicode() >= '0' && c.unicode() <= '9') c = QChar(static_cast<ushort>(0x0660 + (c.unicode() - '0')));
    return s;
}

}  // namespace

QString dayCountText(int n) {
    if (n <= 0) return QStringLiteral("اليوم");
    if (n == 1) return QStringLiteral("غداً");
    if (n == 2) return QStringLiteral("بعد يومين");
    QString noun;
    switch (nounFor(n)) {
        case Noun::Singular: noun = QStringLiteral("يوم"); break;
        case Noun::Plural: noun = QStringLiteral("أيام"); break;
        case Noun::Accusative: noun = QStringLiteral("يوماً"); break;
    }
    return QStringLiteral("بعد ") + easternDigits(n) + QLatin1Char(' ') + noun;
}

QString countedUnit(Unit unit, std::int64_t n) {
    const UnitForms& f = kUnits[static_cast<int>(unit)];
    if (n == 1) return QString::fromUtf8(f.one);
    if (n == 2) return QString::fromUtf8(f.two);
    // from 100 on the last two digits decide: 100, 101, 102 take the plain noun («١٠٠ يوم»), 103 to 110 the plural («١٠٣ أيام»), 111 to 199 the accusative
    const std::int64_t r = n % 100;
    const char* noun = r <= 2 ? f.one : r <= 10 ? f.few : f.many;
    return easternDigits(n) + QLatin1Char(' ') + QString::fromUtf8(noun);
}

QString joinedCounts(const QString& large, const QString& small) {
    const ushort first = small.isEmpty() ? 0 : small.at(0).unicode();
    const bool figure = first >= 0x0660 && first <= 0x0669;
    return large + (figure ? QStringLiteral(" و ") : QStringLiteral(" و")) + small;
}

QString minutesText(int n) {
    return n <= 1 ? QStringLiteral("دقيقة واحدة") : countedUnit(Unit::Minute, n);
}

}  // namespace mithnah::common
