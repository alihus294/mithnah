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

    /// The approved wall's colours (wall_looks.cpp wallPalette and wall_plates.cpp plateGround): the day look on normal, wiladah and eid days, the
    /// mourning look on a martyrdom.
    void theLooksAreTheWallsDayAndMourning() {
        for (Occasion o : kLooks) {
            const Palette& p = paletteFor(o);
            for (const QColor* c : {&p.bgBase, &p.bgAlt, &p.bgInset, &p.bgSurface, &p.bgRaised, &p.textPrimary, &p.primary, &p.accent, &p.accentBright,
                                    &p.accentGlow, &p.hairline, &p.danger, &p.dangerText, &p.scrim, &p.accentText, &p.accentBrightText, &p.noticeText, &p.noticeFill})
                QVERIFY(c->isValid());
            const bool mourning = o == Occasion::Shahadah;
            QCOMPARE(p.bgBase.name(), QString::fromLatin1(mourning ? "#101010" : "#032218"));
            QCOMPARE(p.textPrimary.name(), QString::fromLatin1(mourning ? "#dedbd4" : "#fbf4e4"));
            QCOMPARE(p.textSecondary.name(), QString::fromLatin1(mourning ? "#bcb9b2" : "#cfdccd"));
            QCOMPARE(p.accent.name(), QString::fromLatin1(mourning ? "#fffaf0" : "#ffdf9c"));
            for (const QColor* c : {&p.accentBright, &p.accentText, &p.accentBrightText}) QCOMPARE(*c, p.accent);
        }
    }

    /// 7:1 for every text colour on every ground it is drawn on.
    void everyTextReadsAtSevenToOne() {
        for (Occasion o : kLooks) {
            const Palette& p = paletteFor(o);
            auto check = [&](const QColor& fg, const QColor& bg) {
                QVERIFY2(ratio(fg, bg) >= 7.0, qPrintable(QStringLiteral("look %1: %2 on %3 is %4").arg(QLatin1String(occasionName(o)), fg.name(), bg.name()).arg(ratio(fg, bg))));
            };
            for (const QColor& bg : {p.bgBase, p.bgAlt, p.bgInset, p.bgSurface, p.bgRaised, p.primaryDeep, p.primaryDim})
                for (const QColor& fg : {p.textPrimary, p.textSecondary, p.textMuted, p.textFaint, p.accent, p.noticeText, p.dangerText}) check(fg, bg);
            check(p.textPrimary, p.danger);                                      // the word on a danger button
            check(p.bgInset, p.accent);                                          // the toast's count on its disc
            check(p.bgBase, p.accent);                                           // the chosen words in a list or a field, and a switch that is on
            for (const QColor& bg : {p.bgBase, p.bgInset, p.bgRaised}) QVERIFY(ratio(p.accent, bg) >= 3.0);   // and their ground is told from the one around it
            const QColor band = over(p.noticeFill, 0.28, p.bgBase);              // the notice row's band
            check(p.textPrimary, band);
            check(p.noticeText, band);
        }
    }

    /// 1.0.12, finding 31: grounds this close cannot part a button from the group it lies on, so the full edge round everything pressed does (3:1).
    void theEdgeOfAButtonIsSeenOnTheGroundOfAGroup() {
        for (Occasion o : kLooks) {
            const Palette& p = paletteFor(o);
            const QColor edge = over(p.hairlineBright, p.hairlineBright.alphaF(), p.bgSurface);
            QVERIFY2(ratio(edge, p.bgSurface) >= 3.0, qPrintable(QStringLiteral("look %1: %2").arg(QLatin1String(occasionName(o))).arg(ratio(edge, p.bgSurface))));
        }
    }

    /// Row 25 (the notice's warning colour does not follow the occasion): two fixed tokens, the same in all four looks.
    void theNoticeTokensAreTheSameInEveryLook() {
        const Palette& normal = paletteFor(Occasion::Normal);
        QCOMPARE(normal.noticeText.name(), QStringLiteral("#ffdf9c"));
        QCOMPARE(normal.noticeFill.name(), QStringLiteral("#d4a574"));
        for (Occasion o : kLooks) {
            QCOMPARE(paletteFor(o).noticeText, normal.noticeText);
            QCOMPARE(paletteFor(o).noticeFill, normal.noticeFill);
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
