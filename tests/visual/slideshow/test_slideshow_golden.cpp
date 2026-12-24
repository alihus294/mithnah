// Screenshot goldens of the slideshow overlay (work order 4-3), offscreen, FreeType, bundled fonts, a fixed deck, a fixed clock.
// Exact comparison: the pixels depend on the Qt build, FreeType and the platform plugin, so the comparison only runs where that is pinned
// (the mithnah-qt-dev image / CI's Linux Qt 5.15.2, detected by /.dockerenv, or MITHNAH_GOLDENS=1); elsewhere the test SKIPS with the reason.
// The Windows pixels are NOT verified (no Windows golden run exists). MITHNAH_UPDATE_GOLDENS=1 rewrites the files.
#include <QDir>
#include <QFile>
#include <QImage>
#include <QMouseEvent>
#include <QTest>

#include "appstate/app_state.h"
#include "common/clock.h"
#include "fonts/font_set.h"
#include "shell/forwarding_paginator.h"
#include "slideshow/resumed_deck.h"
#include "slideshow/slideshow_overlay.h"
#include "slideshow/text_paginator.h"
#include "theme/theme_controller.h"

using namespace mithnah;

namespace {
content::Deck goldenDeck() {
    content::Deck d;
    d.kind = content::DeckKind::Dua;
    d.id = QStringLiteral("golden");
    d.title = QStringLiteral("دعاء الصباح");
    d.subtitle = QStringLiteral("للاختبار البصري");
    d.source = QStringLiteral("مفاتيح الجنان");
    auto add = [&](const QString& kind, const QString& ar, const QString& heading = QString(), const QString& sub = QString()) {
        content::Slide s;
        s.kind = kind;
        s.ar = ar;
        s.heading = heading;
        s.subtitle = sub;
        d.slides.append(s);
    };
    add(QStringLiteral("title"), d.title, QString(), d.subtitle);
    add(QStringLiteral("text"), QStringLiteral("اَللّٰهُمَّ اِنِّي اَسْاَلُكَ بِرَحْمَتِكَ الَّتِي وَسِعَتْ كُلَّ شَيْءٍ"));
    add(QStringLiteral("text"), QStringLiteral("وَبِقُوَّتِكَ الَّتِي قَهَرْتَ بِهَا كُلَّ شَيْءٍ وَخَضَعَ لَهَا كُلُّ شَيْءٍ وَذَلَّ لَهَا كُلُّ شَيْءٍ"));
    add(QStringLiteral("text"), QStringLiteral("وَبِجَبَرُوتِكَ الَّتِي غَلَبْتَ بِهَا كُلَّ شَيْءٍ وَبِعِزَّتِكَ الَّتِي لَا يَقُومُ لَهَا شَيْءٌ"));
    add(QStringLiteral("section"), QStringLiteral("القسم الثاني"));
    add(QStringLiteral("note"), QStringLiteral("يُستحب قراءته بعد صلاة الفجر وفي ليالي الجمعة وفي كل وقت"), QStringLiteral("متى تُقرأ"));
    return d;
}

bool goldensEnabled() { return qEnvironmentVariableIntValue("MITHNAH_GOLDENS") == 1 || QFile::exists(QStringLiteral("/.dockerenv")); }
bool updateMode() { return qEnvironmentVariableIntValue("MITHNAH_UPDATE_GOLDENS") == 1; }
}  // namespace

class TestSlideshowGolden : public QObject {
    Q_OBJECT

    void check(const QString& name, QSize size, int page, bool blank, bool chrome, const QString& occasion = QStringLiteral("normal"), bool resumed = false,
               const QString& textSize = QStringLiteral("large")) {
        QVERIFY(fonts::loadUiFont().ok());
        QVERIFY(fonts::loadReadingFont().ok());
        common::FakeClock clock{common::UtcMs{1760000000000LL}, 10800};
        theme::ThemeController theme;
        theme.setTextSize(textSize);
        theme.setOverride(occasion);
        shell::ForwardingPaginator fwd;
        slideshow::ReadingSettings settings;
        slideshow::TextPaginator pag([&] { return slideshow::readingGeometry(size, theme.textScale(), settings.fontScale(), settings.linesPerPage()); });
        fwd.setImplementation(&pag);
        appstate::AppState state(fwd, clock, QStringLiteral("0000000000000001"));
        QVERIFY(state.openDeck(goldenDeck()).applied());
        state.slideshowGoto(page);
        if (blank) state.slideshowBlank(true);
        // UX-B4: the deck that came back by itself after a restart, until its first key: the one line in the footer (the clock is the fake one: no time passes)
        slideshow::ResumedDeck resumedDeck(clock, [] {});
        if (resumed) resumedDeck.begin(QStringLiteral("golden"));
        slideshow::SlideshowOverlay ov(&state, &theme, &settings);
        if (resumed) ov.setResumedDeck(&resumedDeck);
        ov.setClock(&clock, [] { return true; }, nullptr);   // the fake clock: it stands still
        ov.resize(size);
        QCOMPARE(ov.resumedLineShown(), resumed);
        if (chrome) {
            QMouseEvent move(QEvent::MouseMove, QPointF(100, 100), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(&ov, &move);
            QVERIFY(ov.chromeVisible());
        }
        QImage img = ov.grab().toImage().convertToFormat(QImage::Format_RGB32);
        QCOMPARE(img.size(), size);
        const QString path = QStringLiteral(MITHNAH_SLIDESHOW_GOLDEN_DIR "/") + name + QStringLiteral(".png");
        if (updateMode()) {
            QDir().mkpath(QStringLiteral(MITHNAH_SLIDESHOW_GOLDEN_DIR));
            QVERIFY(img.save(path, "PNG"));
            return;
        }
        QImage want(path);
        QVERIFY2(!want.isNull(), qPrintable(QStringLiteral("golden missing: ") + path + QStringLiteral(" (MITHNAH_UPDATE_GOLDENS=1 creates it)")));
        want = want.convertToFormat(QImage::Format_RGB32);
        if (img != want) {
            const QString actual = QDir::temp().filePath(name + QStringLiteral(".actual.png"));
            img.save(actual, "PNG");
            QFAIL(qPrintable(QStringLiteral("pixels differ from %1 (actual written to %2)").arg(path, actual)));
        }
    }

private slots:
    void initTestCase() {
        if (!goldensEnabled() && !updateMode())
            QSKIP("goldens are compared only in the pinned Linux environment (/.dockerenv) or with MITHNAH_GOLDENS=1; Windows pixels are unverified");
    }
    void title720() { check(QStringLiteral("title-1280x720"), QSize(1280, 720), 0, false, false); }
    void text720() { check(QStringLiteral("text-1280x720"), QSize(1280, 720), 1, false, false); }
    void section720() {
        // the section is the page after the (merged) text pages
        check(QStringLiteral("section-1280x720"), QSize(1280, 720), 3, false, false);
    }
    void blank720() { check(QStringLiteral("blank-1280x720"), QSize(1280, 720), 1, true, false); }
    void chrome720() { check(QStringLiteral("chrome-1280x720"), QSize(1280, 720), 1, false, true); }
    void text768() { check(QStringLiteral("text-1366x768"), QSize(1366, 768), 1, false, false); }
    void chrome768() { check(QStringLiteral("chrome-1366x768"), QSize(1366, 768), 1, false, true); }
    void chrome1080() { check(QStringLiteral("chrome-1920x1080"), QSize(1920, 1080), 1, false, true); }
    void text1080() { check(QStringLiteral("text-1920x1080"), QSize(1920, 1080), 1, false, false); }
    void resumed720() { check(QStringLiteral("resumed-1280x720"), QSize(1280, 720), 1, false, false, QStringLiteral("normal"), true); }
    void resumed768() { check(QStringLiteral("resumed-1366x768"), QSize(1366, 768), 1, false, false, QStringLiteral("normal"), true); }
    void resumed1080() { check(QStringLiteral("resumed-1920x1080"), QSize(1920, 1080), 1, false, false, QStringLiteral("normal"), true); }
    void resumed720XLarge() { check(QStringLiteral("resumed-1280x720-x-large"), QSize(1280, 720), 1, false, false, QStringLiteral("normal"), true, QStringLiteral("x-large")); }
    // an Eid day has the day look (ruling 887), so the one other look of a dua is a martyrdom's
    void textShahadah1080() { check(QStringLiteral("text-shahadah-1920x1080"), QSize(1920, 1080), 1, false, false, QStringLiteral("shahadah")); }
};

QTEST_MAIN(TestSlideshowGolden)
#include "test_slideshow_golden.moc"
