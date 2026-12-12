// Search folding and title matching (work order 4-0). foldForSearch() is the C++ twin of tools/content/fold.py and MUST give the same
// result for every string: tests/content/fold_vectors.json is run against it, and every title of the real pack is compared with the
// `titleFolded` the pack tool wrote. Fold version 2 (U+06D4 folds to ".").
//
//   1. NFKC (QString::normalized; Qt's own tables, identical on every platform)
//   2. delete tatweel U+0640 and every code point of general category Mn, Me, Cf (tashkeel, Quranic marks, ZWJ/ZWNJ, bidi marks, U+06DD)
//   3. letter unification (alef forms, hamza carriers, ya, ta marbuta and heh variants, kaf, noon ghunna, U+06D4) and digits to ASCII
//   4. case folding, runs of white space to one space, trimmed
// The folded text is a separate derived string; stored Arabic is never changed (CONVENTIONS 7).
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::content {

/// The fold version this code implements; the pack index says which one built its `titleFolded`.
inline constexpr int kFoldVersion = 2;

QString foldForSearch(const QString& text);

/// A user's query, folded and split into words.
struct SearchQuery {
    QString whole;        ///< folded, single-spaced
    QStringList tokens;   ///< the words of `whole`
    bool isEmpty() const { return tokens.isEmpty(); }
};
SearchQuery makeSearchQuery(const QString& raw);

/// How well a folded haystack (titleFolded, possibly followed by more folded words) matches. -1: not a match (every token must occur
/// as a substring). 0: the haystack starts with the whole query. 1: every token starts a word. 2: matched, anywhere.
int searchRank(const QString& haystackFolded, const SearchQuery& query);

}  // namespace mithnah::content
