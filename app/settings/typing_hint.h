// What the text dialog says about the text being typed (UX-D9, rulings 645 and 662). Pure: no widget, no string table, no config.
//   latinWithoutArabic   the Latin-letters line: the text has a Latin letter and no Arabic letter, so the layout is probably English. A Latin name is
//                        legal, so this only chooses the hint; it never blocks a save.
//   check                what a text is refused for (the rule of README 2.1, common::isWallText), so that the dialog says it beside the field and keeps what
//                        was typed, instead of closing and showing the generic 6001 toast.
//   atLimit              the field holds as many characters as it takes (the line edit's own limit counts UTF-16 units, as the config does).
#pragma once

#include <QString>

namespace mithnah::settings::typing {

/// A letter of the Latin script and no letter of the Arabic script (digits, marks and punctuation count for neither).
bool latinWithoutArabic(const QString& text);

enum class Problem {
    None,
    Empty,     ///< nothing (after trimming)
    NoLetter,  ///< only spaces, marks or symbols: a WallText needs a letter or a number
    BadChars   ///< a character a WallText never holds (control, bidi mark, zero width, a lone surrogate, ...)
};

/// `trimmed` is the text as it would be saved (the caller trims). BadChars wins over NoLetter.
Problem check(const QString& trimmed);

/// `text.size() >= maxChars` in UTF-16 units; false when maxChars <= 0.
bool atLimit(const QString& text, int maxChars);

}  // namespace mithnah::settings::typing
