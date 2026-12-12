// Screenshot goldens of the help screen: over nothing, and over the settings screen (its own keys listed).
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
        h->onAction(QStringLiteral("last"));
        QCoreApplication::processEvents();
        h->repaint();
        SHOT(h, "help-bottom");
    }
};

QTEST_MAIN(TestHelpGolden)
#include "test_help_golden.moc"
