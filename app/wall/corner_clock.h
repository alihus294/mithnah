// The time in the corner of the screens that are not the wall (the dua pages, the rakah counter): the clock as the wall writes it (wallTimeText:
// no leading zero, no ص / م), bold, one repaint at each new minute. Nothing is shown when there is no time to trust (the wall shows none then).
#pragma once

#include <QColor>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>

#include "common/clock.h"
#include "theme/tokens.h"
#include "time/time_source.h"

class QPainter;

namespace mithnah::wall {

class CornerClock : public QObject {
public:
    /// `tick`: repaint the screen, when what the clock says has changed.
    explicit CornerClock(std::function<void()> tick);

    /// `clock`: the time as the wall shows it; `trust` may be empty (the clock is trusted then).
    void feed(const common::Clock* clock, std::function<bool()> twelveHour, std::function<time::TimeTrust()> trust);
    /// "٧:٣٠"; empty when there is nothing to show (not fed, or the clock is not set).
    QString text() const;
    /// Draws text() in the screen's top left corner.
    void paint(QPainter* p, const theme::Metrics& m, const QColor& color) const;

private:
    void arm();

    std::function<void()> tick_;
    const common::Clock* clock_ = nullptr;
    std::function<bool()> twelveHour_;
    std::function<time::TimeTrust()> trust_;
    QTimer timer_;
    QString shown_;   ///< text() at the last tick
};

}  // namespace mithnah::wall
