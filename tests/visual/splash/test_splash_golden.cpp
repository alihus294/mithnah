// The words on the launcher's splash (rulings 828-832). This suite is where they are shaped: launcher.exe has no text shaper, it ships the pictures made
// here. Each text of launcher/splash/words.json becomes a strip (40 px, the app's UI font, 16 levels from the splash's background to its gold), and
// make_splash.py packs the two strip PNGs into launcher/win/splash_words.inc. The whole screens are for a person's eye and hold the layout.
// Order after a change of the words: the goldens run with update_goldens=true, commit its PNGs, make_splash.py, commit the .inc, a normal run.
// Compared only where the pixels are reproducible (the dev image: /.dockerenv, or MITHNAH_GOLDENS=1); elsewhere the test SKIPS.
#include <QFile>
#include <QFont>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QTest>

#include <vector>

#include "fonts/font_set.h"
#include "golden_compare.h"
#include "launcher/core/splash_words.h"
#include "theme/tokens.h"

using namespace mithnah;

namespace {
#include "launcher/win/splash_image.inc"
#include "launcher/win/splash_words.inc"

constexpr int kTextPx = 40;
constexpr int kLinePx = 70;

bool goldensEnabled() { return qEnvironmentVariableIntValue("MITHNAH_GOLDENS") == 1 || QFile::exists(QStringLiteral("/.dockerenv")); }

QRgb colourOf(int level) { return qRgb(kSplashPalette[level * 3], kSplashPalette[level * 3 + 1], kSplashPalette[level * 3 + 2]); }

/// The lines, each centred, cropped to their ink; every pixel one of the 16 colours.
QImage drawStrip(const QStringList& lines) {
    QImage ink(1600, kLinePx * (lines.size() + 2), QImage::Format_RGB32);
    ink.fill(Qt::black);
    QFont font{QLatin1String(theme::kUiFamily)};
    font.setPixelSize(kTextPx);
    font.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoFontMerging));
    font.setHintingPreference(QFont::PreferNoHinting);
    QPainter p(&ink);
    p.setFont(font);
    p.setPen(Qt::white);
    p.setLayoutDirection(Qt::RightToLeft);
    for (int i = 0; i < lines.size(); ++i) p.drawText(QRect(0, kLinePx * (i + 1), ink.width(), kLinePx), Qt::AlignCenter | Qt::TextSingleLine, lines[i]);
    p.end();
    QRect box;
    for (int y = 0; y < ink.height(); ++y) {
        for (int x = 0; x < ink.width(); ++x) {
            const int level = (qGreen(ink.pixel(x, y)) * 15 + 127) / 255;
            if (level > 0) box |= QRect(x, y, 1, 1);
            ink.setPixel(x, y, colourOf(level));
        }
    }
    return ink.copy(box);
}

QImage picture() {
    QImage img(kSplashWidth, kSplashHeight, QImage::Format_RGB32);
    int at = 0;
    for (std::size_t i = 0; i + 1 < sizeof kSplashRle; i += 2)
        for (int n = 0; n < kSplashRle[i] && at < kSplashWidth * kSplashHeight; ++n, ++at) img.setPixel(at % kSplashWidth, at / kSplashWidth, colourOf(kSplashRle[i + 1]));
    return img;
}
}  // namespace

class TestSplashGolden : public QObject {
    Q_OBJECT

    QJsonObject words_;

    QImage strip(const QString& text) const {
        const QJsonArray array = words_.value(text).toArray();
        QStringList lines;
        for (int i = 0; i < array.size(); ++i) lines << array.at(i).toString();
        return drawStrip(lines);
    }

private slots:
    void initTestCase() {
        if (!goldensEnabled()) QSKIP("goldens are compared only in the pinned Linux environment (/.dockerenv) or with MITHNAH_GOLDENS=1; Windows pixels are unverified");
        QVERIFY(fonts::loadUiFont().ok());
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/launcher/splash/words.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        words_ = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(words_.value(QStringLiteral("wait")).toArray().size(), 1);
        QCOMPARE(words_.value(QStringLiteral("retry")).toArray().size(), 2);
    }

    void theStrips_data() {
        QTest::addColumn<QString>("text");
        QTest::newRow("wait") << QStringLiteral("wait");
        QTest::newRow("retry") << QStringLiteral("retry");
    }
    void theStrips() {
        QFETCH(QString, text);
        const QImage drawn = strip(text);
        QVERIFY(!drawn.isNull());
        QVERIFY2(drawn.width() <= 1024, "must fit the narrowest screen, or it stays without words");
        const QString why = testutil::compareGolden(drawn, QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QStringLiteral("splash-strip-") + text);
        QVERIFY2(why.isEmpty(), qPrintable(why));
        if (testutil::updateGoldens()) return;  // splash_words.inc is made from the PNG just written
        const launcher::StripData& shipped = text == QLatin1String("wait") ? kSplashWait : kSplashRetry;
        QCOMPARE(QSize(shipped.width, shipped.height), drawn.size());
        std::vector<std::uint8_t> levels;
        QVERIFY(launcher::decodeStrip(shipped, &levels));
        for (int y = 0; y < drawn.height(); ++y)
            for (int x = 0; x < drawn.width(); ++x) QCOMPARE(colourOf(levels[static_cast<std::size_t>(y * drawn.width() + x)]), drawn.pixel(x, y));
    }

    void theWholeScreen_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QSize>("size");
        for (const char* text : {"wait", "retry"})
            for (const QSize& s : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080), QSize(3840, 2160)})
                QTest::newRow(qPrintable(QStringLiteral("splash-%1-%2x%3").arg(QLatin1String(text)).arg(s.width()).arg(s.height()))) << QString::fromLatin1(text) << s;
    }
    void theWholeScreen() {
        QFETCH(QString, text);
        QFETCH(QSize, size);
        const QImage words = strip(text), minaret = picture();
        const launcher::SplashLayout at = launcher::layoutSplash(size.width(), size.height(), minaret.width(), minaret.height(), words.width(), words.height());
        QVERIFY(at.stripFits);
        QImage screen(size, QImage::Format_RGB32);
        screen.fill(colourOf(0));
        QPainter p(&screen);  // no smoothing: what StretchDIBits does with COLORONCOLOR
        p.drawImage(QRect(QPoint(at.pictureX, at.pictureY), minaret.size() * at.scale), minaret);
        p.drawImage(QRect(QPoint(at.stripX, at.stripY), words.size() * at.scale), words);
        p.end();
        const QString why = testutil::compareGolden(screen, QStringLiteral(MITHNAH_VISUAL_GOLDEN_DIR), QString::fromLatin1(QTest::currentDataTag()));
        QVERIFY2(why.isEmpty(), qPrintable(why));
    }
};

QTEST_MAIN(TestSplashGolden)
#include "test_splash_golden.moc"
