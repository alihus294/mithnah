#include "text/fit.h"

#include <algorithm>

namespace mithnah::text {

namespace {
bool fitsAt(const QString& text, TextStyle& style, int px, const QSizeF& box, int maxLines, int* lines) {
    style.pixelSize = px;
    const LaidText t = layoutText(text, style, box.width());
    *lines = t.lineCount();
    if (t.lineCount() == 0) return true;
    if (maxLines > 0 && t.lineCount() > maxLines) return false;
    if (t.height() > box.height()) return false;
    for (int i = 0; i < t.lineCount(); ++i)
        if (t.lineWidth(i) > box.width() + 0.5) return false;
    return true;
}
}  // namespace

FitResult fitToBox(const QString& text, TextStyle style, const QSizeF& box, int minPx, int maxPx, int maxLines) {
    FitResult r;
    minPx = std::max(1, minPx);
    maxPx = std::max(minPx, maxPx);
    int lines = 0;
    if (!fitsAt(text, style, minPx, box, maxLines, &lines)) {
        r.pixelSize = minPx;
        r.fits = false;
        r.lines = lines;
        return r;
    }
    int lo = minPx, hi = maxPx;  // invariant: lo fits
    int loLines = lines;
    while (lo < hi) {
        const int mid = lo + (hi - lo + 1) / 2;
        if (fitsAt(text, style, mid, box, maxLines, &lines)) {
            lo = mid;
            loLines = lines;
        } else {
            hi = mid - 1;
        }
    }
    r.pixelSize = lo;
    r.fits = true;
    r.lines = loLines;
    return r;
}

}  // namespace mithnah::text
