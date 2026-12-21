// Theme tokens (work order 4-1; spec-renderer-1 "CSS and design", DIRECTOR-VERDICT "Zoom levels: replaced by one text-size setting").
// ONE source of truth for colours, spacing, radii and the text-size scale: no widget hard-codes a colour or a pixel size. The old CSS had
// the same token twice with different values and ~190 hard-coded golds; here a colour is a field of Palette and nothing else.
//
// Colour values come from the old build-output/vendor/mithnah-design.css: the dark teal base, ivory text, turquoise primary and, per
// occasion, the background temperature and the accent (the [data-occasion] blocks; the oklch backgrounds were converted to sRGB once,
// the hex values below are those results). The light theme is dropped (never reachable in the old app).
//
// Sizes: a design size is written in pixels of a 1920x1080 wall. `Metrics` turns it into real pixels for the actual window
// (unit = min(w/1920, h/1080)) and the operator's text size ("normal" | "large" | "x-large", config textSize). Only text sizes are
// multiplied by the text scale; spacing and radii follow the screen unit alone.
#pragma once

#include <QColor>
#include <QSize>
#include <QString>

namespace mithnah::theme {

/// Family names of the two bundled fonts (app/fonts). The font loader checks that the files it loads carry exactly these names.
inline constexpr char kUiFamily[] = "Noto Naskh Arabic";
inline constexpr char kReadingFamily[] = "Scheherazade New";

enum class Occasion { Normal, Shahadah, Wiladah, Eid };

/// "normal", "shahadah", "wiladah", "eid" (the config's occasionOverride values and the event kinds the wall maps).
const char* occasionName(Occasion occasion);
/// Unknown names, "auto" and "" give Normal.
Occasion parseOccasion(const QString& name);

struct Palette {
    QColor bgBase, bgAlt, bgInset, bgSurface, bgRaised;
    QColor textPrimary, textSecondary, textMuted, textFaint;
    QColor primary, primaryDim, primaryDeep;
    QColor accent, accentBright, accentGlow;
    /// B13: the accent as TEXT on a dark surface. `accent` / `accentBright` stay the ornaments' colours (lines, stars, fills); text that has to be read takes these. They
    /// equal the ornament colours in the normal, wiladah and eid looks, and are lifted in the shahadah look (#d98a8a / #e6a6a6; the accents there gave 2.57:1 and 3.65:1
    /// on the next prayer's cell). `accentText` reads 4.5:1 on bgBase, bgSurface at 60 % and bgRaised at 85 %; `accentBrightText` also on the wall's gradient under the halo.
    QColor accentText, accentBrightText;
    /// Row 25: the notice's warning colour, FIXED: the same in all four looks, it does not follow the occasion (on a shahadah day the occasion's bright accent sits 1.57:1
    /// from the danger red). `noticeText` is the normal look's accentBright (text, the triangle's fill), `noticeFill` its accent (the row's band at 0.28, the pin).
    QColor noticeText, noticeFill;
    QColor hairline, hairlineBright, hairlineFaint, divider;
    QColor danger, dangerText;
    QColor scrim;  ///< behind a dialog
};

/// The palette of an occasion. Always valid colours.
const Palette& paletteFor(Occasion occasion);

/// The one text-size scale: config textSize -> factor. Unknown values give the default ("large").
double textScaleFactor(const QString& textSize);
inline constexpr double kMinTextScale = 1.0;
inline constexpr double kMaxTextScale = 1.5;

/// Spacing and radius tokens in design pixels (1920x1080).
namespace space {
inline constexpr int k1 = 4, k2 = 8, k3 = 12, k4 = 16, k5 = 24, k6 = 32, k7 = 48, k8 = 64, k9 = 96;
}
namespace radius {
inline constexpr int kSm = 8, kMd = 12, kLg = 18, kXl = 24;
}

/// Design sizes of the text roles (pixels on a 1920x1080 wall, before the text scale).
namespace type {
inline constexpr double kBody = 40;       ///< buttons, dialog text
inline constexpr double kSmall = 30;      ///< hints, support code
inline constexpr double kTitle = 56;      ///< dialog titles
inline constexpr double kHeading = 72;
inline constexpr double kDuaText = 96;    ///< default dua size at scale 1.0 (old clamp(64px, min(5.8vw, 9.5vh), 140px) at 1080p ~ 96 px)
}

class Metrics {
public:
    Metrics() = default;
    explicit Metrics(QSize window, double textScale = 1.0);

    /// min(w/1920, h/1080), kept in [0.4, 3.0] so a tiny or huge window cannot produce unreadable or absurd sizes.
    double unit() const { return unit_; }
    double textScale() const { return textScale_; }
    /// A design size to device pixels, no text scale (spacing, radii, chrome).
    double px(double designPx) const { return designPx * unit_; }
    /// A text design size to device pixels (screen unit x text scale).
    double textPx(double designPx) const { return designPx * unit_ * textScale_; }

private:
    double unit_ = 1.0;
    double textScale_ = 1.0;
};

}  // namespace mithnah::theme
