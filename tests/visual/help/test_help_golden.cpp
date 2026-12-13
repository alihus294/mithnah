// Screenshot goldens of the help screen: with the help and settings features only (help-top/-bottom), and the FULL real page with every source the
// real app registers, at 1280x720 and 1366x768 and with the settings screen open (ruling 107: F-keys first, the open screen, the rest collapsed).
#include <QTest>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "help/feature.h"
#include "help/help_overlay.h"
#include "real_features.h"
#include "settings_fixture.h"

using namespace mithnah;
using namespace mithnah::help;
using testutil::SettingsFixture;

#define SHOT(o, name) MITHNAH_VERIFY_GOLDEN((o)->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), name)

class TestHelpGolden : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        MITHNAH_SKIP_GOLDEN_ON_WINDOWS();
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
        qputenv("MITHNAH_CONTENT_DIR", MITHNAH_CONTENT_DIR);   // the zone rules the "التوقيت" row reads
    }

    void screens() {
        SettingsFixture f;
        f.start({{"help", &mithnah::app::registerFeature_help}, {"settings", &mithnah::app::registerFeature_settings}});
        QVERIFY(f.cfg().update([](config::Config& c) {
                    c.mosqueName = QStringLiteral("مسجد الإمام علي");
                    c.imamName = QStringLiteral("الشيخ أحمد");
                    c.supportContact = QStringLiteral("0770 123 4567");
                }).ok());
        auto* h = qobject_cast<HelpOverlay*>(f.ov().open(QString::fromLatin1(shell::ids::kHelp)));
        QVERIFY(h);
        QCoreApplication::processEvents();
        SHOT(h, "help-top");
        h->onAction(QStringLiteral("last"));
        QCoreApplication::processEvents();
        h->repaint();
        SHOT(h, "help-bottom");
    }

    void fullPage_data() {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::addColumn<bool>("settingsOpen");
        QTest::newRow("1280x720") << 1280 << 720 << false;
        QTest::newRow("1366x768") << 1366 << 768 << false;
        QTest::newRow("1280x720-settings-open") << 1280 << 720 << true;
    }
    /// Every source the real app registers, as the operator sees it: the first screen carries F1/F3/F4/F5.
    void fullPage() {
        QFETCH(int, width);
        QFETCH(int, height);
        QFETCH(bool, settingsOpen);
        SettingsFixture f;
        f.start(helptest::realFeatures());
        helptest::finishFirstRun(f);
        QCOMPARE(int(f.rt->host().helpSources().size()), helptest::kRealHelpSources);
        f.win().resize(width, height);
        QCoreApplication::processEvents();
        QVERIFY(f.cfg().update([](config::Config& c) {
                    c.mosqueName = QStringLiteral("مسجد الإمام علي");
                    c.imamName = QStringLiteral("الشيخ أحمد");
                    c.supportContact = QStringLiteral("0770 123 4567");
                }).ok());
        if (settingsOpen) QVERIFY(f.openSettings());
        auto* h = qobject_cast<HelpOverlay*>(f.ov().open(QString::fromLatin1(shell::ids::kHelp)));
        QVERIFY(h);
        QCoreApplication::processEvents();
        h->repaint();
        const QString tag = settingsOpen ? QStringLiteral("help-full-settings-open-%1x%2").arg(width).arg(height) : QStringLiteral("help-full-%1x%2").arg(width).arg(height);
        QCOMPARE(h->size(), QSize(width, height));
        {
            const QString why = testutil::compareGolden(h->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), tag + QStringLiteral("-top"));
            QVERIFY2(why.isEmpty(), qPrintable(why));
        }
        h->onAction(QStringLiteral("pageDown"));   // the closed screens, one line each
        QCoreApplication::processEvents();
        h->repaint();
        {
            const QString why = testutil::compareGolden(h->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), tag + QStringLiteral("-middle"));
            QVERIFY2(why.isEmpty(), qPrintable(why));
        }
        h->onAction(QStringLiteral("last"));
        QCoreApplication::processEvents();
        h->repaint();
        {
            const QString why = testutil::compareGolden(h->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), tag + QStringLiteral("-bottom"));
            QVERIFY2(why.isEmpty(), qPrintable(why));
        }
    }
};

QTEST_MAIN(TestHelpGolden)
#include "test_help_golden.moc"
