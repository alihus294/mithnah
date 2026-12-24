#include "wall/wall_plates.h"

#include <QImage>
#include <QPainter>

// Must be called outside any namespace (it declares an extern function).
static void initPlateResources() { Q_INIT_RESOURCE(wall_plates); }

namespace mithnah::wall {

QColor plateGround(Look look) {
    switch (look) {
        case Look::Maghrib: return QColor(0x2a, 0x12, 0x16);
        case Look::Night: return QColor(0x04, 0x0a, 0x18);
        case Look::Mourning: return QColor(0x10, 0x10, 0x10);
        case Look::Day: break;
    }
    return QColor(0x03, 0x22, 0x18);
}

namespace {
QString plateName(Look look) {
    switch (look) {
        case Look::Maghrib: return QStringLiteral("maghrib");
        case Look::Night: return QStringLiteral("night");
        case Look::Mourning: return QStringLiteral("mourning");
        case Look::Day: break;
    }
    return QStringLiteral("day");
}

/// The plate from its two grey files (tools/wall-plates/pack_plates.py says how they were made): the green channel at full size, and red minus green
/// over blue minus green, + 128, at half size. A null image when a file is missing or has another size.
QImage readPlate(const QString& name) {
    const QString base = QStringLiteral(":/mithnah/wall/") + name;
    const QImage green = QImage(base + QStringLiteral("-y.png")).convertToFormat(QImage::Format_Grayscale8);
    const QImage colour = QImage(base + QStringLiteral("-c.png")).convertToFormat(QImage::Format_Grayscale8);
    const int halfW = kPlateWidth / 2, halfH = kPlateHeight / 2;
    if (green.size() != QSize(kPlateWidth, kPlateHeight) || colour.size() != QSize(halfW, 2 * halfH)) return QImage();
    QImage half(halfW, halfH, QImage::Format_RGB32);
    for (int y = 0; y < halfH; ++y) {
        const uchar* red = colour.constScanLine(y);
        const uchar* blue = colour.constScanLine(y + halfH);
        QRgb* to = reinterpret_cast<QRgb*>(half.scanLine(y));
        for (int x = 0; x < halfW; ++x) to[x] = qRgb(red[x], 0, blue[x]);
    }
    QImage plate = half.scaled(kPlateWidth, kPlateHeight, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < kPlateHeight; ++y) {
        const uchar* g = green.constScanLine(y);
        QRgb* to = reinterpret_cast<QRgb*>(plate.scanLine(y));
        for (int x = 0; x < kPlateWidth; ++x) {
            const int v = g[x];
            to[x] = qRgb(qBound(0, v + qRed(to[x]) - 128, 255), v, qBound(0, v + qBlue(to[x]) - 128, 255));
        }
    }
    return plate;
}
}  // namespace

QPixmap platePixmap(Look look, const QSize& window) {
    if (window.isEmpty()) return QPixmap();
    initPlateResources();
    QPixmap out(window);
    out.fill(plateGround(look));
    const QImage plate = readPlate(plateName(look));
    if (!plate.isNull()) {
        const QRect source = plateSource(window).toAlignedRect().intersected(plate.rect());
        QPainter p(&out);
        if (source.size() == window) p.drawImage(QPoint(0, 0), plate, source);
        else p.drawImage(QPoint(0, 0), plate.copy(source).scaled(window, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));   // the source already has the window's proportions
    }
    return out;
}

}  // namespace mithnah::wall
