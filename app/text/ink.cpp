#include "text/ink.h"

#include <QImage>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace mithnah::text {

QRect rasterInk(const LaidText& text, int line, int margin, int minAlpha) {
    const LineGeometry& g = text.geometry();
    const int w = static_cast<int>(std::ceil(text.width() + 2 * g.side)) + 2 * margin;
    const int h = static_cast<int>(g.pitch) + 2 * margin;
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    const int ox = margin + static_cast<int>(std::ceil(g.side));
    const int oy = margin;
    {
        QPainter p(&img);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        // paintLine draws line `line` at its layout position; shift the block so that line's box top is at y = oy.
        text.paintLine(&p, QPointF(ox, oy - line * g.pitch), line);
    }
    int minX = w, minY = h, maxX = -1, maxY = -1;
    for (int y = 0; y < h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(row[x]) < std::max(1, minAlpha)) continue;
            minX = std::min(minX, x);
            maxX = std::max(maxX, x);
            minY = std::min(minY, y);
            maxY = std::max(maxY, y);
        }
    }
    if (maxX < 0) return QRect();
    // back to block coordinates: x relative to the block origin, y relative to the top of the block's first line (i.e. + line*pitch)
    return QRect(minX - ox, minY - oy + static_cast<int>(line * g.pitch), maxX - minX + 1, maxY - minY + 1);
}

}  // namespace mithnah::text
