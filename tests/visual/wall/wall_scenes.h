// The scenes of the wall's golden screenshots and the overflow matrix: a fixed instant, config and look per scene, rendered offscreen by the
// same WallPainter the widget uses. Dates are pinned (and checked by the tests) so a change in content/data/events.json fails loudly.
#pragma once

#include <QImage>
#include <QPair>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>

#include "wall/wall_painter.h"
#include "wall/wall_state.h"

namespace wallscenes {

using namespace mithnah;

struct Scene {
    QString name;
    wall::WallState state;
    double textScale = 1.25;
    bool banner = false;      ///< the state's announcement is on the wall
    bool logo = false;
    int page = 0;
    QVector<QSize> sizes;     ///< the sizes of its goldens
};

/// The six pictures the owner approved (2026-12-24): day, maghrib, night, mourning, notice, salawat, at the same instants.
QVector<Scene> approvedScenes();
/// Every state the approved pictures do not show: the notices, no times, the logo, long texts, text sizes, windows.
QVector<Scene> extraScenes();
QVector<Scene> allScenes();

QImage testLogo();

/// What a render drew, for the tests that look further than the overflow list: the layout it used and the ink of every text (WallPainter::inks()).
struct Drawn {
    wall::WallLayout layout;
    QVector<QPair<QString, QRectF>> inks;
};

/// Renders `scene` at `size`, with the «القائمة» label on top as the window stacks it (shell::paintMenuLabel at shell::menuPillRect). `flat`: on the look's
/// one ground colour instead of its painted plate, which is what the goldens keep (the plates are files of their own, and 1 MB in every picture).
/// `overflows` (if given) receives what WallPainter::overflows() found; `drawn` (if given) the layout and the inks.
QImage render(const Scene& scene, const QSize& size, bool flat, QStringList* overflows = nullptr, Drawn* drawn = nullptr);

}  // namespace wallscenes
