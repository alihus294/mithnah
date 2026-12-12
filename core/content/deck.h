// A deck as the rest of the program sees it: the parsed form of one content/decks/<id>.json (docs: tools/content/README.md, schema
// content/schema/deck.schema.json), or one built in memory (custom item, Tasbih al-Zahra: deck_builder.h). Plain value types, QtCore only.
//
// Text is carried exactly as stored (CONVENTIONS 7): no normalisation, no trimming. The slide kinds are strings because the pack
// carries the old app's open set (title, text, section, context, note, opening, step); this layer does not interpret them.
#pragma once

#include <QString>
#include <QVector>

#include <optional>

#include "common/result.h"

namespace mithnah::content {

/// The kinds of the remote protocol ($defs/DeckKind). The pack's `category` is dua | ziyarah | taqib; tasbih and custom are not in it.
enum class DeckKind { Dua, Ziyarah, Taqib, Tasbih, Custom };

/// "dua", "ziyarah", "taqib", "tasbih", "custom".
const char* deckKindName(DeckKind kind);
std::optional<DeckKind> parseDeckKind(const QString& name);

struct Slide {
    QString kind;
    QString ar;
    QString heading;
    QString subtitle;
    QString latin;
    /// Contract with every Paginator: this slide is never split and never merged with a neighbour, it is exactly one page
    /// (the Tasbih al-Zahra layout is three lines on one page although the default page holds two). Not part of the pack format.
    bool keepTogether = false;
};
bool operator==(const Slide& a, const Slide& b);
inline bool operator!=(const Slide& a, const Slide& b) { return !(a == b); }

struct Deck {
    DeckKind kind = DeckKind::Dua;
    QString id;
    QString title;
    QString subtitle;
    QString occasion;
    QString source;
    bool hidden = false;    ///< the FILE's own flag (incomplete); the pack index carries the effective flag
    bool reviewed = false;
    QVector<Slide> slides;
};
bool operator==(const Deck& a, const Deck& b);
inline bool operator!=(const Deck& a, const Deck& b) { return !(a == b); }

namespace deck_errors {
inline constexpr const char kBadJson[] = "content.deck_bad_json";      ///< not valid UTF-8 JSON, or not an object
inline constexpr const char kBadShape[] = "content.deck_bad_shape";    ///< a required field is missing or has the wrong type
}  // namespace deck_errors

/// Parses the verbatim bytes of one deck file. Total: any input gives a Deck or an error value.
common::Result<Deck> parseDeckJson(const QByteArray& json);

}  // namespace mithnah::content
