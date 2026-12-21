// Screenshot goldens of the USB question at the three sizes of the order (1280x720, 1366x768, 1920x1080): the title, the text, the line that
// says it closes by itself after five minutes without input (rulings 373, 374), and the large «نعم» / «لا» buttons with the keys named beside
// them. Compared exactly only where the pixels are reproducible (the dev image: /.dockerenv, or MITHNAH_GOLDENS=1); elsewhere the test SKIPS.
#include <QTest>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "integration/strings_ar.h"
#include "integration/usb_prompt.h"
#include "shell_fixture.h"
#include "text/arabic_digits.h"

using namespace mithnah;
using namespace mithnah::integration;

namespace {
bool goldensEnabled() { return qEnvironmentVariableIntValue("MITHNAH_GOLDENS") == 1 || QFile::exists(QStringLiteral("/.dockerenv")); }
}  // namespace

class TestUsbPromptGolden : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        if (!goldensEnabled()) QSKIP("goldens are compared only in the pinned Linux environment (/.dockerenv) or with MITHNAH_GOLDENS=1; Windows pixels are unverified");
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    void theUpdateQuestion_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("textSize");
        QTest::addColumn<bool>("clockHold");   // R9: the body under an unset clock, the one that asks the person to judge the prayer time
        QTest::newRow("720p") << QSize(1280, 720) << QStringLiteral("usb-prompt-1280x720") << QString() << false;
        QTest::newRow("1366x768") << QSize(1366, 768) << QStringLiteral("usb-prompt-1366x768") << QString() << false;
        QTest::newRow("1080p") << QSize(1920, 1080) << QStringLiteral("usb-prompt-1920x1080") << QString() << false;
        // the largest text at the smallest size. Which layout step of usb_prompt.cpp computeLayout it shows depends on the text (with the
        // body-size closing line of ruling 434 it is expected to be the wider card); theCardFitsAtEveryTextSize checks the fit of every case
        QTest::newRow("720p x-large") << QSize(1280, 720) << QStringLiteral("usb-prompt-1280x720-x-large") << QStringLiteral("x-large") << false;
        QTest::newRow("720p, unset clock") << QSize(1280, 720) << QStringLiteral("usb-prompt-clock-hold-1280x720") << QString() << true;
        QTest::newRow("1366x768, unset clock") << QSize(1366, 768) << QStringLiteral("usb-prompt-clock-hold-1366x768") << QString() << true;
        QTest::newRow("1080p, unset clock") << QSize(1920, 1080) << QStringLiteral("usb-prompt-clock-hold-1920x1080") << QString() << true;
        QTest::newRow("720p x-large, unset clock") << QSize(1280, 720) << QStringLiteral("usb-prompt-clock-hold-1280x720-x-large") << QStringLiteral("x-large") << true;
    }
    void theUpdateQuestion() {
        QFETCH(QSize, size);
        QFETCH(QString, name);
        QFETCH(QString, textSize);
        QFETCH(bool, clockHold);
        testutil::ShellFixture f;
        f.start();
        if (!textSize.isEmpty()) f.rt->host().theme.setTextSize(textSize);
        UsbPrompt p(&f.rt->host().theme, strings::usbUpdateTitle(text::ltrIsolate(QStringLiteral("1.0.2"))), strings::usbUpdateBody(false, clockHold ? update::ClockHold::Unset : update::ClockHold::None),
                    clockHold ? UsbPrompt::Focus::No : UsbPrompt::Focus::Yes);   // rulings 759, 763
        p.resize(size);
        // everything inside the window: the card, both buttons and the key names under them
        QVERIFY(p.rect().contains(p.yesButton()));
        QVERIFY(p.rect().contains(p.noButton()));
        QVERIFY(p.rect().contains(p.cardRect()));
        const QString why = testutil::compareGolden(p.grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), name);
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }

    /// UX-D10: the question of the forgotten PIN with each of its two bodies (ruling 635 a).
    void thePinQuestion_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<bool>("storeUsable");
        for (const QSize& size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)})
            for (const bool usable : {true, false})
                QTest::newRow(qPrintable(QStringLiteral("%1 %2").arg(size.width()).arg(usable ? QStringLiteral("phones stay") : QStringLiteral("phones go")))) << size << usable;
    }
    void thePinQuestion() {
        QFETCH(QSize, size);
        QFETCH(bool, storeUsable);
        testutil::ShellFixture f;
        f.start();
        UsbPrompt p(&f.rt->host().theme, strings::usbResetTitle(), strings::usbResetBody(storeUsable),
                    storeUsable ? UsbPrompt::Focus::Yes : UsbPrompt::Focus::No);   // ruling 759: where every pairing goes it opens on «لا» (row 27)
        p.resize(size);
        QVERIFY(p.rect().contains(p.cardRect()));
        const QString name = QStringLiteral("usb-prompt-pin-%1-%2x%3").arg(storeUsable ? QStringLiteral("usable") : QStringLiteral("unusable")).arg(size.width()).arg(size.height());
        const QString why = testutil::compareGolden(p.grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), name);
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }
};

QTEST_MAIN(TestUsbPromptGolden)
#include "test_usb_prompt_golden.moc"
