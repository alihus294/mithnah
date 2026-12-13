// The scenes of the wall's golden screenshots and the overflow matrix: a fixed instant, config and look per scene, rendered offscreen by the
// same WallPainter the widget uses. Dates are pinned (and checked by the tests) so a change in content/data/events.json fails loudly.
#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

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
};

/// The four occasion scenes of the order (normal, shahadah, wiladah, eid): same mosque, same 10:00 local time, different day.
QVector<Scene> occasionScenes();
/// Extra scenes that exercise the crowded and the empty states.
QVector<Scene> extraScenes();
/// All scenes with every combination of the sizes of the order.
QVector<QSize> goldenSizes();

QImage testLogo();
/// Renders `scene` at `size`. `overflows` (if given) receives what WallPainter::overflows() found.
QImage render(const Scene& scene, const QSize& size, QStringList* overflows = nullptr);

}  // namespace wallscenes
