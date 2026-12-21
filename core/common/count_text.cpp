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

QString easternDigits(int n) {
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

QString minutesText(int n) {
    if (n <= 1) return QStringLiteral("دقيقة واحدة");
    if (n == 2) return QStringLiteral("دقيقتين");
    const QString noun = nounFor(n) == Noun::Plural ? QStringLiteral("دقائق") : QStringLiteral("دقيقة");
    return easternDigits(n) + QLatin1Char(' ') + noun;
}

}  // namespace mithnah::common
