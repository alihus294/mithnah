// The scenes of the wall's golden screenshots and the overflow matrix: a fixed instant, config and look per scene, rendered offscreen by the
// same WallPainter the widget uses. Dates are pinned (and checked by the tests) so a change in content/data/events.json fails loudly.
#pragma once

#include <QImage>
#include <QPair>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>

#include "theme/tokens.h"
#include "wall/wall_painter.h"
#include "wall/wall_state.h"

namespace wallscenes {

using namespace mithnah;

struct Scene {
    QString name;
    wall::WallState state;
    double textScale = 1.25;
    bool banner = false;
    bool logo = false;
    double bannerPhase = 0.3;
    QSize goldenSize;   ///< extra scenes only: the size of its golden (default: by position, 1280x720, 1366x768, 1920x1080 in turn)
    bool phonePaired = true;   ///< false: no phone is paired (the clock-unset row then names F3 only)
    /// The owner's variants, drawn only by the compare sheets (M-G2 section 5; Q1 and Q5); no golden ever sets them.
    wall::WallPainter::ClockColon colon = wall::WallPainter::ClockColon::Plain;
    double clockMinDesignPx = 0;         ///< 0: the layout's constant (kClockMinDesignPx)
    double clockEmergencyDesignPx = 0;   ///< 0: the layout's constant (kClockEmergencyDesignPx)
};

/// The four occasion scenes of the order (normal, shahadah, wiladah, eid): same mosque, same 10:00 local time, different day.
QVector<Scene> occasionScenes();
/// Extra scenes that exercise the crowded and the empty states.
QVector<Scene> extraScenes();
/// All scenes with every combination of the sizes of the order.
QVector<QSize> goldenSizes();

QImage testLogo();

/// What a render drew, for the tests that look further than the overflow list: the layout it used and the ink of every text (WallPainter::inks()).
struct Drawn {
    wall::WallLayout layout;
    QVector<QPair<QString, QRectF>> inks;
};

/// Renders `scene` at `size`, with the «القائمة» pill on top in its faded look as the room sees it on an idle wall (shell::paintMenuPill at
/// shell::menuPillRect, M-G2 Phase 3). `overflows` (if given) receives what WallPainter::overflows() found; `drawn` (if given) the layout and the inks.
QImage render(const Scene& scene, const QSize& size, QStringList* overflows = nullptr, Drawn* drawn = nullptr);

}  // namespace wallscenes
