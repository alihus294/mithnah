// The painted plates behind the wall's text (ruling 887), as Qt resources. One decode and one smooth scale give the pixmap of a look at a
// window size; the decoded plate is freed before the function returns, and the caller keeps only the result (WallPainter's background).
#pragma once

#include <QPixmap>
#include <QSize>

#include "wall/wall_looks.h"

namespace mithnah::wall {

/// The one dark colour nearest a look's plate: under the plate, and in its place without its file.
QColor plateGround(Look look);

/// The plate of `look` covering `window` (plateSource), exactly `window` pixels. Without its file: the look's dark ground colour, never a null
/// pixmap for a non-empty size, so the words stay readable.
QPixmap platePixmap(Look look, const QSize& window);

}  // namespace mithnah::wall
