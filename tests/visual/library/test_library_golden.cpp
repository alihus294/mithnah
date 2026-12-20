// Screenshot goldens of the library screen and its two dialogs (work order 4-3), offscreen, bundled fonts, a fixed pack and a fixed clock.
// Compared exactly only where the pixels are reproducible (the dev image: /.dockerenv, or MITHNAH_GOLDENS=1); elsewhere the test SKIPS.
// Windows pixels are NOT verified. MITHNAH_UPDATE_GOLDENS=1 rewrites the files.
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLineEdit>
#include <QTest>

#include "hijri/hijri_calendar.h"
#include "library/library_dialogs.h"
#include "library/library_overlay.h"
#include "library/library_wiring.h"
#include "pack_test_util.h"
#include "shell_fixture.h"
#include "slideshow/slideshow_wiring.h"

using namespace mithnah;
using testutil::ShellFixture;

namespace {
QString g_contentDir;
library::LibraryWiring g_wiring;
void wireSlides(shell::FeatureHost& host) { slideshow::wireSlideshow(host); }
void wire(shell::FeatureHost& host) {
    library::ContentPaths p;
    p.dir = g_contentDir;
    g_wiring = library::wireLibrary(host, p);
}

packtest::TestDeck mk(const QString& id, const QString& title, const QString& cat = QStringLiteral("dua")) {
    packtest::TestDeck d;
    d.id = id;
    d.category = cat;
    d.title = title;
    d.raw = packtest::deckJson(id, cat, title, {QStringLiteral("نص ") + id, QStringLiteral("نص ثانٍ ") + id, QStringLiteral("نص ثالث ") + id});
    return d;
}

bool goldensEnabled() { return qEnvironmentVariableIntValue("MITHNAH_GOLDENS") == 1 || QFile::exists(QStringLiteral("/.dockerenv")); }
bool updateMode() { return qEnvironmentVariableIntValue("MITHNAH_UPDATE_GOLDENS") == 1; }
}  // namespace

class TestLibraryGolden : public QObject {
    Q_OBJECT
    ShellFixture f;
    QTemporaryDir contentDir;

    void start() {
        g_contentDir = contentDir.path();
        QVector<packtest::TestDeck> decks = {mk(QStringLiteral("kumayl"), QStringLiteral("دعاء كُميل")),
                                             mk(QStringLiteral("iftitah"), QStringLiteral("دعاء الافتتاح")),
                                             mk(QStringLiteral("nudbah"), QStringLiteral("دعاء الندبة")),
                                             mk(QStringLiteral("sabah"), QStringLiteral("دعاء الصباح")),
                                             mk(QStringLiteral("tawassul"), QStringLiteral("دعاء التوسل")),
                                             mk(QStringLiteral("faraj"), QStringLiteral("دعاء الفرج")),
                                             mk(QStringLiteral("ahd"), QStringLiteral("دعاء العهد")),
                                             mk(QStringLiteral("ashura"), QStringLiteral("زيارة عاشوراء"), QStringLiteral("ziyarah")),
                                             mk(QStringLiteral("warith"), QStringLiteral("زيارة وارث"), QStringLiteral("ziyarah"))};
        QFile pack(g_contentDir + QStringLiteral("/content.pack"));
        QVERIFY(pack.open(QIODevice::WriteOnly));
        pack.write(packtest::build(decks));
        pack.close();
        QDir().mkpath(g_contentDir + QStringLiteral("/data"));
        for (const char* n : {"events.json", "auto-content.json"})
            QVERIFY(QFile::copy(QStringLiteral(MITHNAH_SOURCE_ROOT "/content/data/") + QString::fromLatin1(n), g_contentDir + QStringLiteral("/data/") + QString::fromLatin1(n)));
        f.start({{"library", &wire}, {"slideshow", &wireSlides}});
        g_wiring.service->ensureLoaded();
    }

    void check(const QString& name, QWidget* w, QSize size = QSize(1280, 720)) {
        QImage img = w->grab().toImage().convertToFormat(QImage::Format_RGB32);
        QCOMPARE(img.size(), size);
        const QString path = QStringLiteral(MITHNAH_LIBRARY_GOLDEN_DIR "/") + name + QStringLiteral(".png");
        if (updateMode()) {
            QDir().mkpath(QStringLiteral(MITHNAH_LIBRARY_GOLDEN_DIR));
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
    library::LibraryOverlay* lib() { return qobject_cast<library::LibraryOverlay*>(f.ov().find(QString::fromLatin1(shell::ids::kLibrary))); }

private slots:
    void initTestCase() {
        if (!goldensEnabled() && !updateMode())
            QSKIP("goldens are compared only in the pinned Linux environment (/.dockerenv) or with MITHNAH_GOLDENS=1; Windows pixels are unverified");
        QApplication::setCursorFlashTime(0);
    }
    void init() {
        f.rt.reset();
        f.clock.setUtc(common::UtcMs{1760000000000LL});
        QDir(f.dir.path()).removeRecursively();
        QDir().mkpath(f.dir.path());
        QDir(contentDir.path()).removeRecursively();
        QDir().mkpath(contentDir.path());
    }

    void listDefault() {
        start();
        f.key(Qt::Key_F4);
        QVERIFY(lib());
        lib()->flushPageCounts();
        check(QStringLiteral("library-1280x720"), lib());
    }
    void listSearch() {
        start();
        f.key(Qt::Key_F4);
        lib()->searchEdit()->setText(QStringLiteral("دعاء ال"));
        lib()->flushSearch();
        lib()->searchEdit()->clearFocus();
        lib()->flushPageCounts();
        check(QStringLiteral("library-search-1280x720"), lib());
    }
    void listSectionsAndToday() {
        start();
        QVERIFY(f.rt->config().update([](config::Config& c) { c.features.autoContentToday = true; }).ok());
        auto cal = hijri::HijriCalendar::create(hijri::CalendarId::Jafari);
        common::CivilDateTime dt;
        dt.date = cal.value().fromHijri({1447, 1, 10}).value();
        dt.hour = 9;
        f.clock.setUtc(common::utcMsFromUtcFields(dt));
        auto& s = *g_wiring.service;
        QVERIFY(s.addCustom(0, QStringLiteral("دعائي الخاص"), QString(), QStringLiteral("نص")).ok());
        QVERIFY(s.toggleFavourite(s.rows(0, QStringLiteral("الندبة")).first()).ok());
        QVERIFY(s.open(s.rows(0, QStringLiteral("الصباح")).first()).ok());
        f.rt->state().slideshowClose();
        f.key(Qt::Key_F4);
        QVERIFY(lib());
        lib()->flushPageCounts();
        check(QStringLiteral("library-sections-1280x720"), lib());
    }
    // The own items with their «تعديل» and «حذف» words, at the other two window sizes.
    void listOwnItemsOtherSizes() {
        for (const QSize size : {QSize(1366, 768), QSize(1920, 1080)}) {
            f.rt.reset();
            QDir(f.dir.path()).removeRecursively();
            QDir().mkpath(f.dir.path());
            QDir(contentDir.path()).removeRecursively();
            QDir().mkpath(contentDir.path());
            start();
            auto& s = *g_wiring.service;
            QVERIFY(s.addCustom(0, QStringLiteral("دعائي الخاص"), QString(), QStringLiteral("نص")).ok());
            QVERIFY(s.addCustom(0, QStringLiteral("دعاء ثانٍ أضفته"), QString(), QStringLiteral("نص")).ok());
            f.win().resize(size);
            f.key(Qt::Key_F4);
            QVERIFY(lib());
            lib()->flushPageCounts();
            check(QStringLiteral("library-own-%1x%2").arg(size.width()).arg(size.height()), lib(), size);
        }
    }
    void editor() {
        start();
        f.key(Qt::Key_F4);
        f.key(Qt::Key_N, Qt::ControlModifier);
        auto* ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
        QVERIFY(ed);
        ed->titleEdit()->setText(QStringLiteral("دعائي الخاص"));
        ed->sourceEdit()->setText(QStringLiteral("من كتابي"));
        ed->bodyEdit()->setPlainText(QStringLiteral("اللهم صل على محمد وآل محمد\nوعجل فرجهم"));
        check(QStringLiteral("editor-1280x720"), ed);
    }
    // UX-D1: the editor with a body over the limit: the counter, then the hint under it, at the three window sizes (the card grows by the second line).
    void editorOverLimit() {
        for (const QSize size : {QSize(1280, 720), QSize(1366, 768), QSize(1920, 1080)}) {
            f.rt.reset();
            QDir(f.dir.path()).removeRecursively();
            QDir().mkpath(f.dir.path());
            QDir(contentDir.path()).removeRecursively();
            QDir().mkpath(contentDir.path());
            start();
            f.win().resize(size);
            f.key(Qt::Key_F4);
            f.key(Qt::Key_N, Qt::ControlModifier);
            auto* ed = qobject_cast<library::CustomEditorOverlay*>(f.ov().find(QStringLiteral("library.editor")));
            QVERIFY(ed);
            ed->titleEdit()->setText(QStringLiteral("دعائي الخاص"));
            ed->sourceEdit()->setText(QStringLiteral("من كتابي"));
            ed->bodyEdit()->setPlainText(QString(content::kBodyMax + 1, QChar(0x0627)));
            QVERIFY(ed->statusHasHint());
            check(QStringLiteral("editor-over-limit-%1x%2").arg(size.width()).arg(size.height()), ed, size);
        }
    }
    void confirm() {
        start();
        QVERIFY(g_wiring.service->addCustom(0, QStringLiteral("دعائي الخاص"), QString(), QStringLiteral("نص")).ok());
        f.key(Qt::Key_F4);
        f.key(Qt::Key_Delete);
        auto* c = qobject_cast<library::ConfirmOverlay*>(f.ov().find(QStringLiteral("library.confirm")));
        QVERIFY(c);
        check(QStringLiteral("confirm-1280x720"), c);
    }
    void favouritesScreen() {
        start();
        auto& s = *g_wiring.service;
        QVERIFY(s.toggleFavourite(s.rows(0, QStringLiteral("الندبة")).first()).ok());
        QVERIFY(s.toggleFavourite(s.rows(1, QStringLiteral("وارث")).first()).ok());
        f.ov().open(QString::fromLatin1(shell::ids::kFavourites));
        auto* fav = f.ov().find(QString::fromLatin1(shell::ids::kFavourites));
        QVERIFY(fav);
        qobject_cast<library::LibraryOverlay*>(fav)->flushPageCounts();
        check(QStringLiteral("favourites-1280x720"), fav);
    }
};

QTEST_MAIN(TestLibraryGolden)
#include "test_library_golden.moc"
