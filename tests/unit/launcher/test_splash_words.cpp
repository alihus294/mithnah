// The words on the splash (rulings 828-832): which text stands there, the decoder of the pictures, the layout. The pictures themselves are compared in
// tests/visual/splash, and with the packed code in tools/ci/test/test_make_splash.py.
#include <QTest>

#include <vector>

#include "launcher/core/splash_words.h"

using namespace mithnah::launcher;

namespace {
#include "launcher/win/splash_words.inc"

bool decode(std::vector<unsigned char> code, int w, int h, std::vector<std::uint8_t>* out) {
    return decodeStrip(StripData{w, h, code.data(), code.size()}, out);
}
}  // namespace

class TestSplashWords : public QObject {
    Q_OBJECT
private slots:
    void retryFromTheFourthFailureInARow() {
        SplashWords w;
        QVERIFY(w.next(0, 0) == SplashText::Wait);
        for (int failures : {1, 2, 3}) {
            QVERIFY(w.next(failures, 100) == SplashText::Wait);
            w.appIsOnTheWall();
        }
        QVERIFY(w.next(4, 200) == SplashText::Retry);
    }

    void retryFromTheFirstFailureAfterAMinuteInTheDark() {
        SplashWords w;
        QVERIFY(w.next(0, 1000) == SplashText::Wait);
        QVERIFY(w.next(1, 60999) == SplashText::Wait);
        QVERIFY(w.next(1, 61000) == SplashText::Retry);
    }

    // An update may take its time: no failure, so it stays "wait, do not switch the PC off".
    void aLongUpdateIsNoFailure() {
        SplashWords w;
        QVERIFY(w.next(0, 0) == SplashText::Wait);
        QVERIFY(w.next(0, 400000) == SplashText::Wait);
    }

    void theMinuteStartsAnewWhenTheAppWasOnTheWall() {
        SplashWords w;
        w.next(0, 0);
        w.appIsOnTheWall();
        QVERIFY(w.next(1, 500000) == SplashText::Wait);
        QVERIFY(w.next(1, 559999) == SplashText::Wait);
        QVERIFY(w.next(1, 560000) == SplashText::Retry);
    }

    void retryStaysUntilTheAppIsOnTheWall() {
        SplashWords w;
        QVERIFY(w.next(4, 0) == SplashText::Retry);
        QVERIFY(w.next(0, 10) == SplashText::Retry);  // the next run ended and is not counted yet
        w.appIsOnTheWall();
        QVERIFY(w.next(0, 20) == SplashText::Wait);
    }

    void decodesRuns() {
        std::vector<std::uint8_t> got;
        QVERIFY(decode({0x05, 0xE3, 0xFF, 15, 0xF0, 255}, 1 + 15 + 16 + 256, 1, &got));
        std::vector<std::uint8_t> want{5};
        want.insert(want.end(), 15, 3);
        want.insert(want.end(), 16, 15);
        want.insert(want.end(), 256, 0);
        QVERIFY(got == want);
    }

    void refusesDamagedCode() {
        std::vector<std::uint8_t> got{1};
        QVERIFY(!decode({0x15}, 3, 1, &got));  // too few pixels
        QVERIFY(got.empty());
        QVERIFY(!decode({0x35}, 3, 1, &got));  // too many
        QVERIFY(got.empty());
        QVERIFY(!decode({0x25, 0x05}, 3, 1, &got));  // more after the last pixel
        QVERIFY(!decode({0x25, 0xF5}, 4, 1, &got));  // the long run's second byte is missing
        QVERIFY(!decode({0x05}, 0, 0, &got));        // no strip
        QVERIFY(!decode({0x05}, -1, -1, &got));
        QVERIFY(!decode({0x05}, 1 << 30, 1 << 30, &got));
        QVERIFY(got.empty());
    }

    void whatShipsCanBeRead() {
        for (const StripData& s : {kSplashWait, kSplashRetry}) {
            std::vector<std::uint8_t> got;
            QCOMPARE(decodeStrip(s, &got), s.width > 0);  // width 0: the strips were not made yet, which the golden suite refuses
            QCOMPARE(got.size(), std::size_t(s.width) * std::size_t(s.height));
        }
    }

    void layout() {
        SplashLayout l = layoutSplash(1366, 768, 480, 300, 860, 120);
        QCOMPARE(l.scale, 1);
        QCOMPARE(l.pictureX, 443);  // where the picture has always been
        QCOMPARE(l.pictureY, 234);
        QCOMPARE(l.stripX, 253);
        QCOMPARE(l.stripY, 234 + 300 + 10);
        QVERIFY(l.stripFits);
        QVERIFY(layoutSplash(1024, 768, 480, 300, 860, 120).stripFits);
        QVERIFY(!layoutSplash(800, 600, 480, 300, 860, 120).stripFits);   // too narrow
        QVERIFY(!layoutSplash(1280, 500, 480, 300, 860, 120).stripFits);  // too low
        QVERIFY(!layoutSplash(1280, 720, 480, 300, 0, 0).stripFits);
        l = layoutSplash(3840, 2160, 480, 300, 860, 120);
        QCOMPARE(l.scale, 2);
        QCOMPARE(l.pictureX, 1440);
        QCOMPARE(l.pictureY, 780);
        QCOMPARE(l.stripX, 1060);
        QCOMPARE(l.stripY, 780 + 620);
        QVERIFY(l.stripFits);
        QCOMPARE(layoutSplash(2560, 1440, 480, 300, 860, 120).scale, 2);
        QCOMPARE(layoutSplash(2560, 1439, 480, 300, 860, 120).scale, 1);
        l = layoutSplash(1080, 1920, 480, 300, 860, 120);  // a screen on its side: double would be too wide
        QCOMPARE(l.scale, 1);
        QVERIFY(l.stripFits);
    }
};

QTEST_APPLESS_MAIN(TestSplashWords)
#include "test_splash_words.moc"
