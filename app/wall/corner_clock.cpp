#include "wall/corner_clock.h"

#include <QPainter>

#include <algorithm>
#include <cstdint>
#include <utility>

#include "common/civil_date.h"
#include "shell/paint_util.h"
#include "text/text_layout.h"
#include "text/text_style.h"
#include "wall/wall_format.h"

namespace mithnah::wall {

namespace {
// design sizes (1920x1080); the clock follows the screen, not the text-size setting, so that it stays inside the band above the pages
constexpr double kClockPx = 100;
constexpr double kClockLeft = 40, kClockWidth = 340, kClockHeight = 168;
/// It looks again at least this often, so that a clock set by hand, or a PC that slept, is right within seconds; it repaints only for a new text.
constexpr std::int64_t kLookMs = 5000;
}  // namespace

CornerClock::CornerClock(std::function<void()> tick) : tick_(std::move(tick)) {
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, [this] {
        arm();
        const QString now = text();
        if (now == shown_) return;
        shown_ = now;
        tick_();
    });
}

void CornerClock::feed(const common::Clock* clock, std::function<bool()> twelveHour, std::function<time::TimeTrust()> trust) {
    clock_ = clock;
    twelveHour_ = std::move(twelveHour);
    trust_ = std::move(trust);
    shown_ = text();
    arm();
    tick_();
}

void CornerClock::arm() {
    if (!clock_) return;
    const common::CivilDateTime now = clock_->osWallFields();
    const std::int64_t left = static_cast<std::int64_t>(common::kMsPerMinute) - (static_cast<std::int64_t>(now.second) * 1000 + now.millisecond);
    timer_.start(static_cast<int>(std::max<std::int64_t>(1, std::min(left, kLookMs))));
}

QString CornerClock::text() const {
    if (!clock_ || (trust_ && trust_() == time::TimeTrust::Unset)) return QString();
    const common::CivilDateTime now = clock_->osWallFields();
    return wallTimeText(now.hour, now.minute, twelveHour_ && twelveHour_());
}

void CornerClock::paint(QPainter* p, const theme::Metrics& m, const QColor& color) const {
    const QString now = text();
    if (now.isEmpty()) return;
    text::TextStyle st = text::uiStyle(static_cast<int>(m.px(kClockPx)), color);
    st.weight = text::kStrong;
    st.align = Qt::AlignLeft;
    const int colon = now.indexOf(QLatin1Char(':'));
    const text::LaidText hours = text::layoutText(now.left(colon), st, m.px(kClockWidth), 1);
    const text::LaidText minutes = text::layoutText(now.mid(colon + 1), st, m.px(kClockWidth), 1);
    const double left = m.px(kClockLeft), top = (m.px(kClockHeight) - hours.height()) / 2;
    hours.paint(p, QPointF(left, top));
    const double colonLeft = left + hours.lineInset(0) + hours.lineWidth(0);
    shell::paintColon(p, colonLeft, top + hours.geometry().baseline(), st.pixelSize, color);
    minutes.paint(p, QPointF(colonLeft + shell::kColonEm * st.pixelSize - minutes.lineInset(0), top));
}

}  // namespace mithnah::wall
