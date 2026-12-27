#pragma once

#include <QColor>
#include <QFont>
#include <QString>

#include "theme/tokens.h"

namespace mithnah::text {

/// The weight of what stands out, on every screen. With theme::kUiFamily (and the files in fonts/font_set.cpp) and the sizes at the top of
/// wall/wall_layout.h, the one place to change the interface's type.
inline constexpr QFont::Weight kStrong = QFont::Bold;

/// How one block of text is drawn. Whole-pixel sizes (QFont has no fractional pixel size).
struct TextStyle {
    QString family = QString::fromLatin1(theme::kUiFamily);
    int pixelSize = 40;
    QColor color = QColor(0xf5, 0xec, 0xd2);
    Qt::Alignment align = Qt::AlignHCenter;                 ///< within the block width; AlignLeft/AlignRight are PHYSICAL (measured: Qt does not flip them for RTL)
    Qt::LayoutDirection direction = Qt::RightToLeft;        ///< base direction of every paragraph (the app is RTL; the "latin" line is LTR)
    QFont::Weight weight = QFont::Normal;                   ///< Normal, or Bold in the UI family (its own bold file; the reading family has Regular only)
    bool snug = false;                                      ///< lines without the room for full tashkeel (text/line_box.h): never for a dua, the salawat, a title or typed words
};

inline TextStyle readingStyle(int pixelSize, QColor color = QColor(0xf5, 0xec, 0xd2)) {
    TextStyle s;
    s.family = QString::fromLatin1(theme::kReadingFamily);
    s.pixelSize = pixelSize;
    s.color = color;
    return s;
}
inline TextStyle uiStyle(int pixelSize, QColor color = QColor(0xf5, 0xec, 0xd2)) {
    TextStyle s;
    s.pixelSize = pixelSize;
    s.color = color;
    return s;
}

/// The QFont of a style: the bundled family only (no system fallback: QFont::NoFontMerging), no hinting. Bold is
/// the UI family's own bold file (same ascent and descent as its Regular, so the line box is the same); never synthesised: a bold asked of any
/// other family is drawn Regular, because a synthetic bold would change the ink bounds the line-box policy was measured with. Loads the family on first use
/// (fonts::ensureLoaded), so a slideshow never draws before its font exists.
QFont makeFont(const TextStyle& style);

}  // namespace mithnah::text
