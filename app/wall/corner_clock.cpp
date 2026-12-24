#include "wall/corner_clock.h"

#include <QPainter>

#include <algorithm>
#include <cstdint>
#include <utility>

#include "common/civil_date.h"
#include "text/text_style.h"
#include "text/text_layout.h"
#include "wall/wall_format.h"

namespace mithnah::wall {

CornerClock::CornerClock(std::function<void()> tick) : tick_(std::move(tick)) {
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::PreciseTimer);
    connect(&timer_, &QTimer::timeout, this, [this] {
        arm();
        tick_();
    });
}

void CornerClock::feed(const common::Clock* clock, std::function<bool()> twelveHour, std::function<time::TimeTrust()> trust) {
    clock_ = clock;
    twelveHour_ = std::move(twelveHour);
    trust_ = std::move(trust);
    arm();
    tick_();
}

void CornerClock::arm() {
    if (!clock_) return;
    const common::CivilDateTime now = clock_->osWallFields();
    const std::int64_t left = static_cast<std::int64_t>(common::kMsPerMinute) - (static_cast<std::int64_t>(now.second) * 1000 + now.millisecond);
    timer_.start(static_cast<int>(std::max<std::int64_t>(1, left)));
}

QString CornerClock::text() const {
    if (!clock_ || (trust_ && trust_() == time::TimeTrust::Unset)) return QString();
    const common::CivilDateTime now = clock_->osWallFields();
    return wallTimeText(now.hour, now.minute, twelveHour_ && twelveHour_());
}

void CornerClock::paint(QPainter* p, const QRectF& box, int pixelSize, const QColor& color) const {
    const QString now = text();
    if (now.isEmpty()) return;
    text::TextStyle st = text::uiStyle(pixelSize, color);
    st.weight = QFont::Bold;
    st.align = Qt::AlignLeft;
    const text::LaidText t = text::layoutText(now, st, box.width(), 1);
    t.paint(p, QPointF(box.left(), box.center().y() - t.height() / 2));
}

}  // namespace mithnah::wall
