// Screenshot goldens of the settings screen: every tab, the PIN gate (also after a wrong PIN) and a choice list.
#include <QTest>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "settings/dialogs.h"
#include "settings_fixture.h"

using namespace mithnah;
using namespace mithnah::settings;
using testutil::SettingsFixture;

namespace {
void settle(SettingsFixture& f) {
    QCoreApplication::processEvents();
    f.win().repaint();
}
}  // namespace

class TestSettingsGolden : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        MITHNAH_SKIP_GOLDEN_ON_WINDOWS();
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    void tabs() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.cfg().update([](config::Config& c) {
                    c.mosqueName = QStringLiteral("مسجد الإمام علي");
                    c.imamList = QStringList{QStringLiteral("الشيخ أحمد"), QStringLiteral("الشيخ علي")};
                    c.imamName = QStringLiteral("الشيخ أحمد");
                    c.supportContact = QStringLiteral("0770 123 4567");
                    c.features.announcementBanner = true;
                    c.announcementText = QStringLiteral("صلاة العيد بعد طلوع الشمس");
                }).ok());
        SettingsOverlay* s = f.openSettings();
        QVERIFY(s);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-basics");
        s->setTab(Tab::Prayer);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-prayer");
        s->setTab(Tab::Location);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-location-default-warning");
        s->setTab(Tab::Advanced);
        QVERIFY(f.secrets().addDevice(QStringLiteral("هاتف الإمام")).ok());
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-advanced");
    }

    void gateAndDialogs() {
        SettingsFixture f;
        f.startSettings();
        QVERIFY(f.secrets().setPin(QStringLiteral("2468"), QString()).granted());
        SettingsOverlay* s = f.openSettings();
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-gate");
        s->submitGatePin(QStringLiteral("1111"));
        settle(f);
        MITHNAH_VERIFY_GOLDEN(s->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-gate-wrong");
        s->submitGatePin(QStringLiteral("2468"));
        s->setTab(Tab::Prayer);
        s->activateRow(QStringLiteral("method"));
        auto* d = qobject_cast<ListDialog*>(f.ov().top());
        QVERIFY(d);
        settle(f);
        MITHNAH_VERIFY_GOLDEN(d->grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), "settings-choice-list");
    }
};

QTEST_MAIN(TestSettingsGolden)
#include "test_settings_golden.moc"
