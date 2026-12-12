// The wall's ornaments as vector drawing (the old Ornaments.jsx SVGs, redrawn with theme colours: nothing here has a colour of its own).
// Plain functions of a painter, a rectangle and colours; no state, no fonts, no clock.
#pragma once

#include <QColor>
#include <QPainter>
#include <QRectF>

namespace mithnah::wall::ornament {

/// The eight-pointed star (two squares), filled, centred in `box`.
void star(QPainter* p, const QRectF& box, const QColor& color);
/// The same outlined (hairline), used by the pattern.
void starOutline(QPainter* p, const QPointF& centre, double radius);
/// An arabesque corner motif. quadrant 0 = top-left, 1 = top-right, 2 = bottom-left, 3 = bottom-right; `box` is the square it fills.
void corner(QPainter* p, const QRectF& box, int quadrant, const QColor& line, const QColor& fill);
/// A pointed mihrab arch (two nested outlines) filling `box`.
void mihrab(QPainter* p, const QRectF& box, const QColor& line);
/// A row of small diamonds across `box` (the tile band above the prayer row).
void tileBand(QPainter* p, const QRectF& box, const QColor& color);
/// A horizontal rule that fades out toward `fadeTo` (true: toward the right edge).
void fadingRule(QPainter* p, const QRectF& box, const QColor& color, bool fadeRight);
/// A location pin (teardrop with a hole) in `box`.
void pin(QPainter* p, const QRectF& box, const QColor& color);
/// A warning triangle with an exclamation mark in `box`.
void warningTriangle(QPainter* p, const QRectF& box, const QColor& color, const QColor& mark);
/// A cross (the banner's dismiss button) in a circle in `box`.
void closeButton(QPainter* p, const QRectF& box, const QColor& ring, const QColor& cross, bool hover);

}  // namespace mithnah::wall::ornament
