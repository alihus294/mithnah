#include "shell/placeholder_wall.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

#include <cmath>

#include "shell/paint_util.h"
#include "shell/strings_ar.h"
#include "text/arabic_digits.h"

namespace mithnah::shell {

namespace {
constexpr double kPi = 3.14159265358979323846;   // M_PI is not defined by MinGW's <cmath> under strict -std=c++17
}

PlaceholderWall::PlaceholderWall(theme::ThemeController* theme, const common::Clock* clock, QWidget* parent)
    : QWidget(parent), theme_(theme), clock_(clock) {
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::CoarseTimer);
    connect(&timer_, &QTimer::timeout, this, [this] {
        update();
        scheduleNextMinute();
    });
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });
    scheduleNextMinute();
}

QString PlaceholderWall::clockText() const {
    const common::CivilDateTime w = clock_->osWallFields();
    return text::arabicIndicPadded(w.hour, 2) + QStringLiteral(":") + text::arabicIndicPadded(w.minute, 2);
}

void PlaceholderWall::scheduleNextMinute() {
    const common::CivilDateTime w = clock_->osWallFields();
    const int msToNext = (60 - w.second) * 1000 - 0;  // wall-clock fields: the next minute starts when seconds reach 60
    timer_.start(std::max(250, msToNext));
}

void PlaceholderWall::resizeEvent(QResizeEvent*) { background_ = QPixmap(); }

void PlaceholderWall::ensureBackground() {
    const theme::Palette& pal = theme_->palette();
    const QString key = QStringLiteral("%1x%2/%3").arg(width()).arg(height()).arg(pal.bgBase.name());
    if (!background_.isNull() && key == backgroundKey_) return;
    background_ = QPixmap(size());
    QPainter p(&background_);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient g(0, 0, 0, height());
    g.setColorAt(0, pal.bgAlt);
    g.setColorAt(1, pal.bgInset);
    p.fillRect(rect(), g);
    // eight-pointed star lattice (two squares), hairline gold: the old StarPatternBg, once per size
    const double cell = std::max(48.0, std::min(width(), height()) / 9.0);
    p.setPen(QPen(pal.hairlineFaint, std::max(1.0, cell / 48.0)));
    p.setBrush(Qt::NoBrush);
    const double r = cell * 0.38;
    for (double cy = cell / 2; cy < height() + cell; cy += cell) {
        for (double cx = cell / 2; cx < width() + cell; cx += cell) {
            QPainterPath path;
            for (int sq = 0; sq < 2; ++sq) {
                for (int k = 0; k < 4; ++k) {
                    const double a = (k * 90 + sq * 45 + 45) * kPi / 180.0;
                    const QPointF pt(cx + r * std::cos(a) * 1.414, cy + r * std::sin(a) * 1.414);
                    if (k == 0) path.moveTo(pt);
                    else path.lineTo(pt);
                }
                path.closeSubpath();
            }
            p.drawPath(path);
        }
    }
    background_.setDevicePixelRatio(1.0);
    backgroundKey_ = key;
}

void PlaceholderWall::paintEvent(QPaintEvent*) {
    ensureBackground();
    const theme::Palette& pal = theme_->palette();
    const theme::Metrics m = theme_->metrics(size());
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.drawPixmap(0, 0, background_);
    const QRectF card(width() * 0.15, height() * 0.2, width() * 0.7, height() * 0.6);
    p.setPen(QPen(pal.hairlineBright, 2));
    p.setBrush(QColor(pal.bgBase.red(), pal.bgBase.green(), pal.bgBase.blue(), 215));
    p.drawRoundedRect(card, m.px(theme::radius::kXl), m.px(theme::radius::kXl));
    text::TextStyle name = text::uiStyle(static_cast<int>(m.textPx(theme::type::kHeading)), pal.accentBright);
    drawCentered(&p, strings::placeholderTitle(), name, QRectF(card.left(), card.top() + card.height() * 0.08, card.width(), card.height() * 0.3));
    text::TextStyle clock = text::uiStyle(static_cast<int>(m.textPx(theme::type::kHeading * 2.2)), pal.textPrimary);
    drawCentered(&p, clockText(), clock, QRectF(card.left(), card.top() + card.height() * 0.4, card.width(), card.height() * 0.5));
}

}  // namespace mithnah::shell
