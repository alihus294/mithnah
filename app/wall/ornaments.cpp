#include "wall/ornaments.h"

#include <QLinearGradient>
#include <QPainterPath>
#include <QPolygonF>

#include <cmath>

namespace mithnah::wall::ornament {

namespace {
constexpr double kPi = 3.14159265358979323846;   // M_PI is not defined by MinGW's <cmath> under strict -std=c++17

QPolygonF square(const QPointF& c, double r, double degrees) {
    QPolygonF poly;
    for (int k = 0; k < 4; ++k) {
        const double a = (degrees + k * 90.0) * kPi / 180.0;
        poly << QPointF(c.x() + r * std::cos(a), c.y() + r * std::sin(a));
    }
    return poly;
}
}  // namespace

void star(QPainter* p, const QRectF& box, const QColor& color) {
    const double r = std::min(box.width(), box.height()) / 2.0;
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(Qt::NoPen);
    p->setBrush(color);
    p->drawPolygon(square(box.center(), r, 45));
    p->drawPolygon(square(box.center(), r, 0));
    p->restore();
}

void starOutline(QPainter* p, const QPointF& c, double r) {
    p->drawPolygon(square(c, r, 45));
    p->drawPolygon(square(c, r, 0));
}

void corner(QPainter* p, const QRectF& box, int quadrant, const QColor& line, const QColor& fill) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->translate(box.center());
    // motif drawn for the top-left corner of a unit square, then turned
    const double angles[4] = {0, 90, 270, 180};
    p->rotate(angles[quadrant & 3]);
    const double s = std::min(box.width(), box.height());
    p->translate(-s / 2, -s / 2);
    p->scale(s, s);
    QPen pen(line);
    pen.setWidthF(1.6 / s);
    pen.setCosmetic(false);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    p->drawArc(QRectF(-0.95, -0.95, 1.9, 1.9), 270 * 16, 90 * 16);
    p->drawArc(QRectF(-0.62, -0.62, 1.24, 1.24), 270 * 16, 90 * 16);
    p->drawLine(QPointF(0.0, 0.95), QPointF(0.0, 0.55));
    p->drawLine(QPointF(0.95, 0.0), QPointF(0.55, 0.0));
    p->setPen(Qt::NoPen);
    p->setBrush(fill);
    p->drawPolygon(square(QPointF(0.2, 0.2), 0.17, 45));
    p->drawPolygon(square(QPointF(0.2, 0.2), 0.17, 0));
    p->restore();
}

void mihrab(QPainter* p, const QRectF& box, const QColor& line) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setBrush(Qt::NoBrush);
    for (int i = 0; i < 2; ++i) {
        const double inset = i * box.width() * 0.045;
        const QRectF r = box.adjusted(inset, inset, -inset, 0);
        const double spring = r.top() + r.height() * 0.38;   // where the straight sides turn into the arch
        QPainterPath path;
        path.moveTo(r.left(), r.bottom());
        path.lineTo(r.left(), spring);
        path.cubicTo(QPointF(r.left(), spring - r.height() * 0.16), QPointF(r.center().x() - r.width() * 0.2, r.top() + r.height() * 0.1),
                     QPointF(r.center().x(), r.top()));
        path.cubicTo(QPointF(r.center().x() + r.width() * 0.2, r.top() + r.height() * 0.1), QPointF(r.right(), spring - r.height() * 0.16),
                     QPointF(r.right(), spring));
        path.lineTo(r.right(), r.bottom());
        QPen pen(line);
        pen.setWidthF(i == 0 ? 2.0 : 1.2);
        p->setPen(pen);
        p->drawPath(path);
    }
    p->restore();
}

void tileBand(QPainter* p, const QRectF& box, const QColor& color) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(Qt::NoPen);
    p->setBrush(color);
    const double d = box.height();
    const int n = std::max(1, static_cast<int>(box.width() / (d * 1.6)));
    const double step = box.width() / n;
    for (int i = 0; i < n; ++i) {
        const QPointF c(box.left() + step * (i + 0.5), box.center().y());
        QPolygonF dia;
        dia << QPointF(c.x(), c.y() - d / 2) << QPointF(c.x() + d / 2, c.y()) << QPointF(c.x(), c.y() + d / 2) << QPointF(c.x() - d / 2, c.y());
        p->drawPolygon(dia);
    }
    p->restore();
}

void fadingRule(QPainter* p, const QRectF& box, const QColor& color, bool fadeRight) {
    QColor clear = color;
    clear.setAlpha(0);
    QLinearGradient g(box.left(), 0, box.right(), 0);
    g.setColorAt(0, fadeRight ? color : clear);
    g.setColorAt(1, fadeRight ? clear : color);
    p->fillRect(box, g);
}

void pin(QPainter* p, const QRectF& box, const QColor& color) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    const double r = box.width() * 0.5;
    const QPointF c(box.center().x(), box.top() + r);
    QPainterPath path;
    path.moveTo(box.center().x(), box.bottom());
    path.cubicTo(QPointF(box.left() - r * 0.05, box.top() + box.height() * 0.62), QPointF(box.left(), c.y() + r * 0.2), QPointF(box.left(), c.y()));
    path.arcTo(QRectF(box.left(), box.top(), 2 * r, 2 * r), 180, -180);
    path.cubicTo(QPointF(box.right(), c.y() + r * 0.2), QPointF(box.right() + r * 0.05, box.top() + box.height() * 0.62), QPointF(box.center().x(), box.bottom()));
    p->setPen(Qt::NoPen);
    p->setBrush(color);
    p->drawPath(path);
    p->setBrush(QColor(0, 0, 0, 120));
    p->drawEllipse(c, r * 0.38, r * 0.38);
    p->restore();
}

void warningTriangle(QPainter* p, const QRectF& box, const QColor& color, const QColor& mark) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    QPolygonF tri;
    tri << QPointF(box.center().x(), box.top()) << QPointF(box.right(), box.bottom()) << QPointF(box.left(), box.bottom());
    p->setPen(Qt::NoPen);
    p->setBrush(color);
    p->drawPolygon(tri);
    p->setBrush(mark);
    const double w = box.width() * 0.1;
    p->drawRoundedRect(QRectF(box.center().x() - w / 2, box.top() + box.height() * 0.35, w, box.height() * 0.32), w / 2, w / 2);
    p->drawEllipse(QPointF(box.center().x(), box.top() + box.height() * 0.8), w * 0.62, w * 0.62);
    p->restore();
}

void closeButton(QPainter* p, const QRectF& box, const QColor& ring, const QColor& cross, bool hover) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    const double d = std::min(box.width(), box.height()) * 0.62;
    const QRectF c(box.center().x() - d / 2, box.center().y() - d / 2, d, d);
    QPen pen(ring);
    pen.setWidthF(std::max(1.5, d * 0.05));
    p->setPen(pen);
    QColor fill = ring;
    fill.setAlpha(hover ? 70 : 28);
    p->setBrush(fill);
    p->drawEllipse(c);
    QPen cp(cross);
    cp.setWidthF(std::max(2.0, d * 0.09));
    cp.setCapStyle(Qt::RoundCap);
    p->setPen(cp);
    const double a = d * 0.2;
    p->drawLine(QPointF(c.center().x() - a, c.center().y() - a), QPointF(c.center().x() + a, c.center().y() + a));
    p->drawLine(QPointF(c.center().x() + a, c.center().y() - a), QPointF(c.center().x() - a, c.center().y() + a));
    p->restore();
}

}  // namespace mithnah::wall::ornament
