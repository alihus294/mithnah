// Screenshot goldens of the error toast with a support contact typed in three groups («0770 123 4567») and with none written, at the three sizes of the order
// (1280x720, 1366x768, 1920x1080). Rulings 581, 585: until Qt has drawn it, "the groups read reversed on the wall" was an inference from
// libfribidi; the golden shows the contact in the typed order. Compared exactly only where the pixels are reproducible (the dev image:
// /.dockerenv, or MITHNAH_GOLDENS=1); elsewhere the test SKIPS. MITHNAH_UPDATE_GOLDENS=1 writes the PNGs.
#include <QTest>

#include <QFile>
#include <QPalette>
#include <QWidget>

#include <string>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "shell/error_presenter.h"
#include "shell/toast_host.h"
#include "theme/theme_controller.h"

using namespace mithnah;
using namespace mithnah::shell;

namespace {
bool goldensEnabled() { return qEnvironmentVariableIntValue("MITHNAH_GOLDENS") == 1 || QFile::exists(QStringLiteral("/.dockerenv")); }
}  // namespace

class TestErrorToastGolden : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        if (!goldensEnabled()) QSKIP("goldens are compared only in the pinned Linux environment (/.dockerenv) or with MITHNAH_GOLDENS=1; Windows pixels are unverified");
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
    }

    void theToastWithAContactOfThreeGroups_data() { sizes(QStringLiteral("error-toast-contact")); }
    void theToastWithAContactOfThreeGroups() { shoot(QStringLiteral("0770 123 4567")); }

    /// Ruling 630: a name and a number, as the operator types them: the number stands whole, left of the name that came first.
    void theToastWithANameAndANumber_data() {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QString>("name");
        QTest::newRow("1366x768") << QSize(1366, 768) << QStringLiteral("error-toast-name-1366x768");
    }
    void theToastWithANameAndANumber() { shoot(QStringLiteral("أبو أحمد 055 123 4567")); }

    /// Ruling 559, 631: with no contact written the toast has one more line, «اتصل بمن ثبّت الجهاز.», and nothing under it.
    void theToastWithNoContact_data() { sizes(QStringLiteral("error-toast-none")); }
    void theToastWithNoContact() { shoot(QString()); }

private:
    static void sizes(const QString& prefix) {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<QString>("name");
        QTest::newRow("720p") << QSize(1280, 720) << prefix + QStringLiteral("-1280x720");
        QTest::newRow("1366x768") << QSize(1366, 768) << prefix + QStringLiteral("-1366x768");
        QTest::newRow("1080p") << QSize(1920, 1080) << prefix + QStringLiteral("-1920x1080");
    }
    void shoot(const QString& contact) {
        QFETCH(QSize, size);
        QFETCH(QString, name);
        theme::ThemeController theme;
        QWidget window;
        window.resize(size);
        QPalette pal = window.palette();
        pal.setColor(QPalette::Window, theme.palette().bgBase);
        window.setPalette(pal);
        window.setAutoFillBackground(true);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        ToastHost host(&theme, &window);
        ErrorPresenter presenter(&host);
        presenter.show(std::string("security.pin_wrong"), contact);
        QVERIFY(host.current() != nullptr);
        QVERIFY(host.geometry().isValid() && window.rect().contains(host.geometry()));
        QCoreApplication::processEvents();
        const QString why = testutil::compareGolden(window.grab().toImage(), QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), name);
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }
};

QTEST_MAIN(TestErrorToastGolden)
#include "test_error_toast_golden.moc"
