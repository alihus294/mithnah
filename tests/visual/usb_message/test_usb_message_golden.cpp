// Screenshot goldens of the message about a refused USB package (UX-D7) at the three sizes of the order: "source not confirmed" (the longest,
// with the support number and contact) and "not newer" (no fault, no support number). Compared exactly only where the pixels are reproducible
// (the dev image: /.dockerenv, or MITHNAH_GOLDENS=1); elsewhere the test SKIPS.
// On 3842c20 there is no such message; without the PNGs (made in ci, ruling 384) it fails with "golden missing".
#include <QTest>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "integration/integration.h"
#include "shell_fixture.h"
#include "update/update_errors.h"

using namespace mithnah;

namespace {
bool goldensEnabled() { return qEnvironmentVariableIntValue("MITHNAH_GOLDENS") == 1 || QFile::exists(QStringLiteral("/.dockerenv")); }
}  // namespace

class TestUsbMessageGolden : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        if (!goldensEnabled()) QSKIP("goldens are compared only in the pinned Linux environment (/.dockerenv) or with MITHNAH_GOLDENS=1; Windows pixels are unverified");
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    void theMessage_data() {
        QTest::addColumn<QString>("code");
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QString>("name");
        const std::pair<const char*, const char*> kinds[] = {{update::errors::kBadSignature, "untrusted"}, {update::errors::kNotNewer, "not-newer"}};
        for (const auto& k : kinds) {
            for (const QSize& s : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
                const QString name = QStringLiteral("usb-message-%1-%2x%3").arg(QString::fromLatin1(k.second)).arg(s.width()).arg(s.height());
                QTest::newRow(qPrintable(name)) << QString::fromLatin1(k.first) << s << name;
            }
        }
    }
    void theMessage() {
        QFETCH(QString, code);
        QFETCH(QSize, size);
        QFETCH(QString, name);
        testutil::ShellFixture f;
        f.start();
        f.win().resize(size);
        QTRY_COMPARE(f.win().size(), size);
        shell::ToastHost& toast = *f.win().toasts();
        toast.post(integration::updateRefusalToast(code.toStdString(), QStringLiteral("0770 000 0000")));
        QVERIFY(toast.isVisible());
        QVERIFY(f.win().rect().contains(toast.geometry()));
        const QString why = testutil::compareGolden(f.win().grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), name);
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }
};

QTEST_MAIN(TestUsbMessageGolden)
#include "test_usb_message_golden.moc"
