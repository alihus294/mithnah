// The current look of the wall: the occasion and the text scale, in one place, with one change signal. The shell feeds it from the config
// (occasionOverride, textSize) and the wall feeds it the occasion of today's event when the override is "auto" (work order 4-2).
// Every widget reads palette()/metrics() when it paints and repaints on `changed()`; none keeps its own copy of a colour.
#pragma once

#include <QObject>
#include <QSize>
#include <QString>

#include "theme/tokens.h"

namespace mithnah::theme {

class ThemeController : public QObject {
    Q_OBJECT
public:
    explicit ThemeController(QObject* parent = nullptr) : QObject(parent) {}

    Occasion occasion() const;
    const Palette& palette() const { return paletteFor(occasion()); }
    const QString& textSize() const { return textSize_; }
    double textScale() const { return textScaleFactor(textSize_); }
    Metrics metrics(QSize window) const { return Metrics(window, textScale()); }

    /// config occasionOverride: "auto" or an occasion name (anything else counts as "auto").
    void setOverride(const QString& occasionOverride);
    /// The occasion of today's event, used while the override is "auto" (the wall calls it; Normal when there is none).
    void setAutoOccasion(Occasion occasion);
    /// config textSize: "normal" | "large" | "x-large" (anything else counts as "large").
    void setTextSize(const QString& textSize);

signals:
    /// The occasion or the text scale changed (not emitted for a no-op).
    void changed();

private:
    bool autoMode_ = true;
    Occasion override_ = Occasion::Normal;
    Occasion auto_ = Occasion::Normal;
    QString textSize_ = QStringLiteral("large");
};

}  // namespace mithnah::theme
