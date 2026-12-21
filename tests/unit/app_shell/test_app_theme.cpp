#include <QtTest>

#include <cmath>

#include "theme/theme_controller.h"
#include "theme/tokens.h"

using namespace mithnah::theme;

namespace {

const Occasion kLooks[] = {Occasion::Normal, Occasion::Shahadah, Occasion::Wiladah, Occasion::Eid};

double luminance(const QColor& c) {
    auto f = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
}
double ratio(const QColor& a, const QColor& b) {
    const double l1 = std::max(luminance(a), luminance(b)), l2 = std::min(luminance(a), luminance(b));
    return (l1 + 0.05) / (l2 + 0.05);
}
/// `top` at opacity `a` over the opaque `under` (what the painter's alpha blend gives).
QColor over(const QColor& top, double a, const QColor& under) {
    auto mix = [&](double t, double u) { return t * a + u * (1 - a); };
    return QColor::fromRgbF(mix(top.redF(), under.redF()), mix(top.greenF(), under.greenF()), mix(top.blueF(), under.blueF()));
}

}  // namespace

class TestTheme : public QObject {
    Q_OBJECT
private slots:
    void occasionNamesRoundTrip() {
        for (Occasion o : {Occasion::Normal, Occasion::Shahadah, Occasion::Wiladah, Occasion::Eid})
            QCOMPARE(parseOccasion(QString::fromLatin1(occasionName(o))), o);
        QCOMPARE(parseOccasion(QStringLiteral("auto")), Occasion::Normal);
        QCOMPARE(parseOccasion(QString()), Occasion::Normal);
        QCOMPARE(parseOccasion(QStringLiteral("significant")), Occasion::Normal);
    }

    void everyOccasionHasAnAccentAndOwnTemperature() {
        QSet<QRgb> bases, accents;
        for (Occasion o : {Occasion::Normal, Occasion::Shahadah, Occasion::Wiladah, Occasion::Eid}) {
            const Palette& p = paletteFor(o);
            for (const QColor* c : {&p.bgBase, &p.bgAlt, &p.bgInset, &p.bgSurface, &p.bgRaised, &p.textPrimary, &p.primary, &p.accent, &p.accentBright,
                                    &p.accentGlow, &p.hairline, &p.danger, &p.dangerText, &p.scrim, &p.accentText, &p.accentBrightText, &p.noticeText, &p.noticeFill})
                QVERIFY(c->isValid());
            bases.insert(p.bgBase.rgb());
            accents.insert(p.accent.rgb());
        }
        QCOMPARE(bases.size(), 4);
        QCOMPARE(accents.size(), 4);
        // values of design.css [data-occasion] accents
        QCOMPARE(paletteFor(Occasion::Normal).accent.name(), QStringLiteral("#d4a574"));
        QCOMPARE(paletteFor(Occasion::Shahadah).accent.name(), QStringLiteral("#b25656"));
        QCOMPARE(paletteFor(Occasion::Wiladah).accent.name(), QStringLiteral("#3dd47a"));
        QCOMPARE(paletteFor(Occasion::Eid).accent.name(), QStringLiteral("#e6b84a"));
    }

    void textContrastIsAtLeastAAAndAccentIsLargeTextAA() {
        auto lum = [](const QColor& c) {
            auto f = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
        };
        for (Occasion o : {Occasion::Normal, Occasion::Shahadah, Occasion::Wiladah, Occasion::Eid}) {
            const Palette& p = paletteFor(o);
            auto contrast = [&](const QColor& fg) {
                const double l1 = std::max(lum(fg), lum(p.bgBase)), l2 = std::min(lum(fg), lum(p.bgBase));
                return (l1 + 0.05) / (l2 + 0.05);
            };
            // body text colours: WCAG AA 4.5:1; the accent only colours large headings and decoration: 3:1 (WCAG large text / graphics)
            for (const QColor* fg : {&p.textPrimary, &p.textSecondary, &p.textMuted, &p.textFaint})
                QVERIFY2(contrast(*fg) >= 4.5, qPrintable(QStringLiteral("%1 on %2").arg(fg->name(), p.bgBase.name())));
            QVERIFY2(contrast(p.accent) >= 3.0, qPrintable(QStringLiteral("accent %1 on %2: %3").arg(p.accent.name(), p.bgBase.name()).arg(contrast(p.accent))));
        }
    }

    /// B13 (M-G2 plan Phase 2C): the text tokens. The ornaments keep `accent` / `accentBright`; text that sits on a dark surface takes these. They equal the
    /// ornament colours in the three looks whose accent already reads, and are lifted in the shahadah look (#b25656 gave 2.57:1, #c77474 3.65:1 on the cell).
    void theTextTokensEqualTheOrnamentsExceptInShahadah() {
        for (Occasion o : kLooks) {
            const Palette& p = paletteFor(o);
            if (o == Occasion::Shahadah) {
                QCOMPARE(p.accentText.name(), QStringLiteral("#d98a8a"));
                QCOMPARE(p.accentBrightText.name(), QStringLiteral("#e6a6a6"));
            } else {
                QCOMPARE(p.accentText, p.accent);
                QCOMPARE(p.accentBrightText, p.accentBright);
            }
            QVERIFY2(p.accentText.alpha() == 255 && p.accentBrightText.alpha() == 255, "opaque text colours");
        }
        // the ornaments are not touched: the shahadah accents are the ones of the occasion
        QCOMPARE(paletteFor(Occasion::Shahadah).accent.name(), QStringLiteral("#b25656"));
        QCOMPARE(paletteFor(Occasion::Shahadah).accentBright.name(), QStringLiteral("#c77474"));
    }

    /// Both text tokens read (4.5:1) on the three backdrops the plan names: bgBase, bgSurface at 60 % and bgRaised at 85 % (the next prayer's cell) over bgBase.
    /// Red before the tokens exist; today's shahadah values give 2.57 and 3.65.
    void theTextTokensReadOnTheThreeBackdrops() {
        for (Occasion o : kLooks) {
            const Palette& p = paletteFor(o);
            const QColor backdrops[] = {p.bgBase, over(p.bgSurface, 0.60, p.bgBase), over(p.bgRaised, 0.85, p.bgBase)};
            for (const QColor& bd : backdrops)
                for (const QColor* fg : {&p.accentText, &p.accentBrightText})
                    QVERIFY2(ratio(*fg, bd) >= 4.5, qPrintable(QStringLiteral("look %1: %2 on %3 is %4").arg(QLatin1String(occasionName(o)), fg->name(), bd.name()).arg(ratio(*fg, bd))));
        }
    }

    /// The fourth backdrop (addendum section 2): where the next prayer's label sits. The wall's vertical gradient bgAlt (top) to bgInset (bottom) under the
    /// halo, which is the accent's RGB at its strongest 0.35 (wall_painter.cpp ensureBackground). The label's centre is at 0.35 H or lower (the layout test holds
    /// that), so the gradient is sampled from 0.35 H to 0.70 H. `accentBrightText` must read 4.5:1 on all of it in all four looks (decision 859 B1: not accentText,
    /// which fails in every look). The lowest figures by look: normal 4.53 (at 0.35 H), shahadah 5.43, wiladah 4.73, eid 4.60. NOT in the test, and named residuals:
    /// the star lattice (4.15-4.29 under a 1.7 px line in three looks) and the mihrab stroke.
    void theNextLabelReadsOnTheGradientUnderTheHalo() {
        for (Occasion o : kLooks) {
            const Palette& p = paletteFor(o);
            for (int step = 0; step <= 7; ++step) {
                const double h = 0.35 + 0.05 * step;
                const QColor gradient = over(p.bgInset, h, p.bgAlt);   // bgAlt at the top to bgInset at the bottom
                const QColor backdrop = over(QColor(p.accentGlow.red(), p.accentGlow.green(), p.accentGlow.blue()), 0.35, gradient);
                QVERIFY2(ratio(p.accentBrightText, backdrop) >= 4.5,
                         qPrintable(QStringLiteral("look %1 at %2 H: %3").arg(QLatin1String(occasionName(o))).arg(h).arg(ratio(p.accentBrightText, backdrop))));
            }
        }
    }

    /// Row 25 (the notice's warning colour does not follow the occasion): two fixed tokens, the same in all four looks, the normal look's accentBright and
    /// accent. `noticeText` reads on every look's bgBase (9.2-9.5:1); `noticeFill` is used at 0.28 as the row's band, as before.
    void theNoticeTokensAreTheSameInEveryLookAndRead() {
        const Palette& normal = paletteFor(Occasion::Normal);
        QCOMPARE(normal.noticeText.name(), QStringLiteral("#e6bc8e"));
        QCOMPARE(normal.noticeFill.name(), QStringLiteral("#d4a574"));
        for (Occasion o : kLooks) {
            const Palette& p = paletteFor(o);
            QCOMPARE(p.noticeText, normal.noticeText);
            QCOMPARE(p.noticeFill, normal.noticeFill);
            QVERIFY2(ratio(p.noticeText, p.bgBase) >= 4.5, qPrintable(QStringLiteral("look %1: %2").arg(QLatin1String(occasionName(o))).arg(ratio(p.noticeText, p.bgBase))));
        }
    }

    void textScaleIsOneScale() {
        QCOMPARE(textScaleFactor(QStringLiteral("normal")), 1.0);
        QCOMPARE(textScaleFactor(QStringLiteral("large")), 1.25);
        QCOMPARE(textScaleFactor(QStringLiteral("x-large")), 1.5);
        QCOMPARE(textScaleFactor(QStringLiteral("nonsense")), textScaleFactor(QStringLiteral("large")));
    }

    void metricsFollowTheWindowAndOnlyTextFollowsTheScale() {
        const Metrics full(QSize(1920, 1080), 1.25);
        QCOMPARE(full.unit(), 1.0);
        QCOMPARE(full.px(40), 40.0);
        QCOMPARE(full.textPx(40), 50.0);
        const Metrics small(QSize(1280, 720), 1.0);
        QVERIFY(qAbs(small.unit() - 2.0 / 3.0) < 1e-9);
        // the smaller axis wins (a 4:3 screen must not overflow)
        QCOMPARE(Metrics(QSize(1920, 540), 1.0).unit(), 0.5);
        QCOMPARE(Metrics(QSize(10, 10), 1.0).unit(), 0.4);   // clamped
        QCOMPARE(Metrics(QSize(9999, 9999), 1.0).unit(), 3.0);
        QCOMPARE(Metrics(QSize(1920, 1080), 9.0).textScale(), kMaxTextScale);
    }

    void controllerOccasionAndScaleSignals() {
        ThemeController c;
        QSignalSpy spy(&c, &ThemeController::changed);
        QCOMPARE(c.occasion(), Occasion::Normal);
        c.setAutoOccasion(Occasion::Eid);               // auto mode: follows today's event
        QCOMPARE(c.occasion(), Occasion::Eid);
        QCOMPARE(spy.count(), 1);
        c.setAutoOccasion(Occasion::Eid);               // no-op
        QCOMPARE(spy.count(), 1);
        c.setOverride(QStringLiteral("shahadah"));      // override wins over the auto occasion
        QCOMPARE(c.occasion(), Occasion::Shahadah);
        c.setAutoOccasion(Occasion::Wiladah);           // hidden while an override is set
        QCOMPARE(c.occasion(), Occasion::Shahadah);
        c.setOverride(QStringLiteral("auto"));
        QCOMPARE(c.occasion(), Occasion::Wiladah);
        const int before = spy.count();
        c.setTextSize(QStringLiteral("x-large"));
        QCOMPARE(c.textScale(), 1.5);
        QCOMPARE(spy.count(), before + 1);
        c.setTextSize(QStringLiteral("x-large"));
        QCOMPARE(spy.count(), before + 1);
        c.setTextSize(QStringLiteral("garbage"));       // falls back to "large"
        QCOMPARE(c.textSize(), QStringLiteral("large"));
    }
};

QTEST_MAIN(TestTheme)
#include "test_app_theme.moc"
