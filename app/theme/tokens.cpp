#include "theme/tokens.h"

#include <algorithm>

namespace mithnah::theme {

namespace {

QColor rgba(int r, int g, int b, double a) {
    QColor c(r, g, b);
    c.setAlphaF(a);
    return c;
}

/// The colours of the approved wall (ruling 887) as every other screen uses them: a plain dark ground with a few calm lighter steps, and three text
/// colours: ink (read first), soft (the supporting words) and highlight (headings, the focused thing). The grounds are those of the wall's plates
/// (wall_plates.cpp plateGround) and the text colours those of wall_looks.cpp wallPalette, day and mourning; test_app_theme holds them together by value.
/// Every text colour reads at 7:1 or more on every ground it is drawn on.
struct Temperature {
    const char* bgBase;
    const char* bgAlt;
    const char* bgInset;
    const char* bgSurface;    ///< a field or a button at rest
    const char* bgRaised;     ///< a dialog, a list
    const char* primaryDeep;  ///< the focused row
    const char* primaryDim;   ///< a selected button, the selection in a field
    const char* ink;
    const char* soft;
    const char* faint;        ///< a control that does nothing now
    const char* highlight;
};

constexpr Temperature kDay{"#032218", "#07291d", "#021a12", "#0d3325", "#113829", "#143a2a", "#153e2d", "#fbf4e4", "#cfdccd", "#bbcbbd", "#ffdf9c"};
constexpr Temperature kMourning{"#101010", "#151515", "#0a0a0a", "#1b1b1b", "#222222", "#262626", "#2c2c2c", "#dedbd4", "#bcb9b2", "#bbb8b1", "#fffaf0"};

QColor hex(const char* value) { return QColor(QLatin1String(value)); }
QColor faded(const QColor& c, double a) { return rgba(c.red(), c.green(), c.blue(), a); }

Palette build(const Temperature& t) {
    Palette p;
    p.bgBase = hex(t.bgBase);
    p.bgAlt = hex(t.bgAlt);
    p.bgInset = hex(t.bgInset);
    p.bgSurface = hex(t.bgSurface);
    p.bgRaised = hex(t.bgRaised);
    p.textPrimary = hex(t.ink);
    p.textSecondary = hex(t.soft);
    p.textMuted = hex(t.soft);
    p.textFaint = hex(t.faint);
    p.primary = hex(t.soft);
    p.primaryDim = hex(t.primaryDim);
    p.primaryDeep = hex(t.primaryDeep);
    p.accent = hex(t.highlight);
    p.accentBright = p.accent;
    p.accentText = p.accent;
    p.accentBrightText = p.accent;
    // row 25: one pair for all four looks, whatever the occasion: the day look's highlight, and a warmer tone for the band under a notice
    p.noticeText = hex(kDay.highlight);
    p.noticeFill = hex("#d4a574");
    p.accentGlow = faded(p.accent, 0.22);
    p.hairline = faded(p.textPrimary, 0.18);
    p.hairlineBright = faded(p.textPrimary, 0.40);
    p.hairlineFaint = faded(p.textPrimary, 0.10);
    p.divider = faded(p.textPrimary, 0.10);
    p.danger = hex("#7a2420");   // dark enough that ink reads on it at 7:1; where danger has to be seen as a line, take dangerText
    p.dangerText = hex("#f4b9b4");
    p.scrim = rgba(0, 0, 0, 0.62);
    return p;
}

}  // namespace

const char* occasionName(Occasion occasion) {
    switch (occasion) {
        case Occasion::Normal: return "normal";
        case Occasion::Shahadah: return "shahadah";
        case Occasion::Wiladah: return "wiladah";
        case Occasion::Eid: return "eid";
    }
    return "normal";
}

Occasion parseOccasion(const QString& name) {
    if (name == QLatin1String("shahadah")) return Occasion::Shahadah;
    if (name == QLatin1String("wiladah")) return Occasion::Wiladah;
    if (name == QLatin1String("eid")) return Occasion::Eid;
    return Occasion::Normal;
}

const Palette& paletteFor(Occasion occasion) {
    // wiladah and eid wear the day look, as the wall does; only a martyrdom changes the colours
    static const Palette day = build(kDay);
    static const Palette mourning = build(kMourning);
    return occasion == Occasion::Shahadah ? mourning : day;
}

double textScaleFactor(const QString& textSize) {
    if (textSize == QLatin1String("normal")) return 1.0;
    if (textSize == QLatin1String("x-large")) return 1.5;
    return 1.25;  // "large" is the default (config defaultConfig)
}

Metrics::Metrics(QSize window, double textScale) {
    const double u = std::min(window.width() / 1920.0, window.height() / 1080.0);
    unit_ = std::max(0.4, std::min(3.0, u));
    textScale_ = std::max(kMinTextScale, std::min(kMaxTextScale, textScale));
}

}  // namespace mithnah::theme
