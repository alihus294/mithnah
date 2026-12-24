#include <QtTest>

#include <QCryptographicHash>
#include <QFontDatabase>
#include <QRawFont>

#include "fonts/font_set.h"
#include "text/text_style.h"
#include "theme/tokens.h"

using namespace mithnah;

class TestFonts : public QObject {
    Q_OBJECT
private slots:
    void embeddedFontsAreTheRecordedUpstreamFiles() {
        // app/fonts/README.md: SHA-256 of the unmodified upstream TTFs (the list those files were checked against)
        QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(fonts::resourceBytes(QStringLiteral("ScheherazadeNew-Regular.ttf")), QCryptographicHash::Sha256).toHex()),
                 QStringLiteral("794bac8dc9e83d1d620bc471ea694f5f31d0965ce8006490a79dfc51a2d283b3"));
        QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(fonts::resourceBytes(QStringLiteral("NotoNaskhArabic-Regular.ttf")), QCryptographicHash::Sha256).toHex()),
                 QStringLiteral("c9a039ce48a477243c1eb7d561b13de115cfd651d8a83fa42e2f4d63c2e11b00"));
        QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(fonts::resourceBytes(QStringLiteral("NotoNaskhArabic-Bold.ttf")), QCryptographicHash::Sha256).toHex()),
                 QStringLiteral("b5cbcb561b4b540ff11d7b6934577dbbbbb9e1d152d47f6f31f19176d58ff39c"));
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

    // Bold is the family's own file, never a slanted-up Regular: the tables of the font Qt resolved are the tables of the embedded file.
    void boldResolvesToItsOwnFile() {
        QVERIFY(fonts::loadUiFont().ok());
        const auto resolved = [](const char* family, QFont::Weight weight) {
            text::TextStyle style;
            style.family = QString::fromLatin1(family);
            style.weight = weight;
            return QRawFont::fromFont(text::makeFont(style), QFontDatabase::Arabic);
        };
        const auto headOf = [](const char* file) { return QRawFont(fonts::resourceBytes(QString::fromLatin1(file)), 40).fontTable("head"); };
        const QByteArray regularHead = headOf("NotoNaskhArabic-Regular.ttf"), boldHead = headOf("NotoNaskhArabic-Bold.ttf");
        QVERIFY(!regularHead.isEmpty() && !boldHead.isEmpty() && regularHead != boldHead);
        QCOMPARE(resolved(theme::kUiFamily, QFont::Normal).fontTable("head"), regularHead);
        QCOMPARE(resolved(theme::kUiFamily, QFont::Bold).fontTable("head"), boldHead);
        // the reading family has no bold file: asked for bold it stays the Regular
        const QByteArray readingHead = headOf("ScheherazadeNew-Regular.ttf");
        QCOMPARE(resolved(theme::kReadingFamily, QFont::Bold).fontTable("head"), readingHead);
        QCOMPARE(text::makeFont(text::readingStyle(40)).weight(), int(QFont::Normal));
        // one line box for both weights
        text::TextStyle bold = text::uiStyle(100);
        const double regularAscent = QRawFont::fromFont(text::makeFont(bold), QFontDatabase::Arabic).ascent();
        bold.weight = QFont::Bold;
        QCOMPARE(QRawFont::fromFont(text::makeFont(bold), QFontDatabase::Arabic).ascent(), regularAscent);
    }
};

QTEST_MAIN(TestFonts)
#include "test_app_fonts.moc"
