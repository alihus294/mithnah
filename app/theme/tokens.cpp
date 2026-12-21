#include "theme/tokens.h"

#include <algorithm>

namespace mithnah::theme {

namespace {

QColor rgba(int r, int g, int b, double a) {
    QColor c(r, g, b);
    c.setAlphaF(a);
    return c;
}

struct Temperature {
    const char* bgBase;
    const char* bgAlt;
    const char* bgInset;
    const char* accent;
    const char* accentBright;
    const char* accentText;        // B13: the accent as text (equals `accent` where that already reads)
    const char* accentBrightText;
    int ar, ag, ab;  // accent as RGB for the translucent tokens
    double glow;
    double hairline;
    double hairlineBright;
    double hairlineFaint;
};

// design.css [data-occasion=...]; backgrounds are oklch(0.24|0.27|0.20 ...) converted to sRGB.
constexpr Temperature kNormal{"#092520", "#0e2c27", "#021b17", "#d4a574", "#e6bc8e", "#d4a574", "#e6bc8e", 212, 165, 116, 0.22, 0.32, 0.60, 0.16};
constexpr Temperature kShahadah{"#321616", "#3b1c1c", "#250e0e", "#b25656", "#c77474", "#d98a8a", "#e6a6a6", 178, 86, 86, 0.22, 0.32, 0.60, 0.16};
constexpr Temperature kWiladah{"#281e06", "#302409", "#1d1502", "#3dd47a", "#6ee39c", "#3dd47a", "#6ee39c", 61, 212, 122, 0.32, 0.40, 0.68, 0.18};
constexpr Temperature kEid{"#0b2516", "#0f2e1b", "#051b0e", "#e6b84a", "#f0ca70", "#e6b84a", "#f0ca70", 230, 184, 74, 0.22, 0.34, 0.60, 0.16};

Palette build(const Temperature& t) {
    Palette p;
    p.bgBase = QColor(QLatin1String(t.bgBase));
    p.bgAlt = QColor(QLatin1String(t.bgAlt));
    p.bgInset = QColor(QLatin1String(t.bgInset));
    // surface and raised are the oklch(0.30|0.34 ...) teal steps of the base theme; they stay teal in every occasion
    // (only the base, accent and hairlines change temperature), as in the old CSS.
    p.bgSurface = QColor(QStringLiteral("#17342e"));
    p.bgRaised = QColor(QStringLiteral("#233e39"));
    p.textPrimary = QColor(QStringLiteral("#f5ecd2"));
    p.textSecondary = QColor(QStringLiteral("#d6cdb2"));
    p.textMuted = QColor(QStringLiteral("#b8c2b8"));
    p.textFaint = QColor(QStringLiteral("#a0aaa4"));
    p.primary = QColor(QStringLiteral("#4ec1b6"));
    p.primaryDim = QColor(QStringLiteral("#2d8a82"));
    p.primaryDeep = QColor(QStringLiteral("#195851"));
    p.accent = QColor(QLatin1String(t.accent));
    p.accentBright = QColor(QLatin1String(t.accentBright));
    p.accentText = QColor(QLatin1String(t.accentText));
    p.accentBrightText = QColor(QLatin1String(t.accentBrightText));
    // row 25: one pair for all four looks: the normal look's accentBright and accent (kNormal), whatever the occasion
    p.noticeText = QColor(QLatin1String(kNormal.accentBright));
    p.noticeFill = QColor(QLatin1String(kNormal.accent));
    p.accentGlow = rgba(t.ar, t.ag, t.ab, t.glow);
    p.hairline = rgba(t.ar, t.ag, t.ab, t.hairline);
    p.hairlineBright = rgba(t.ar, t.ag, t.ab, t.hairlineBright);
    p.hairlineFaint = rgba(t.ar, t.ag, t.ab, t.hairlineFaint);
    p.divider = rgba(245, 236, 210, 0.10);
    p.danger = QColor(QStringLiteral("#b8443f"));
    p.dangerText = QColor(QStringLiteral("#f4b9b4"));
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
    static const Palette normal = build(kNormal);
    static const Palette shahadah = build(kShahadah);
    static const Palette wiladah = build(kWiladah);
    static const Palette eid = build(kEid);
    switch (occasion) {
        case Occasion::Shahadah: return shahadah;
        case Occasion::Wiladah: return wiladah;
        case Occasion::Eid: return eid;
        case Occasion::Normal: break;
    }
    return normal;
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
