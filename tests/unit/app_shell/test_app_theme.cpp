#include <QtTest>

#include "theme/theme_controller.h"
#include "theme/tokens.h"

using namespace mithnah::theme;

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
                                    &p.accentGlow, &p.hairline, &p.danger, &p.dangerText, &p.scrim})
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
