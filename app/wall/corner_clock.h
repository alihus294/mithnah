// The time in the corner of the screens that are not the wall (the dua pages, the rakah counter): the clock as the wall writes it (wallTimeText:
// no leading zero, no ص / م), bold, one tick at each new minute. Nothing is shown when there is no time to trust (the wall shows none then).
#pragma once

#include <QColor>
#include <QObject>
#include <QRectF>
#include <QString>
#include <QTimer>

#include <functional>

#include "common/clock.h"
#include "time/time_source.h"

class QPainter;

namespace mithnah::wall {

class CornerClock : public QObject {
public:
    /// `tick`: repaint the screen, at each new minute.
    explicit CornerClock(std::function<void()> tick);

    /// `clock`: the time as the wall shows it; `trust` may be empty (the clock is trusted then).
    void feed(const common::Clock* clock, std::function<bool()> twelveHour, std::function<time::TimeTrust()> trust);
    /// "٧:٣٠"; empty when there is nothing to show (not fed, or the clock is not set).
    QString text() const;
    /// Draws text() from the left edge of `box`, centred on its height.
    void paint(QPainter* p, const QRectF& box, int pixelSize, const QColor& color) const;

private:
    void arm();

    std::function<void()> tick_;
    const common::Clock* clock_ = nullptr;
    std::function<bool()> twelveHour_;
    std::function<time::TimeTrust()> trust_;
    QTimer timer_;
};

}  // namespace mithnah::wall
