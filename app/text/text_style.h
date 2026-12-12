#pragma once

#include <QColor>
#include <QFont>
#include <QString>

#include "theme/tokens.h"

namespace mithnah::text {

/// How one block of text is drawn. Whole-pixel sizes (QFont has no fractional pixel size).
struct TextStyle {
    QString family = QString::fromLatin1(theme::kUiFamily);
    int pixelSize = 40;
    QColor color = QColor(0xf5, 0xec, 0xd2);
    Qt::Alignment align = Qt::AlignHCenter;                 ///< within the block width; AlignLeft/AlignRight are PHYSICAL (measured: Qt does not flip them for RTL)
    Qt::LayoutDirection direction = Qt::RightToLeft;        ///< base direction of every paragraph (the app is RTL; the "latin" line is LTR)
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

/// The QFont of a style: the bundled family only (no system fallback: QFont::NoFontMerging), no hinting, Regular weight (never bold:
/// synthetic bold would change the ink bounds the line-box policy was measured with). Loads the family on first use
/// (fonts::ensureLoaded), so a slideshow never draws before its font exists.
QFont makeFont(const TextStyle& style);

}  // namespace mithnah::text
