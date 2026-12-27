// Screenshot goldens of the help screen: the page with nothing open (the same whatever features are registered), with no support contact, and
// over the settings screen, whose keys stand under the task lines.
#include <QTest>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "help/feature.h"
#include "help/help_overlay.h"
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
    }

    /// Rulings 559, 754: with NO support contact written the support line is two lines, «اتصل بمن ثبّت الجهاز.» and under it, muted, where to write one.
    /// The smallest window at the largest text size is the test of fit (both lines must end inside the page).
    void noContact_data() {
        QTest::addColumn<QString>("size");
        QTest::addColumn<QString>("name");
        QTest::newRow("normal") << QStringLiteral("normal") << QStringLiteral("help-none-1280x720-bottom");
        QTest::newRow("x-large") << QStringLiteral("x-large") << QStringLiteral("help-none-x-large-1280x720-bottom");
    }
    void noContact() {
        QFETCH(QString, size);
        QFETCH(QString, name);
        SettingsFixture f;
        f.start({{"help", &mithnah::app::registerFeature_help}, {"settings", &mithnah::app::registerFeature_settings}});
        f.win().resize(1280, 720);
        // the size goes in with the config: a save applies the config's own text size, so one set on the theme before it would be lost
        QVERIFY(f.cfg().update([&size](config::Config& c) {
                    c.textSize = size;
                    c.mosqueName = QStringLiteral("مسجد الإمام علي");
                    c.imamName = QStringLiteral("الشيخ أحمد");
                    c.supportContact.clear();
                }).ok());
        QCOMPARE(f.rt->host().theme.textSize(), size);
        auto* h = qobject_cast<HelpOverlay*>(f.ov().open(QString::fromLatin1(shell::ids::kHelp)));
        QVERIFY(h);
        QCoreApplication::processEvents();
        h->onAction(QStringLiteral("last"));
        QCoreApplication::processEvents();
        h->repaint();
        const QString why = testutil::compareGolden(h->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), name);   // SHOT takes a literal name only
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }

    /// F1 over an open screen: its live keys under the task lines, from the top and at the end of the scroll.
    void overTheSettingsScreen() {
        SettingsFixture f;
        f.start({{"help", &mithnah::app::registerFeature_help}, {"settings", &mithnah::app::registerFeature_settings}});
        f.win().resize(1280, 720);
        QCoreApplication::processEvents();
        QVERIFY(f.cfg().update([](config::Config& c) { c.supportContact = QStringLiteral("0770 123 4567"); }).ok());
        QVERIFY(f.openSettings());
        auto* h = qobject_cast<HelpOverlay*>(f.ov().open(QString::fromLatin1(shell::ids::kHelp)));
        QVERIFY(h);
        QCoreApplication::processEvents();
        h->repaint();
        QCOMPARE(h->size(), QSize(1280, 720));
        SHOT(h, "help-full-settings-open-1280x720-top");
        h->onAction(QStringLiteral("last"));
        QCoreApplication::processEvents();
        h->repaint();
        SHOT(h, "help-full-settings-open-1280x720-bottom");
    }
};

QTEST_MAIN(TestHelpGolden)
#include "test_help_golden.moc"
