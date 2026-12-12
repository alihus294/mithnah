// The library the picker, the phone and "open deck" work from (work order 4-0): every deck the operator can open, in display order,
// with browse, folded search and loading. Built from up to four sources:
//   - the pack (PackReader: dua / ziyarah / taqib), hidden decks included but never listed;
//   - the operator's custom items (CustomStore items, kind Custom, protocol ids from customDeckIdFor);
//   - Tasbih al-Zahra (TasbihData, kind Tasbih);
//   - data files: the display order (content/data/display-order.json) and the legacy id aliases (content/data/aliases.json).
//
// Display order (old duas.js, kept as an explicit list): within one kind the ids of the display-order list that exist come first, in
// that order, then every other deck by id (code-unit order). The list is applied to every kind; ids of other kinds in it are ignored.
// Kinds are listed dua, ziyarah, taqib, tasbih, custom; custom items keep the store's order (tab by tab: duas, ziyarat, taqibat).
//
// Hidden decks (incomplete, or pending Quran-text review) are never browsed, searched or opened through find()/open(): an unknown
// and a hidden id look the same (protocol: not_found). Unreviewed decks are listed and marked (reviewed = false).
//
// Search: folded query (search.h) against the folded title + subtitle + the id; every word must occur; best matches first (starts with
// the query, then every word at a word start, then anywhere), equal ranks in display order.
//
// The pack must outlive the index (non-owning pointer). Rebuilt by every setter; cheap (560 decks). Main thread.
#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

#include <array>
#include <optional>

#include "common/result.h"
#include "content/custom_store.h"
#include "content/deck.h"
#include "content/deck_builder.h"
#include "content/pack_reader.h"

namespace mithnah::content {

namespace library_errors {
inline constexpr const char kNotFound[] = "content.library_not_found";
inline constexpr const char kBadData[] = "content.library_bad_data";    ///< display-order / aliases file with the wrong shape
}  // namespace library_errors

struct LibraryEntry {
    DeckKind kind = DeckKind::Dua;
    QString id;               ///< protocol id (custom: customDeckIdFor)
    QString title;
    QString subtitle;
    QString titleFolded;      ///< foldForSearch(title + " " + subtitle)
    int slides = 0;           ///< source slides (a custom item: title + lines); pages come from the paginator
    bool reviewed = false;
    bool hidden = false;
    QString hiddenReason;
    int customIndex = -1;     ///< Custom only: index into the index' own copy of the items
};

struct LibraryPage {
    int total = 0;                 ///< matches, before offset/limit
    QVector<LibraryEntry> items;   ///< at most `limit`
};

/// content/data/display-order.json -> "legacyOrder".
common::Result<QStringList> parseDisplayOrderJson(const QByteArray& json);
/// content/data/aliases.json -> "duaIdAliases" (old id -> current id).
common::Result<QHash<QString, QString>> parseAliasesJson(const QByteArray& json);

class LibraryIndex {
public:
    LibraryIndex() = default;

    void setPack(const PackReader* pack);
    void setCustomItems(const std::array<QVector<CustomItem>, 3>& tabs);
    void setTasbih(std::optional<TasbihData> tasbih);
    void setDisplayOrder(QStringList ids);
    void setAliases(QHash<QString, QString> aliases);

    /// Every entry, hidden ones included, in display order (kinds grouped).
    const QVector<LibraryEntry>& entries() const { return entries_; }
    int visibleCount(std::optional<DeckKind> kind = std::nullopt) const;

    LibraryPage browse(std::optional<DeckKind> kind, int offset, int limit) const;
    LibraryPage search(const QString& query, std::optional<DeckKind> kind, int offset, int limit) const;

    /// The visible entry of that kind and id (Dua ids go through the alias table first); nullptr when unknown or hidden.
    const LibraryEntry* find(DeckKind kind, const QString& id) const;
    /// Same by id alone (aliases applied), for resuming a deck whose kind was not saved.
    const LibraryEntry* findVisibleById(const QString& id) const;
    /// Same, hidden decks included (tools and tests).
    const LibraryEntry* findAny(DeckKind kind, const QString& id) const;
    /// The id an old id stands for (itself when it is no alias).
    QString resolveAlias(const QString& id) const;

    /// Loads the deck of an entry from its source (pack file read, custom item, tasbih data).
    common::Result<Deck> loadDeck(const LibraryEntry& entry) const;
    /// find() + loadDeck(): library_errors::kNotFound for an unknown or hidden deck.
    common::Result<Deck> open(DeckKind kind, const QString& id) const;

private:
    void rebuild();
    QVector<int> matching(std::optional<DeckKind> kind) const;

    const PackReader* pack_ = nullptr;
    std::array<QVector<CustomItem>, 3> customTabs_;
    std::optional<TasbihData> tasbih_;
    QStringList displayOrder_;
    QHash<QString, QString> aliases_;
    QVector<CustomItem> customItems_;   ///< flat copy, tab by tab
    QVector<LibraryEntry> entries_;
};

}  // namespace mithnah::content
