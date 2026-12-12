#include <QtTest>

#include <QCryptographicHash>
#include <QFontDatabase>

#include "fonts/font_set.h"
#include "theme/tokens.h"

using namespace mithnah;

class TestFonts : public QObject {
    Q_OBJECT
private slots:
    void embeddedFontsAreTheRecordedUpstreamFiles() {
        // app/fonts/README.md: SHA-256 of the unmodified upstream TTFs (also spikes/arabic/fonts/SHA256SUMS)
        QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(fonts::resourceBytes(QStringLiteral("ScheherazadeNew-Regular.ttf")), QCryptographicHash::Sha256).toHex()),
                 QStringLiteral("794bac8dc9e83d1d620bc471ea694f5f31d0965ce8006490a79dfc51a2d283b3"));
        QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(fonts::resourceBytes(QStringLiteral("NotoNaskhArabic-Regular.ttf")), QCryptographicHash::Sha256).toHex()),
                 QStringLiteral("c9a039ce48a477243c1eb7d561b13de115cfd651d8a83fa42e2f4d63c2e11b00"));
    }

    void licencesAreEmbedded() {
        for (const char* family : {theme::kReadingFamily, theme::kUiFamily}) {
            const QString t = fonts::licenceText(QString::fromLatin1(family));
            QVERIFY(t.contains(QStringLiteral("SIL OPEN FONT LICENSE Version 1.1"), Qt::CaseInsensitive));
        }
        QVERIFY(fonts::licenceText(QStringLiteral("Arial")).isEmpty());
    }

    void loadingRegistersExactlyTheExpectedFamilies() {
        QVERIFY(!fonts::uiFontLoaded());
        QVERIFY(!fonts::readingFontLoaded());
        auto st = fonts::loadUiFont();
        QVERIFY2(st.ok(), st.ok() ? "" : st.error().message.c_str());
        QVERIFY(fonts::uiFontLoaded());
        QVERIFY(!fonts::readingFontLoaded());   // ruling 2: the reading font waits
        QVERIFY(QFontDatabase().families().contains(QString::fromLatin1(theme::kUiFamily)));
        QVERIFY(fonts::loadUiFont().ok());      // idempotent
        QVERIFY(fonts::ensureLoaded(QString::fromLatin1(theme::kReadingFamily)).ok());
        QVERIFY(fonts::readingFontLoaded());
        QVERIFY(QFontDatabase().families().contains(QString::fromLatin1(theme::kReadingFamily)));
        const auto bad = fonts::ensureLoaded(QStringLiteral("Comic Sans"));
        QVERIFY(!bad.ok());
        QCOMPARE(QString::fromStdString(bad.error().code), QString::fromLatin1(fonts::errors::kUnknown));
    }
};

QTEST_MAIN(TestFonts)
#include "test_app_fonts.moc"
