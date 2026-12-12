#include "content/search.h"

namespace mithnah::content {

namespace {

uint foldMap(uint c) {
    switch (c) {
        case 0x0622: case 0x0623: case 0x0625: case 0x0671: case 0x0672: case 0x0673: case 0x0675:
            return 0x0627;
        case 0x0624: return 0x0648;
        case 0x0626: return 0x064A;
        case 0x0649: case 0x06CC: case 0x06D2: case 0x06D3: case 0x06D0: case 0x06CD: case 0x06CE:
            return 0x064A;
        case 0x0629: case 0x06BE: case 0x06C1: case 0x06C2: case 0x06C3: case 0x06D5: case 0x06C0:
            return 0x0647;
        case 0x06A9: case 0x06AA: return 0x0643;
        case 0x06BA: return 0x0646;
        case 0x06D4: return 0x002E;
        default: break;
    }
    if (c >= 0x0660 && c <= 0x0669) return 0x30 + (c - 0x0660);
    if (c >= 0x06F0 && c <= 0x06F9) return 0x30 + (c - 0x06F0);
    return c;
}

// Python's re \s on str: str.isspace() = bidi class WS/B/S or category Zs. Qt's isSpace lacks the C0 separators U+001C..U+001F.
bool isFoldSpace(QChar c) {
    const ushort u = c.unicode();
    return c.isSpace() || (u >= 0x1C && u <= 0x1F);
}

void appendCodePoint(QString* s, uint cp) {
    if (QChar::requiresSurrogates(cp)) {
        s->append(QChar(QChar::highSurrogate(cp)));
        s->append(QChar(QChar::lowSurrogate(cp)));
    } else {
        s->append(QChar(static_cast<ushort>(cp)));
    }
}

}  // namespace

QString foldForSearch(const QString& text) {
    const QString n = text.normalized(QString::NormalizationForm_KC);
    QString mapped;
    mapped.reserve(n.size());
    for (int i = 0; i < n.size();) {
        uint cp = n.at(i).unicode();
        int len = 1;
        if (QChar::isHighSurrogate(cp) && i + 1 < n.size() && QChar::isLowSurrogate(n.at(i + 1).unicode())) {
            cp = QChar::surrogateToUcs4(static_cast<ushort>(cp), n.at(i + 1).unicode());
            len = 2;
        }
        i += len;
        if (cp == 0x0640) continue;
        const QChar::Category cat = QChar::category(cp);
        if (cat == QChar::Mark_NonSpacing || cat == QChar::Mark_Enclosing || cat == QChar::Other_Format) continue;
        appendCodePoint(&mapped, foldMap(cp));
    }
    const QString folded = mapped.toCaseFolded();
    QString out;
    out.reserve(folded.size());
    bool pendingSpace = false;
    for (QChar c : folded) {
        if (isFoldSpace(c)) {
            pendingSpace = !out.isEmpty();
            continue;
        }
        if (pendingSpace) out.append(QLatin1Char(' '));
        pendingSpace = false;
        out.append(c);
    }
    return out;
}

SearchQuery makeSearchQuery(const QString& raw) {
    SearchQuery q;
    q.whole = foldForSearch(raw);
    if (!q.whole.isEmpty()) q.tokens = q.whole.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    return q;
}

int searchRank(const QString& haystackFolded, const SearchQuery& query) {
    if (query.isEmpty()) return -1;
    bool allAtWordStart = true;
    for (const QString& t : query.tokens) {
        int from = 0;
        bool found = false;
        bool atStart = false;
        while (true) {
            const int pos = haystackFolded.indexOf(t, from);
            if (pos < 0) break;
            found = true;
            if (pos == 0 || haystackFolded.at(pos - 1) == QLatin1Char(' ')) {
                atStart = true;
                break;
            }
            from = pos + 1;
        }
        if (!found) return -1;
        if (!atStart) allAtWordStart = false;
    }
    if (haystackFolded.startsWith(query.whole)) return 0;
    return allAtWordStart ? 1 : 2;
}

}  // namespace mithnah::content
