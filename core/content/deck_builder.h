// Decks that are not pack files: the operator's custom items and Tasbih al-Zahra (work order 4-0).
//
// Custom deck (old slideshow:open-custom, with the limits of custom_store.h: id 80, title 200, source 120, body 20,000 UTF-16 units):
// a title slide (subtitle "دعاء مضاف من القائم") followed by ONE text slide per non-empty trimmed line of the body. Packing lines into
// pages is the Paginator's job, not this one's (the old chunker is gone).
//
// Tasbih al-Zahra: a title slide and ONE text slide "<Arabic-Indic count> × <phrase>" per phrase, joined by newlines, marked
// keepTogether so the whole 34/33/33 shows on a single page whatever the page size is (spec: "the tasbih one-page layout").
//
// Protocol ids: the phone protocol allows custom deck ids of the form custom-[a-z0-9]{1,73} only, and custom_store ids are
// "custom:<anything>" (new ones "custom:<uuid>"). customDeckIdFor() maps the one onto the other, the same way every time.
#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>

#include "common/result.h"
#include "content/custom_store.h"
#include "content/deck.h"

namespace mithnah::content {

/// The subtitle of a custom deck's title slide.
QString customDeckSubtitle();

/// "custom-" + the store id without "custom:", lowercased, keeping only [a-z0-9] ("custom:1733900000000" -> "custom-1733900000000",
/// "custom:3F2504E0-4F89-11D3-9A0C-0305E82C3301" -> "custom-3f2504e04f8911d39a0c0305e82c3301"). When nothing is left or it would pass
/// 73 characters, "custom-" + the first 32 hex digits of SHA-256(store id). Always matches ^custom-[a-z0-9]{1,73}$.
QString customDeckIdFor(const QString& storeId);

/// Deck of a custom item (kind Custom, id customDeckIdFor(item.id)). Errors: the codes of validateCustomItem (the item is
/// normalised first: ends trimmed, empty source -> default), or content.body_empty when no non-empty line is left.
common::Result<Deck> buildCustomDeck(const CustomItem& item);

struct TasbihPhrase {
    int order = 0;
    int count = 0;
    QString phrase;
    QString phraseLatin;
    QString meaning;
};

/// content/data/tasbih.json ("tasbih" object).
struct TasbihData {
    QString id;
    QString title;
    QString subtitle;
    QString source;
    QVector<TasbihPhrase> phrases;
    int totalCount = 0;
    QString note;
    QString virtueText;
    QString virtueAttribution;
    QString virtueSource;
};

namespace tasbih_errors {
inline constexpr const char kBad[] = "content.tasbih_bad";   ///< not the tasbih file / wrong shape / no phrases
}

/// Parses content/data/tasbih.json (schema "mithnah-data-tasbih/1"). Total.
common::Result<TasbihData> parseTasbihJson(const QByteArray& json);

/// The one presentation function for counts: ASCII digits to Arabic-Indic (U+0660..U+0669). Negative numbers keep their '-'.
QString arabicIndicDigits(int number);

/// Title slide + one keep-together text slide (see above). Kind Tasbih, id = data.id.
Deck buildTasbihDeck(const TasbihData& data);

}  // namespace mithnah::content
